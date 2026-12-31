#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace curvy {

    class ZipReader;

    // Writes a zip archive entry by entry: add() each, then finish(). Names are UTF-8 with '/' between folders. No zip64: an archive of 4 GB or
    // more is refused with std::runtime_error.
    // @reflect ignore=true
    class ZipWriter {
    public:
        explicit ZipWriter(std::ostream& out) : out_(out) {}
        // Changes `archive`, the one read from `file`, where it is: keep() the entries that stay as they are and add() the others, which go
        // behind its end. Until finish() has written the new list at the very end, the file is still the old archive (ZipReader).
        ZipWriter(std::iostream& file, const ZipReader& archive);

        // Takes the archive's entry of this name when it holds `size` bytes; false when there is none.
        bool keep(const std::string& name, std::size_t size);
        // After finish(): writes zeros over the content of the archive's entries that were not kept, so what was deleted is not left in the file.
        void wipeDropped();

        // `compress` false stores the bytes as they are (a JPEG or PNG gets no smaller).
        void add(const std::string& name, std::string_view bytes, bool compress);
        void finish();

    private:
        struct Entry {
            std::string name;
            std::uint32_t crc = 0;
            std::uint32_t packed = 0;
            std::uint32_t size = 0;
            std::uint32_t offset = 0;
            bool deflated = false;
        };

        void write(std::string_view bytes);

        std::ostream& out_;
        std::iostream* file_ = nullptr;
        const ZipReader* archive_ = nullptr;
        std::vector<Entry> entries_;
        std::uint64_t at_ = 0;
    };

    // Reads the entries of a zip archive (stored or deflated ones). The stream must outlive it.
    // @reflect ignore=true
    class ZipReader {
    public:
        // True when the bytes start as a zip archive's do.
        static bool recognises(std::string_view head);

        // Throws std::runtime_error when the stream is no whole archive. An archive that was being changed when the program stopped (ZipWriter)
        // is read as it was before.
        explicit ZipReader(std::istream& in);

        // How long the stream is, and whether the archive goes to its end.
        std::uint64_t length() const { return length_; }
        bool whole() const { return end_ == length_; }
        // What this entry takes in the archive; 0 when there is none.
        std::uint64_t taken(const std::string& name) const;

        std::vector<std::string> names() const;
        bool has(const std::string& name) const;
        // Nothing when there is no such entry; throws std::runtime_error when it is damaged (its checksum is wrong, too).
        std::optional<std::string> read(const std::string& name);

    private:
        struct Entry {
            std::string name;
            std::uint32_t crc = 0;
            std::uint32_t packed = 0;
            std::uint32_t size = 0;
            std::uint32_t offset = 0;
            std::uint16_t method = 0;
        };

        friend class ZipWriter;

        std::string bytesAt(std::uint64_t offset, std::size_t count);
        const Entry* find(const std::string& name) const;
        // Reads the entries that the end record at `at` lists; false when it is no end record or its list is damaged.
        bool readList(std::uint64_t at);

        std::istream& in_;
        std::uint64_t length_ = 0;
        std::uint64_t end_ = 0;   // where the end record ends
        std::vector<Entry> entries_;
    };

}
