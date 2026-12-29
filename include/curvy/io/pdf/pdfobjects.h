#pragma once

// The syntax of a PDF file (ported from v1's pdfimport.cpp, docs/io-plan.md IO-5): its objects, its streams and their filters.

#include "curvy/base/backgroundtask.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace curvy::pdf {

    // @reflect ignore=true
    struct Object {
        enum Type { Null, Bool, Num, Str, Name, Arr, Dict, Ref, Op };
        Type type = Null;
        double n = 0.0;                                  // Num; the object number of a Ref; Bool as 0 / 1
        std::string s;                                   // Str, Name, Op
        std::vector<Object> a;                           // Arr
        std::vector<std::pair<std::string, Object>> d;   // Dict, in file order; of a key given twice the last counts

        bool isNum() const { return type == Num; }
        bool isName(const char* name) const { return type == Name && s == name; }
        const Object* find(const std::string& key) const;
    };

    // The number `object` is, else `fallback` (also for null).
    double numberOf(const Object* object, double fallback);

    bool isSpace(char c);

    // Reads objects and operators from `text`, which must outlive it.
    // @reflect ignore=true
    class Lexer {
    public:
        explicit Lexer(const std::string& text, std::size_t pos = 0) : src_(text), pos_(pos) {}
        std::size_t pos() const { return pos_; }
        void seek(std::size_t pos) { pos_ = pos; }
        bool atEnd();
        void skipSpace();
        // One object. With `refs`, "12 0 R" is one Ref. Keywords other than true / false / null come back as Op.
        Object parse(bool refs, int depth = 0);

    private:
        Object parseName();
        Object parseString();
        Object parseHexString();
        Object parseDict(bool refs, int depth);
        Object parseArray(bool refs, int depth);
        Object parseNumber(bool refs);

        const std::string& src_;
        std::size_t pos_;
    };

    // A PDF file's objects. They are found by scanning, not through the cross-reference table, so damaged files and files saved over
    // several times read too (of two objects with one number the later in the file counts). Object streams are unpacked; files encrypted
    // with the standard handler (RC4 or AES-128) open when their user password is empty.
    // @reflect ignore=true
    class File {
    public:
        // False when there is nothing to read, with `problem()` when it is something the user can act on.
        bool load(std::string data, TaskProgress& progress);
        const std::string& problem() const { return problem_; }

        const std::map<int, Object>& objects() const { return objects_; }
        // What a reference leads to; `object` itself when it is not one, a Null object when it leads nowhere.
        const Object& resolve(const Object& object) const;
        const Object& get(const Object& dict, const std::string& key) const;
        // An entry of the file's trailer ("Root", "Info"), resolved.
        const Object& trailerEntry(const std::string& key) const;

        // The decoded data of the stream `ref` refers to; false when it is not one or cannot be decoded. `rest` receives the name of a
        // filter curvy does not run (DCTDecode ...), whose data is then in `out`.
        bool streamOf(const Object& ref, std::string& out, std::string& rest) const;
        // The same for data that is not a stream of its own (an inline image), whose filters `dict` has.
        bool decode(const Object& dict, std::string raw, std::string& out, std::string& rest) const;

    private:
        enum Method { Plain = 0, Rc4 = 1, Aes = 2 };

        struct Stream {
            std::size_t begin = 0;
            std::size_t size = 0;
        };

        std::size_t readObject(std::size_t keyword, int number, int generation);
        void collectTrailers();
        bool setUpEncryption();
        bool decryptsStream(const Object& dict) const;
        std::string decrypt(const std::string& bytes, int number, int method) const;
        void decryptStrings(Object& object, int number);
        void unpackObjectStreams(TaskProgress& progress);

        std::string data_;
        std::map<int, Object> objects_;
        std::map<int, Stream> streams_;
        std::map<int, int> generations_;
        std::map<int, std::size_t> positions_;   // where in the file each object (or the object stream it is packed in) is
        std::vector<Object> trailers_;
        const Object null_{};

        bool encrypted_ = false;
        bool encryptMetadata_ = true;
        std::string key_;
        std::string problem_;
        int streamMethod_ = Plain;
        int stringMethod_ = Plain;
        int encryptObject_ = 0;
    };

    // Unicode text. UTF-16BE bytes as UTF-8, `add` added to the last code unit (a ToUnicode range); and a text string (a title, an
    // author): UTF-16 or UTF-8 with its byte order mark, else PDFDocEncoding.
    void appendUtf8(std::string& out, unsigned codePoint);
    std::string utf16beToUtf8(const std::string& bytes, unsigned add = 0);
    std::string textOf(const std::string& bytes);

    // `data` packed for a FlateDecode stream; throws std::runtime_error when it cannot be.
    std::string deflated(const std::string& data);

}
