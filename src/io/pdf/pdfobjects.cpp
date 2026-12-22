#include "curvy/io/pdf/pdfobjects.h"

#include "curvy/io/pdf/pdfcrypt.h"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>

namespace curvy::pdf {

    namespace {

        // What one stream may decode to: a damaged or hostile file must not take all the memory.
        constexpr std::size_t kMaxDecoded = std::size_t(512) * 1024 * 1024;

        bool isDelimiter(char c) {
            return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%';
        }

        bool isDigit(char c) {
            return c >= '0' && c <= '9';
        }

        int hexDigit(char c) {
            if (isDigit(c)) {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        }

        // The bytes of hex digits up to '>', anything else between them ignored; `at` ends after the '>'.
        std::string hexBytes(const std::string& in, std::size_t& at) {
            std::string out;
            int high = -1;
            while (at < in.size() && in[at] != '>') {
                const int digit = hexDigit(in[at++]);
                if (digit < 0) {
                    continue;
                }
                if (high < 0) {
                    high = digit;
                } else {
                    out += char(high * 16 + digit);
                    high = -1;
                }
            }
            if (high >= 0) {
                out += char(high * 16);
            }
            if (at < in.size()) {
                ++at;
            }
            return out;
        }

        bool ascii85(const std::string& in, std::string& out) {
            std::uint32_t group[5] = {};
            int count = 0;
            const auto valueOf = [&group]() {
                std::uint32_t value = 0;
                for (const std::uint32_t digit : group) {
                    value = value * 85u + digit;
                }
                return value;
            };
            for (const char c : in) {
                if (isSpace(c)) {
                    continue;
                }
                if (c == '~') {
                    break;
                }
                if (c == 'z' && count == 0) {
                    out.append(4, '\0');
                    continue;
                }
                if (c < '!' || c > 'u') {
                    return false;
                }
                group[count++] = std::uint32_t(c - '!');
                if (count == 5) {
                    const std::uint32_t value = valueOf();
                    for (int k = 3; k >= 0; --k) {
                        out += char((value >> (8 * k)) & 255u);
                    }
                    count = 0;
                }
            }
            if (count > 1) {
                for (int k = count; k < 5; ++k) {
                    group[k] = 84;
                }
                const std::uint32_t value = valueOf();
                for (int k = 3; k > 4 - count; --k) {
                    out += char((value >> (8 * k)) & 255u);
                }
            }
            return true;
        }

        // What can be inflated of `in`: data cut short or damaged part way gives what comes before, as PDF viewers do.
        bool inflated(const std::string& in, std::string& out) {
            z_stream stream = {};
            stream.zalloc = [](voidpf, uInt items, uInt size) -> voidpf { return std::calloc(items, size); };   // the vendored zlib (Z_SOLO) has none
            stream.zfree = [](voidpf, voidpf address) { std::free(address); };
            if (inflateInit(&stream) != Z_OK) {
                return false;
            }
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
            stream.avail_in = uInt((std::min)(in.size(), std::size_t(0xFFFFFFFFu)));
            std::vector<char> buffer(64 * 1024);
            int status = Z_OK;
            while (status == Z_OK && out.size() < kMaxDecoded) {
                stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
                stream.avail_out = uInt(buffer.size());
                status = inflate(&stream, Z_NO_FLUSH);
                out.append(buffer.data(), buffer.size() - stream.avail_out);
            }
            inflateEnd(&stream);
            return status == Z_STREAM_END || !out.empty() || in.empty();
        }

        // LZW as PDF writes it: codes of 9 to 12 bits, high bit first; 256 clears the table and 257 ends the data. `early`: a code grows a
        // bit one entry before the table needs it (the default).
        std::string unpackedLzw(const std::string& in, bool early) {
            struct Entry {
                int prefix = -1;
                char last = 0;
                char first = 0;
                std::size_t length = 0;
            };
            std::vector<Entry> table(4096);
            for (int i = 0; i < 256; ++i) {
                table[std::size_t(i)] = Entry{-1, char(i), char(i), 1};
            }
            std::string out;
            int next = 258, width = 9, previous = -1, held = 0;
            std::uint32_t bits = 0;
            for (const char c : in) {
                bits = (bits << 8) | std::uint8_t(c);
                held += 8;
                if (held < width) {
                    continue;
                }
                held -= width;
                const int code = int((bits >> held) & ((1u << width) - 1u));
                if (code == 257 || out.size() >= kMaxDecoded) {
                    break;
                }
                if (code == 256) {
                    next = 258;
                    width = 9;
                    previous = -1;
                    continue;
                }
                if (code > next || (code == next && next >= 4096) || (previous < 0 && code > 255)) {
                    break;
                }
                const bool repeats = previous >= 0 && code == next;   // the entry this very step adds: the previous text and its first byte
                const int shown = repeats ? previous : code;
                const std::size_t at = out.size();
                out.resize(at + table[std::size_t(shown)].length);
                std::size_t end = out.size();
                for (int entry = shown; entry >= 0; entry = table[std::size_t(entry)].prefix) {
                    out[--end] = table[std::size_t(entry)].last;
                }
                const char first = table[std::size_t(shown)].first;
                if (repeats) {
                    out += first;
                }
                if (previous >= 0 && next < 4096) {
                    const Entry& before = table[std::size_t(previous)];
                    table[std::size_t(next++)] = Entry{previous, first, before.first, before.length + 1};
                }
                previous = code;
                if (width < 12 && next + (early ? 1 : 0) >= (1 << width)) {
                    ++width;
                }
            }
            return out;
        }

        // Undoes the PNG predictors (Predictor 10 and up) of a Flate or LZW stream.
        bool unpredict(const Object* parms, std::string& data) {
            const int predictor = int(numberOf(parms != nullptr ? parms->find("Predictor") : nullptr, 1.0));
            if (predictor < 10) {
                return predictor <= 1;
            }
            const std::size_t colors = std::size_t(std::clamp(numberOf(parms->find("Colors"), 1.0), 1.0, 64.0));
            const std::size_t bits = std::size_t(std::clamp(numberOf(parms->find("BitsPerComponent"), 8.0), 1.0, 32.0));
            const std::size_t columns = std::size_t(std::clamp(numberOf(parms->find("Columns"), 1.0), 1.0, 1e7));
            const std::size_t rowBytes = (colors * bits * columns + 7) / 8;
            const std::size_t pixelBytes = (std::max)(std::size_t(1), colors * bits / 8);
            const std::size_t rows = data.size() / (rowBytes + 1);
            std::string out(rows * rowBytes, '\0');
            for (std::size_t r = 0; r < rows; ++r) {
                const unsigned char* source = reinterpret_cast<const unsigned char*>(data.data()) + r * (rowBytes + 1);
                const unsigned char type = *source++;
                unsigned char* target = reinterpret_cast<unsigned char*>(&out[r * rowBytes]);
                const unsigned char* up = r > 0 ? target - rowBytes : nullptr;
                for (std::size_t i = 0; i < rowBytes; ++i) {
                    const int left = i >= pixelBytes ? target[i - pixelBytes] : 0;
                    const int above = up != nullptr ? up[i] : 0;
                    const int upLeft = up != nullptr && i >= pixelBytes ? up[i - pixelBytes] : 0;
                    int value = source[i];
                    if (type == 1) {
                        value += left;
                    } else if (type == 2) {
                        value += above;
                    } else if (type == 3) {
                        value += (left + above) / 2;
                    } else if (type == 4) {
                        const int p = left + above - upLeft;
                        const int pa = std::abs(p - left), pb = std::abs(p - above), pc = std::abs(p - upLeft);
                        value += pa <= pb && pa <= pc ? left : (pb <= pc ? above : upLeft);
                    }
                    target[i] = (unsigned char)(value & 255);
                }
            }
            data.swap(out);
            return true;
        }

        const char kPasswordPadding[33] =
            "\x28\xBF\x4E\x5E\x4E\x75\x8A\x41\x64\x00\x4E\x56\xFF\xFA\x01\x08\x2E\x2E\x00\xB6\xD0\x68\x3E\x80\x2F\x0C\xA9\xFE\x64\x53\x69\x7A";

    }

    bool isSpace(char c) {
        return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
    }

    double numberOf(const Object* object, double fallback) {
        return object != nullptr && object->type == Object::Num ? object->n : fallback;
    }

    const Object* Object::find(const std::string& key) const {
        for (auto entry = d.rbegin(); entry != d.rend(); ++entry) {
            if (entry->first == key) {
                return &entry->second;
            }
        }
        return nullptr;
    }

    // ---- the lexer

    bool Lexer::atEnd() {
        skipSpace();
        return pos_ >= src_.size();
    }

    void Lexer::skipSpace() {
        while (pos_ < src_.size()) {
            if (isSpace(src_[pos_])) {
                ++pos_;
            } else if (src_[pos_] == '%') {
                while (pos_ < src_.size() && src_[pos_] != '\n' && src_[pos_] != '\r') {
                    ++pos_;
                }
            } else {
                break;
            }
        }
    }

    Object Lexer::parse(bool refs, int depth) {
        Object object;
        skipSpace();
        if (pos_ >= src_.size()) {
            return object;
        }
        const char c = src_[pos_];
        if (depth > 64) {
            ++pos_;
            return object;
        }
        if (c == '/') {
            return parseName();
        }
        if (c == '(') {
            return parseString();
        }
        if (c == '<') {
            return pos_ + 1 < src_.size() && src_[pos_ + 1] == '<' ? parseDict(refs, depth) : parseHexString();
        }
        if (c == '[') {
            return parseArray(refs, depth);
        }
        if (isDigit(c) || c == '+' || c == '-' || c == '.') {
            return parseNumber(refs);
        }
        object.type = Object::Op;
        if (isDelimiter(c)) {
            ++pos_;   // a stray delimiter: an operator without a name
            return object;
        }
        while (pos_ < src_.size() && !isSpace(src_[pos_]) && !isDelimiter(src_[pos_])) {
            object.s += src_[pos_++];
        }
        if (object.s == "true" || object.s == "false") {
            object.type = Object::Bool;
            object.n = object.s == "true" ? 1.0 : 0.0;
            object.s.clear();
        } else if (object.s == "null") {
            return Object();
        }
        return object;
    }

    Object Lexer::parseName() {
        Object object;
        object.type = Object::Name;
        ++pos_;
        while (pos_ < src_.size() && !isSpace(src_[pos_]) && !isDelimiter(src_[pos_])) {
            if (src_[pos_] == '#' && pos_ + 2 < src_.size() && hexDigit(src_[pos_ + 1]) >= 0 && hexDigit(src_[pos_ + 2]) >= 0) {
                object.s += char(hexDigit(src_[pos_ + 1]) * 16 + hexDigit(src_[pos_ + 2]));
                pos_ += 3;
            } else {
                object.s += src_[pos_++];
            }
        }
        return object;
    }

    Object Lexer::parseString() {
        Object object;
        object.type = Object::Str;
        ++pos_;
        int depth = 1;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '\\' && pos_ < src_.size()) {
                c = src_[pos_++];
                if (c >= '0' && c <= '7') {
                    int value = c - '0';
                    for (int k = 0; k < 2 && pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '7'; ++k) {
                        value = value * 8 + (src_[pos_++] - '0');
                    }
                    object.s += char(value);
                } else if (c == '\r') {
                    if (pos_ < src_.size() && src_[pos_] == '\n') {
                        ++pos_;
                    }
                } else if (c != '\n') {
                    static const std::string letters = "nrtbf", meanings = "\n\r\t\b\f";
                    const std::size_t known = letters.find(c);
                    object.s += known == std::string::npos ? c : meanings[known];
                }
                continue;
            }
            if (c == '(') {
                ++depth;
            } else if (c == ')' && --depth == 0) {
                break;
            }
            object.s += c;
        }
        return object;
    }

    Object Lexer::parseHexString() {
        Object object;
        object.type = Object::Str;
        ++pos_;
        object.s = hexBytes(src_, pos_);
        return object;
    }

    Object Lexer::parseDict(bool refs, int depth) {
        Object object;
        object.type = Object::Dict;
        pos_ += 2;
        while (!atEnd()) {
            if (src_[pos_] == '>') {
                pos_ += pos_ + 1 < src_.size() && src_[pos_ + 1] == '>' ? 2 : 1;
                break;
            }
            Object key = parse(false, depth + 1);
            if (key.type == Object::Name) {
                object.d.emplace_back(std::move(key.s), parse(refs, depth + 1));
            }
        }
        return object;
    }

    Object Lexer::parseArray(bool refs, int depth) {
        Object object;
        object.type = Object::Arr;
        ++pos_;
        while (!atEnd()) {
            if (src_[pos_] == ']') {
                ++pos_;
                break;
            }
            Object item = parse(refs, depth + 1);
            if (item.type != Object::Op || !item.s.empty()) {
                object.a.push_back(std::move(item));
            }
        }
        return object;
    }

    Object Lexer::parseNumber(bool refs) {
        Object object;
        object.type = Object::Num;
        // By hand: PDF has no exponents, and strtod would take "0x10" or "-inf" for one number.
        bool negative = false;
        while (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
            negative = negative || src_[pos_] == '-';
            ++pos_;
        }
        double value = 0.0;
        while (pos_ < src_.size() && isDigit(src_[pos_])) {
            value = value * 10.0 + (src_[pos_++] - '0');
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            double unit = 1.0;
            double fraction = 0.0;
            while (pos_ < src_.size() && isDigit(src_[pos_])) {
                if (unit < 1e15) {
                    fraction = fraction * 10.0 + (src_[pos_] - '0');
                    unit *= 10.0;
                }
                ++pos_;
            }
            value += fraction / unit;
        }
        object.n = std::isfinite(value) ? (negative ? -value : value) : 0.0;
        if (!refs || object.n < 0.0 || object.n != std::floor(object.n) || object.n > 1e9) {
            return object;
        }
        const std::size_t save = pos_;
        skipSpace();
        const std::size_t generation = pos_;
        while (pos_ < src_.size() && isDigit(src_[pos_])) {
            ++pos_;
        }
        if (pos_ > generation) {
            skipSpace();
            if (pos_ < src_.size() && src_[pos_] == 'R' && (pos_ + 1 >= src_.size() || isSpace(src_[pos_ + 1]) || isDelimiter(src_[pos_ + 1]))) {
                ++pos_;
                object.type = Object::Ref;
                return object;
            }
        }
        pos_ = save;
        return object;
    }

    // ---- the file

    bool File::load(std::string data, TaskProgress& progress) {
        data_ = std::move(data);
        std::size_t at = 0;
        while ((at = data_.find("obj", at)) != std::string::npos) {
            // "<number> <generation> obj", not "endobj".
            const std::size_t keyword = at;
            at += 3;
            std::size_t p = keyword;
            const auto skipBack = [&]() {
                while (p > 0 && isSpace(data_[p - 1])) {
                    --p;
                }
            };
            const auto digitsBack = [&]() {
                const std::size_t end = p;
                while (p > 0 && isDigit(data_[p - 1])) {
                    --p;
                }
                return data_.substr(p, end - p);
            };
            if (p == 0 || !isSpace(data_[p - 1])) {
                continue;
            }
            skipBack();
            const std::string generation = digitsBack();
            if (generation.empty() || generation.size() > 9 || p == 0 || !isSpace(data_[p - 1])) {
                continue;
            }
            skipBack();
            const std::string number = digitsBack();
            if (number.empty() || number.size() > 9 || std::atoi(number.c_str()) <= 0) {
                continue;
            }
            progress.check();
            at = readObject(keyword + 3, std::atoi(number.c_str()), std::atoi(generation.c_str()));
        }
        collectTrailers();
        if (!setUpEncryption()) {
            return false;
        }
        unpackObjectStreams(progress);
        return !objects_.empty();
    }

    // Reads the object whose text starts at `begin`; returns where to go on looking.
    std::size_t File::readObject(std::size_t begin, int number, int generation) {
        Lexer lexer(data_, begin);
        Object object = lexer.parse(true);
        if (object.type == Object::Op) {
            return begin;
        }
        lexer.skipSpace();
        std::size_t end = (std::min)(lexer.pos(), data_.size());
        streams_.erase(number);
        if (object.type == Object::Dict && data_.compare(end, 6, "stream") == 0) {
            std::size_t start = end + 6;
            if (start < data_.size() && data_[start] == '\r') {
                ++start;
            }
            if (start < data_.size() && data_[start] == '\n') {
                ++start;
            }
            end = std::string::npos;
            const double length = numberOf(object.find("Length"), -1.0);
            if (length >= 0.0 && length <= double(data_.size() - start)) {
                std::size_t after = start + std::size_t(length);
                while (after < data_.size() && isSpace(data_[after])) {
                    ++after;
                }
                if (data_.compare(after, 9, "endstream") == 0) {
                    end = start + std::size_t(length);
                }
            }
            if (end == std::string::npos) {   // the length is a reference, missing or wrong
                end = (std::min)(data_.find("endstream", start), data_.size());
                if (end > start && data_[end - 1] == '\n') {
                    --end;
                }
                if (end > start && data_[end - 1] == '\r') {
                    --end;
                }
            }
            streams_[number] = Stream{start, end - start};
        }
        objects_[number] = std::move(object);
        generations_[number] = generation;
        positions_[number] = begin;
        return end;
    }

    void File::collectTrailers() {
        for (const auto& [number, object] : objects_) {   // the dictionary of a cross-reference stream is a trailer too
            const Object* type = object.find("Type");
            if (type != nullptr && type->isName("XRef")) {
                trailers_.push_back(object);
            }
        }
        for (std::size_t at = data_.find("trailer"); at != std::string::npos; at = data_.find("trailer", at + 7)) {
            Lexer lexer(data_, at + 7);
            Object dict = lexer.parse(true);
            if (dict.type == Object::Dict) {
                trailers_.push_back(std::move(dict));
            }
        }
    }

    const Object& File::trailerEntry(const std::string& key) const {
        for (auto trailer = trailers_.rbegin(); trailer != trailers_.rend(); ++trailer) {
            const Object& value = get(*trailer, key);
            if (value.type != Object::Null) {
                return value;
            }
        }
        return null_;
    }

    const Object& File::resolve(const Object& object) const {
        const Object* at = &object;
        for (int i = 0; i < 16 && at->type == Object::Ref; ++i) {
            const auto found = objects_.find(int(at->n));
            if (found == objects_.end()) {
                return null_;
            }
            at = &found->second;
        }
        return at->type == Object::Ref ? null_ : *at;
    }

    const Object& File::get(const Object& dict, const std::string& key) const {
        const Object* value = dict.find(key);
        return value == nullptr ? null_ : resolve(*value);
    }

    bool File::streamOf(const Object& ref, std::string& out, std::string& rest) const {
        if (ref.type != Object::Ref) {
            return false;
        }
        const int number = int(ref.n);
        const auto stream = streams_.find(number);
        const auto dict = objects_.find(number);
        if (stream == streams_.end() || dict == objects_.end()) {
            return false;
        }
        std::string raw = data_.substr(stream->second.begin, stream->second.size);
        if (encrypted_ && decryptsStream(dict->second)) {
            raw = decrypt(raw, number, streamMethod_);
        }
        return decode(dict->second, std::move(raw), out, rest);
    }

    bool File::decode(const Object& dict, std::string raw, std::string& out, std::string& rest) const {
        const Object& filter = dict.find("Filter") != nullptr ? get(dict, "Filter") : get(dict, "F");
        const Object& parms = dict.find("DecodeParms") != nullptr ? get(dict, "DecodeParms") : get(dict, "DP");
        std::vector<std::pair<std::string, const Object*>> filters;
        if (filter.type == Object::Name) {
            filters.emplace_back(filter.s, parms.type == Object::Arr && !parms.a.empty() ? &resolve(parms.a[0]) : &parms);
        }
        for (std::size_t i = 0; i < filter.a.size(); ++i) {
            const Object* own = parms.type == Object::Arr ? (i < parms.a.size() ? &resolve(parms.a[i]) : &null_) : (filter.a.size() == 1 ? &parms : &null_);
            filters.emplace_back(resolve(filter.a[i]).s, own);
        }
        out = std::move(raw);
        rest.clear();
        for (const auto& [name, own] : filters) {
            std::string next;
            if (name == "FlateDecode" || name == "Fl") {
                if (!inflated(out, next) || !unpredict(own, next)) {
                    return false;
                }
            } else if (name == "LZWDecode" || name == "LZW") {
                next = unpackedLzw(out, numberOf(own->find("EarlyChange"), 1.0) != 0.0);
                if (!unpredict(own, next)) {
                    return false;
                }
            } else if (name == "ASCIIHexDecode" || name == "AHx") {
                std::size_t at = 0;
                next = hexBytes(out, at);
            } else if (name == "ASCII85Decode" || name == "A85") {
                if (!ascii85(out, next)) {
                    return false;
                }
            } else if (name == "Crypt") {
                continue;
            } else {
                rest = name;
                return true;
            }
            out.swap(next);
        }
        return true;
    }

    // Objects packed into object streams (PDF 1.5).
    void File::unpackObjectStreams(TaskProgress& progress) {
        std::vector<std::pair<std::size_t, int>> packs;
        for (const auto& [number, object] : objects_) {
            const Object* type = object.find("Type");
            if (type != nullptr && type->isName("ObjStm")) {
                packs.emplace_back(positions_[number], number);
            }
        }
        std::sort(packs.begin(), packs.end());
        for (const auto& [position, pack] : packs) {
            progress.check();
            Object ref;
            ref.type = Object::Ref;
            ref.n = pack;
            std::string data, rest;
            if (!streamOf(ref, data, rest) || !rest.empty()) {
                continue;
            }
            const Object dict = objects_[pack];
            const double count = numberOf(dict.find("N"), 0.0);
            const double first = numberOf(dict.find("First"), 0.0);
            Lexer header(data);
            for (int i = 0; i < count && i < 100000; ++i) {
                const Object number = header.parse(false);
                const Object offset = header.parse(false);
                if (!number.isNum() || !offset.isNum()) {
                    break;
                }
                const int id = int((std::min)(number.n, 1e9));
                const double at = first + offset.n;
                const auto known = positions_.find(id);
                if (id <= 0 || at < 0.0 || at >= double(data.size()) || (known != positions_.end() && known->second > position)) {
                    continue;
                }
                Lexer lexer(data, std::size_t(at));
                objects_[id] = lexer.parse(true);
                positions_[id] = position;
                streams_.erase(id);
            }
        }
    }

    // Algorithm 2 of the PDF reference: the file key from the (empty) user password, the owner entry, the permissions and the file ID.
    bool File::setUpEncryption() {
        const Object* trailer = nullptr;
        for (const Object& each : trailers_) {
            if (each.find("Encrypt") != nullptr) {
                trailer = &each;
            }
        }
        if (trailer == nullptr) {
            return true;
        }
        const Object& entry = *trailer->find("Encrypt");
        const Object& encrypt = resolve(entry);
        if (entry.type == Object::Ref) {
            encryptObject_ = int(entry.n);
        }
        if (encrypt.type != Object::Dict || !get(encrypt, "Filter").isName("Standard")) {
            problem_ = "it is protected by a security handler curvy does not know";
            return false;
        }
        const int version = int(numberOf(&get(encrypt, "V"), 0.0));
        const int revision = int(numberOf(&get(encrypt, "R"), 2.0));
        if (version >= 5 || revision >= 5) {
            problem_ = "it is encrypted with AES-256, which curvy cannot read";
            return false;
        }
        const Object& owner = get(encrypt, "O");
        const Object& user = get(encrypt, "U");
        if (owner.type != Object::Str || user.type != Object::Str || owner.s.size() < 32 || user.s.size() < (revision == 2 ? 32u : 16u)) {
            problem_ = "its encryption data is damaged";
            return false;
        }
        if (version == 4) {
            const auto methodOf = [&](const char* which) -> int {
                const Object& name = get(encrypt, which);
                if (name.type != Object::Name || name.s == "Identity") {
                    return Plain;
                }
                const Object& method = get(get(get(encrypt, "CF"), name.s), "CFM");
                return method.isName("V2") ? Rc4 : (method.isName("AESV2") ? Aes : Plain);
            };
            streamMethod_ = methodOf("StmF");
            stringMethod_ = methodOf("StrF");
        } else {
            streamMethod_ = Rc4;
            stringMethod_ = Rc4;
        }
        std::size_t keyLength = 16;
        if (revision == 2) {
            keyLength = 5;
        } else if (version != 4) {
            keyLength = std::size_t(std::clamp(numberOf(&get(encrypt, "Length"), 40.0) / 8.0, 5.0, 16.0));
        }
        const Object& metadata = get(encrypt, "EncryptMetadata");
        encryptMetadata_ = !(metadata.type == Object::Bool && metadata.n == 0.0);

        std::string id;
        const Object& ids = get(*trailer, "ID");
        if (!ids.a.empty()) {
            id = resolve(ids.a[0]).s;
        }
        const std::string padding(kPasswordPadding, 32);
        const std::uint32_t permissions = std::uint32_t(std::int64_t(numberOf(&get(encrypt, "P"), 0.0)));
        std::string input = padding + owner.s.substr(0, 32);
        for (int i = 0; i < 4; ++i) {
            input += char((permissions >> (8 * i)) & 255u);
        }
        input += id;
        if (revision >= 4 && !encryptMetadata_) {
            input += std::string(4, '\xFF');
        }
        std::string hash = md5(input);
        if (revision >= 3) {
            for (int i = 0; i < 50; ++i) {
                hash = md5(hash.substr(0, keyLength));
            }
        }
        key_ = hash.substr(0, keyLength);

        // The key must make the user entry come out; otherwise the file wants a real password.
        bool opened = false;
        if (revision == 2) {
            opened = rc4(key_, padding) == user.s.substr(0, 32);
        } else {
            std::string check = rc4(key_, md5(padding + id));
            for (int i = 1; i <= 19; ++i) {
                std::string stepped = key_;
                for (char& c : stepped) {
                    c = char(std::uint8_t(c) ^ i);
                }
                check = rc4(stepped, check);
            }
            opened = check.substr(0, 16) == user.s.substr(0, 16);
        }
        if (!opened) {
            problem_ = "it needs a password to open";
            return false;
        }
        encrypted_ = true;
        for (auto& [number, object] : objects_) {
            const Object* type = object.find("Type");
            if (number != encryptObject_ && (type == nullptr || !type->isName("XRef"))) {
                decryptStrings(object, number);
            }
        }
        return true;
    }

    bool File::decryptsStream(const Object& dict) const {
        const Object& type = get(dict, "Type");
        if (type.isName("XRef") || (type.isName("Metadata") && !encryptMetadata_)) {
            return false;
        }
        const Object& filter = get(dict, "Filter");
        const Object& first = filter.a.empty() ? filter : resolve(filter.a[0]);
        return !first.isName("Crypt") && streamMethod_ != Plain;
    }

    // The bytes of an object's string or stream: the object key is the file key with the object and generation numbers mixed in.
    std::string File::decrypt(const std::string& bytes, int number, int method) const {
        if (method == Plain) {
            return bytes;
        }
        const auto known = generations_.find(number);
        const int generation = known == generations_.end() ? 0 : known->second;
        std::string seed = key_;
        for (int i = 0; i < 3; ++i) {
            seed += char((number >> (8 * i)) & 255);
        }
        for (int i = 0; i < 2; ++i) {
            seed += char((generation >> (8 * i)) & 255);
        }
        if (method == Aes) {
            seed += "sAlT";
        }
        const std::string key = md5(seed).substr(0, (std::min)(key_.size() + 5, std::size_t(16)));
        if (method == Rc4) {
            return rc4(key, bytes);
        }
        std::string out;
        return aesCbcDecrypt(key, bytes, out) ? out : bytes;
    }

    void File::decryptStrings(Object& object, int number) {
        if (object.type == Object::Str) {
            object.s = decrypt(object.s, number, stringMethod_);
        }
        for (Object& item : object.a) {
            decryptStrings(item, number);
        }
        for (auto& entry : object.d) {
            decryptStrings(entry.second, number);
        }
    }

    // ---- text

    void appendUtf8(std::string& out, unsigned codePoint) {
        if ((codePoint >= 0xD800 && codePoint < 0xE000) || codePoint > 0x10FFFF) {
            codePoint = 0xFFFD;
        }
        if (codePoint < 0x80) {
            out += char(codePoint);
        } else if (codePoint < 0x800) {
            out += char(0xC0 | (codePoint >> 6));
            out += char(0x80 | (codePoint & 63));
        } else if (codePoint < 0x10000) {
            out += char(0xE0 | (codePoint >> 12));
            out += char(0x80 | ((codePoint >> 6) & 63));
            out += char(0x80 | (codePoint & 63));
        } else {
            out += char(0xF0 | (codePoint >> 18));
            out += char(0x80 | ((codePoint >> 12) & 63));
            out += char(0x80 | ((codePoint >> 6) & 63));
            out += char(0x80 | (codePoint & 63));
        }
    }

    std::string utf16beToUtf8(const std::string& bytes, unsigned add) {
        std::vector<unsigned> units;
        if (bytes.size() == 1) {
            units.push_back((unsigned char)bytes[0]);
        }
        for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
            units.push_back(((unsigned char)bytes[i] << 8) | (unsigned char)bytes[i + 1]);
        }
        if (!units.empty()) {
            units.back() += add;
        }
        std::string out;
        for (std::size_t i = 0; i < units.size(); ++i) {
            unsigned codePoint = units[i];
            if (codePoint >= 0xD800 && codePoint < 0xDC00 && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] < 0xE000) {
                codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (units[i + 1] - 0xDC00);
                ++i;
            }
            appendUtf8(out, codePoint);
        }
        return out;
    }

    std::string textOf(const std::string& bytes) {
        if (bytes.compare(0, 2, "\xFE\xFF") == 0) {
            return utf16beToUtf8(bytes.substr(2));
        }
        if (bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            return bytes.substr(3);
        }
        static const unsigned high[33] = {0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x0192, 0x2044, 0x2039, 0x203A, 0x2212,
                                          0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02, 0x0141,
                                          0x0152, 0x0160, 0x0178, 0x017D, 0x0131, 0x0142, 0x0153, 0x0161, 0x017E, 0xFFFD, 0x20AC};
        std::string out;
        for (const char c : bytes) {
            const unsigned code = (unsigned char)c;
            appendUtf8(out, code >= 0x80 && code <= 0xA0 ? high[code - 0x80] : code);
        }
        return out;
    }

    std::string deflated(const std::string& data) {
        z_stream stream = {};
        stream.zalloc = [](voidpf, uInt items, uInt size) -> voidpf { return std::calloc(items, size); };
        stream.zfree = [](voidpf, voidpf address) { std::free(address); };
        if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK) {
            throw std::runtime_error("the PDF's data could not be compressed");
        }
        std::string out;
        std::vector<char> buffer(64 * 1024);
        std::size_t given = 0;
        int status = Z_OK;
        while (status == Z_OK) {
            if (stream.avail_in == 0 && given < data.size()) {
                const std::size_t part = (std::min)(data.size() - given, std::size_t(1) << 30);
                stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data() + given));
                stream.avail_in = uInt(part);
                given += part;
            }
            stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
            stream.avail_out = uInt(buffer.size());
            status = deflate(&stream, given == data.size() ? Z_FINISH : Z_NO_FLUSH);
            out.append(buffer.data(), buffer.size() - stream.avail_out);
        }
        deflateEnd(&stream);
        if (status != Z_STREAM_END) {
            throw std::runtime_error("the PDF's data could not be compressed");
        }
        return out;
    }

}
