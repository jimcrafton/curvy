#pragma once

#include <blend2d/blend2d.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace curvy {

    // A picture file's bytes, kept once however many images, undo steps and documents use it (docs/images-symbols-undo-plan.md). It never
    // changes; whoever uses it holds a PictureHandle, and it goes with the last one. The bytes stay as they came, so what is saved or exported is
    // the same file; the pixels are decoded when they are asked for and kept in a cache all pictures share.
    // @reflect ignore=true
    class Picture {
    public:
        Picture(std::string key, std::string name, std::string path, std::shared_ptr<const std::string> bytes, int width, int height,
                std::int64_t written = 0);
        ~Picture();
        Picture(const Picture&) = delete;
        Picture& operator=(const Picture&) = delete;

        // The hash of the bytes, or for a linked picture pictures::linkKey(path): how cooked artwork names it.
        const std::string& key() const { return key_; }
        // The name of the file it came from ("photo.jpg").
        const std::string& name() const { return name_; }
        // The file it is linked to; empty for an embedded one.
        const std::string& path() const { return path_; }
        const std::string& bytes() const { return *bytes_; }
        const std::shared_ptr<const std::string>& sharedBytes() const { return bytes_; }
        // "png", "jpg" ..., by the bytes.
        const std::string& extension() const { return extension_; }
        // Upright, in pixels.
        int width() const { return width_; }
        int height() const { return height_; }

        // The pixels as sRGB, each level half the size of the one before. An empty image when the bytes cannot be read. On any thread.
        BLImage pixels(int level = 0) const;

        // Another number for each picture made.
        std::uint64_t serial() const { return serial_; }
        // The linked file's time when it was read.
        std::int64_t written() const { return written_; }

    private:
        std::string key_;
        std::string name_;
        std::string path_;
        std::shared_ptr<const std::string> bytes_;
        std::string extension_;
        int width_ = 0;
        int height_ = 0;
        std::uint64_t serial_ = 0;
        std::int64_t written_ = 0;
        mutable std::mutex decoding_;
        mutable std::atomic<bool> unreadable_{false};
    };

    using PictureHandle = std::shared_ptr<const Picture>;

    // The pictures in use, by key. All of it may be called on any thread.
    namespace pictures {

        // The embedded picture of these bytes; the one in use already when there is one. Null, with `error` said, when they are no picture.
        PictureHandle add(std::string bytes, const std::string& name, std::string* error = nullptr);
        // The same for bytes a document saved with their size, which are not decoded until they are drawn.
        PictureHandle add(std::string bytes, const std::string& name, int width, int height);
        // Reads the file into an embedded picture.
        PictureHandle embed(const std::string& path, std::string* error = nullptr);
        // The picture linked to this file, read again when the file was written since.
        PictureHandle link(const std::string& path, std::string* error = nullptr);
        // One in use; null when nothing holds it.
        PictureHandle find(const std::string& key);
        std::string linkKey(const std::string& path);

        // What the first bytes say the file is ("png", "jpg", "webp", "tif", "bmp", "gif", "qoi"); empty for anything else.
        std::string extensionOf(const std::string& bytes);
        // Whether the file's extension is a picture's.
        bool isPictureFile(const std::string& path);
        // "*.png;*.jpg;..." for a file dialog.
        std::string filePatterns();

        // What the decoded pixels take now, and may take: past it the ones not drawn for the longest go.
        std::size_t decodedBytes();
        void setDecodedLimit(std::size_t bytes);
        inline constexpr std::size_t kDecodedLimit = std::size_t(512) * 1024 * 1024;

    }

}
