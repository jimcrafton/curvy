#include "curvy/base/zipfile.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace curvy {

    namespace {

        constexpr std::uint32_t kLocalMark = 0x04034b50;
        constexpr std::uint32_t kEntryMark = 0x02014b50;
        constexpr std::uint32_t kEndMark = 0x06054b50;
        constexpr std::uint16_t kUtf8Names = 0x0800;
        constexpr std::uint16_t kDeflated = 8;
        constexpr std::uint32_t kDate = 0x00210000;   // 1980-01-01 00:00: the same document always gives the same bytes
        constexpr std::size_t kLocalSize = 30, kEntrySize = 46, kEndSize = 22;
        constexpr std::uint64_t kMost = 0xFFFFFFFEull;

        void put16(std::string& out, std::uint32_t value) {
            out += char(value & 0xFF);
            out += char((value >> 8) & 0xFF);
        }

        void put32(std::string& out, std::uint32_t value) {
            put16(out, value & 0xFFFF);
            put16(out, value >> 16);
        }

        std::uint32_t get16(const std::string& bytes, std::size_t at) {
            return std::uint32_t(std::uint8_t(bytes[at])) | (std::uint32_t(std::uint8_t(bytes[at + 1])) << 8);
        }

        std::uint32_t get32(const std::string& bytes, std::size_t at) {
            return get16(bytes, at) | (get16(bytes, at + 2) << 16);
        }

        std::uint32_t crcOf(std::string_view bytes) {
            return std::uint32_t(crc32_z(crc32_z(0, nullptr, 0), reinterpret_cast<const Bytef*>(bytes.data()), bytes.size()));
        }

        [[noreturn]] void damaged(const std::string& what) {
            throw std::runtime_error("the package is damaged: " + what);
        }

        // The zlib here is built without allocators of its own (Z_SOLO).
        z_stream newStream() {
            z_stream stream{};
            stream.zalloc = [](voidpf, uInt items, uInt size) -> voidpf { return std::calloc(items, size); };
            stream.zfree = [](voidpf, voidpf address) { std::free(address); };
            return stream;
        }

        std::string packed(std::string_view bytes) {
            z_stream stream = newStream();
            if (deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
                throw std::runtime_error("the package could not be compressed");
            }
            std::string out(deflateBound(&stream, uLong(bytes.size())), '\0');
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.data()));
            stream.avail_in = uInt(bytes.size());
            stream.next_out = reinterpret_cast<Bytef*>(out.data());
            stream.avail_out = uInt(out.size());
            const int status = deflate(&stream, Z_FINISH);
            out.resize(out.size() - stream.avail_out);
            deflateEnd(&stream);
            if (status != Z_STREAM_END) {
                throw std::runtime_error("the package could not be compressed");
            }
            return out;
        }

        std::string unpacked(const std::string& bytes, std::size_t size, const std::string& name) {
            // Deflate makes nothing more than 1032 times smaller: a size past that is a lie, not to be given memory.
            if (std::uint64_t(size) > std::uint64_t(bytes.size()) * 1032 + 64) {
                damaged(name);
            }
            std::string out(size + 1, '\0');   // one more, so that data longer than it says shows
            z_stream stream = newStream();
            if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
                damaged(name);
            }
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(bytes.data()));
            stream.avail_in = uInt(bytes.size());
            stream.next_out = reinterpret_cast<Bytef*>(out.data());
            stream.avail_out = uInt(out.size());
            const int status = inflate(&stream, Z_FINISH);
            const bool whole = status == Z_STREAM_END && stream.avail_out == 1;
            inflateEnd(&stream);
            if (!whole) {
                damaged(name);
            }
            out.resize(size);
            return out;
        }

    }

    ZipWriter::ZipWriter(std::iostream& file, const ZipReader& archive) : out_(file), file_(&file), archive_(&archive), at_(archive.length()) {
        file.clear();
        file.seekp(std::streamoff(at_));
    }

    bool ZipWriter::keep(const std::string& name, std::size_t size) {
        const ZipReader::Entry* old = archive_ != nullptr ? archive_->find(name) : nullptr;
        if (old == nullptr || old->size != size || (old->method != 0 && old->method != kDeflated)) {
            return false;
        }
        Entry entry;
        entry.name = name;
        entry.crc = old->crc;
        entry.packed = old->packed;
        entry.size = old->size;
        entry.offset = old->offset;
        entry.deflated = old->method == kDeflated;
        entries_.push_back(std::move(entry));
        return true;
    }

    void ZipWriter::wipeDropped() {
        if (archive_ == nullptr) {
            return;
        }
        const std::string zeros(std::size_t(1) << 16, '\0');
        for (const ZipReader::Entry& old : archive_->entries_) {
            const bool kept = std::any_of(entries_.begin(), entries_.end(), [&old](const Entry& entry) { return entry.offset == old.offset; });
            if (kept) {
                continue;
            }
            // The entry's head stays: the first one is what the file is recognised by.
            std::string head(kLocalSize, '\0');
            file_->seekg(std::streamoff(old.offset));
            file_->read(head.data(), std::streamsize(head.size()));
            if (!*file_ || get32(head, 0) != kLocalMark) {
                file_->clear();
                continue;
            }
            file_->seekp(std::streamoff(std::uint64_t(old.offset) + kLocalSize + get16(head, 26) + get16(head, 28)));
            for (std::size_t left = old.packed; left > 0;) {
                const std::size_t count = (std::min)(left, zeros.size());
                file_->write(zeros.data(), std::streamsize(count));
                left -= count;
            }
        }
    }

    void ZipWriter::write(std::string_view bytes) {
        out_.write(bytes.data(), std::streamsize(bytes.size()));
        at_ += bytes.size();
    }

    void ZipWriter::add(const std::string& name, std::string_view bytes, bool compress) {
        if (bytes.size() > kMost || at_ + bytes.size() + name.size() + kLocalSize > kMost || entries_.size() >= 0xFFFE || name.size() > 0xFFFF) {
            throw std::runtime_error("the package would be larger than 4 GB");
        }
        const std::string small = compress ? packed(bytes) : std::string();
        const std::string_view stored = compress ? std::string_view(small) : bytes;
        Entry entry;
        entry.name = name;
        entry.crc = crcOf(bytes);
        entry.packed = std::uint32_t(stored.size());
        entry.size = std::uint32_t(bytes.size());
        entry.offset = std::uint32_t(at_);
        entry.deflated = compress;
        std::string head;
        put32(head, kLocalMark);
        put16(head, 20);
        put16(head, kUtf8Names);
        put16(head, compress ? kDeflated : 0);
        put32(head, kDate);
        put32(head, entry.crc);
        put32(head, entry.packed);
        put32(head, entry.size);
        put16(head, std::uint32_t(name.size()));
        put16(head, 0);
        write(head);
        write(name);
        write(stored);
        entries_.push_back(std::move(entry));
    }

    void ZipWriter::finish() {
        const std::uint64_t start = at_;
        std::string list;
        for (const Entry& entry : entries_) {
            put32(list, kEntryMark);
            put16(list, 20);
            put16(list, 20);
            put16(list, kUtf8Names);
            put16(list, entry.deflated ? kDeflated : 0);
            put32(list, kDate);
            put32(list, entry.crc);
            put32(list, entry.packed);
            put32(list, entry.size);
            put16(list, std::uint32_t(entry.name.size()));
            put16(list, 0);
            put16(list, 0);
            put16(list, 0);
            put16(list, 0);
            put32(list, 0);
            put32(list, entry.offset);
            list += entry.name;
        }
        if (start + list.size() + kEndSize > kMost) {
            throw std::runtime_error("the package would be larger than 4 GB");
        }
        const std::uint32_t size = std::uint32_t(list.size());
        put32(list, kEndMark);
        put16(list, 0);
        put16(list, 0);
        put16(list, std::uint32_t(entries_.size()));
        put16(list, std::uint32_t(entries_.size()));
        put32(list, size);
        put32(list, std::uint32_t(start));
        put16(list, 0);
        write(list);
    }

    bool ZipReader::recognises(std::string_view head) {
        return head.substr(0, 4) == std::string_view("PK\x03\x04", 4);
    }

    std::string ZipReader::bytesAt(std::uint64_t offset, std::size_t count) {
        if (offset > length_ || count > length_ - offset) {
            damaged("it ends too soon");
        }
        std::string bytes(count, '\0');
        in_.clear();
        in_.seekg(std::streamoff(offset));
        in_.read(bytes.data(), std::streamsize(count));
        if (std::size_t(in_.gcount()) != count) {
            damaged("it ends too soon");
        }
        return bytes;
    }

    ZipReader::ZipReader(std::istream& in) : in_(in) {
        in_.seekg(0, std::ios::end);
        length_ = std::uint64_t((std::max)(std::streamoff(in_.tellg()), std::streamoff(0)));
        if (length_ < kEndSize) {
            damaged("it ends too soon");
        }
        // The end record is last, behind it at most a comment of 64 KB.
        // Further back lies the one of an archive that was being changed.
        constexpr std::uint64_t kBlock = 1 << 20;
        std::uint64_t to = length_ - kEndSize + 1;   // the records that start before this are still to be looked at
        while (to > 0) {
            const std::uint64_t from = to > kBlock ? to - kBlock : 0;
            const std::string block = bytesAt(from, std::size_t(to - from) + 3);
            for (std::size_t at = std::size_t(to - from); at-- > 0;) {
                if (get32(block, at) == kEndMark && readList(from + at)) {
                    return;
                }
            }
            to = from;
        }
        damaged("it has no list of what is in it");
    }

    bool ZipReader::readList(std::uint64_t at) {
        const std::string end = bytesAt(at, kEndSize);
        const std::size_t count = get16(end, 10), size = get32(end, 12);
        const std::uint64_t start = get32(end, 16);
        if (start + size != at) {
            return false;
        }
        entries_.clear();
        const std::string list = bytesAt(start, size);
        std::size_t next = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (next + kEntrySize > list.size() || get32(list, next) != kEntryMark) {
                return false;
            }
            Entry entry;
            entry.method = std::uint16_t(get16(list, next + 10));
            entry.crc = get32(list, next + 16);
            entry.packed = get32(list, next + 20);
            entry.size = get32(list, next + 24);
            entry.offset = get32(list, next + 42);
            const std::size_t name = get16(list, next + 28), rest = std::size_t(get16(list, next + 30)) + get16(list, next + 32);
            if (next + kEntrySize + name + rest > list.size()) {
                return false;
            }
            entry.name = list.substr(next + kEntrySize, name);
            next += kEntrySize + name + rest;
            entries_.push_back(std::move(entry));
        }
        end_ = at + kEndSize + get16(end, 20);
        return true;
    }

    const ZipReader::Entry* ZipReader::find(const std::string& name) const {
        const auto found = std::find_if(entries_.begin(), entries_.end(), [&name](const Entry& entry) { return entry.name == name; });
        return found == entries_.end() ? nullptr : &*found;
    }

    std::uint64_t ZipReader::taken(const std::string& name) const {
        const Entry* entry = find(name);
        return entry == nullptr ? 0 : std::uint64_t(entry->packed) + kLocalSize + entry->name.size();
    }

    std::vector<std::string> ZipReader::names() const {
        std::vector<std::string> names;
        for (const Entry& entry : entries_) {
            names.push_back(entry.name);
        }
        return names;
    }

    bool ZipReader::has(const std::string& name) const {
        return find(name) != nullptr;
    }

    std::optional<std::string> ZipReader::read(const std::string& name) {
        const Entry* found = find(name);
        if (found == nullptr) {
            return std::nullopt;
        }
        const std::string head = bytesAt(found->offset, kLocalSize);
        if (get32(head, 0) != kLocalMark) {
            damaged(name);
        }
        const std::uint64_t start = std::uint64_t(found->offset) + kLocalSize + get16(head, 26) + get16(head, 28);
        std::string bytes = bytesAt(start, found->packed);
        if (found->method == kDeflated) {
            bytes = unpacked(bytes, found->size, name);
        } else if (found->method != 0 || found->packed != found->size) {
            damaged(name);
        }
        if (crcOf(bytes) != found->crc) {
            damaged(name);
        }
        return bytes;
    }

}
