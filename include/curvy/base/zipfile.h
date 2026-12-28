#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace curvy {

    // Writes a zip archive entry by entry: add() each, then finish(). Names are UTF-8 with '/' between folders. No zip64: an archive of 4 GB or
    // more is refused with std::runtime_error.
    // @reflect ignore=true
    class ZipWriter {
    public:
        explicit ZipWriter(std::ostream& out) : out_(out) {}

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
        std::vector<Entry> entries_;
        std::uint64_t at_ = 0;
    };

    // Reads the entries of a zip archive (stored or deflated ones). The stream must outlive it.
    // @reflect ignore=true
    class ZipReader {
    public:
        // True when the bytes start as a zip archive's do.
        static bool recognises(std::string_view head);

        // Throws std::runtime_error when the stream is no whole archive.
        explicit ZipReader(std::istream& in);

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

        std::string bytesAt(std::uint64_t offset, std::size_t count);

        std::istream& in_;
        std::uint64_t length_ = 0;
        std::vector<Entry> entries_;
    };

}
