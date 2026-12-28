#include "curvy/document/picture.h"

#include "curvy/base/contenthash.h"
#include "curvy/base/lrucache.h"

#include <newui/imagedecode.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace curvy {

    namespace {

        constexpr int kLevels = 16;

        struct Store {
            std::mutex guard;
            std::unordered_map<std::string, std::weak_ptr<const Picture>> pictures;
            std::mutex cacheGuard;
            LruCache<std::uint64_t, BLImage> cache{pictures::kDecodedLimit};   // by serial * kLevels + level
            std::atomic<std::uint64_t> serials{0};
        };

        // Never freed: the last picture may go after everything static.
        Store& store() {
            static Store* all = new Store;
            return *all;
        }

        std::string lowerExtension(const std::string& path) {
            std::string extension = std::filesystem::u8path(path).extension().u8string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return extension;
        }

        constexpr std::array<const char*, 10> kExtensions = {".png", ".jpg", ".jpeg", ".jfif", ".webp", ".tif", ".tiff", ".bmp", ".gif", ".qoi"};

        bool readFile(const std::string& path, std::string& bytes, std::string* error) {
            std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
            if (in) {
                bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            if (!in || in.bad()) {
                if (error != nullptr) {
                    *error = "the file could not be opened";
                }
                return false;
            }
            return true;
        }

        std::int64_t timeOf(const std::string& path) {
            std::error_code problem;
            const auto time = std::filesystem::last_write_time(std::filesystem::u8path(path), problem);
            return problem ? 0 : std::int64_t(time.time_since_epoch().count());
        }

        // Half as wide and high, each pixel the mean of four.
        BLImage halved(const BLImage& image) {
            BLImageData from, to;
            const int w = image.width(), h = image.height();
            BLImage small((w + 1) / 2, (h + 1) / 2, BL_FORMAT_PRGB32);
            if (image.get_data(&from) != BL_SUCCESS || small.make_mutable(&to) != BL_SUCCESS) {
                return BLImage();
            }
            const auto row = [&from](int y) { return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(from.pixel_data) + std::intptr_t(y) * from.stride); };
            for (int y = 0; y < small.height(); ++y) {
                const std::uint32_t* above = row(y * 2);
                const std::uint32_t* below = row((std::min)(y * 2 + 1, h - 1));
                auto* out = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(to.pixel_data) + std::intptr_t(y) * to.stride);
                for (int x = 0; x < small.width(); ++x) {
                    const int left = x * 2, right = (std::min)(left + 1, w - 1);
                    const std::uint32_t four[] = {above[left], above[right], below[left], below[right]};
                    std::uint32_t even = 0x00020002u, odd = 0x00020002u;   // two channels at a time, rounded
                    for (const std::uint32_t pixel : four) {
                        even += pixel & 0x00FF00FFu;
                        odd += (pixel >> 8) & 0x00FF00FFu;
                    }
                    out[x] = ((even >> 2) & 0x00FF00FFu) | (((odd >> 2) & 0x00FF00FFu) << 8);
                }
            }
            return small;
        }

        std::size_t sizeOf(const BLImage& image) {
            return std::size_t(image.width()) * std::size_t(image.height()) * 4;
        }

        void keepPixels(std::uint64_t key, const BLImage& image) {
            Store& all = store();
            std::lock_guard<std::mutex> hold(all.cacheGuard);
            all.cache.put(key, image, sizeOf(image));
        }

    }

    namespace {

        // The one in use with the picture's key, or else this one, which is then in use. `replace`: this one in either case.
        PictureHandle enter(std::shared_ptr<Picture> picture, bool replace) {
            Store& all = store();
            std::lock_guard<std::mutex> hold(all.guard);
            for (auto it = all.pictures.begin(); it != all.pictures.end();) {
                it = it->second.expired() ? all.pictures.erase(it) : std::next(it);
            }
            std::weak_ptr<const Picture>& kept = all.pictures[picture->key()];
            if (!replace) {
                if (PictureHandle there = kept.lock()) {
                    return there;
                }
            }
            kept = picture;
            return picture;
        }

        // Decodes the bytes once, for the size and to know that they are a picture, and keeps the pixels for the first drawing.
        PictureHandle made(const std::string& key, const std::string& name, const std::string& path, std::string bytes, std::int64_t written, std::string* error) {
            BLImage image;
            if (!newui::decodeImage(bytes.data(), bytes.size(), image, error)) {
                return nullptr;
            }
            auto picture = std::make_shared<Picture>(key, name, path, std::make_shared<const std::string>(std::move(bytes)), image.width(), image.height(), written);
            const std::uint64_t serial = picture->serial();
            const PictureHandle entered = enter(std::move(picture), !path.empty());
            if (entered->serial() == serial) {
                keepPixels(serial * kLevels, image);
            }
            return entered;
        }

        std::string nameOf(const std::string& path) {
            return std::filesystem::u8path(path).filename().u8string();
        }

    }

    Picture::Picture(std::string key, std::string name, std::string path, std::shared_ptr<const std::string> bytes, int width, int height,
                     std::int64_t written)
        : key_(std::move(key)), name_(std::move(name)), path_(std::move(path)), bytes_(std::move(bytes)), extension_(pictures::extensionOf(*bytes_)),
          width_(width), height_(height), serial_(++store().serials), written_(written) {}

    Picture::~Picture() {
        Store& all = store();
        std::lock_guard<std::mutex> hold(all.cacheGuard);
        for (int level = 0; level < kLevels; ++level) {
            all.cache.erase(serial_ * kLevels + std::uint64_t(level));
        }
    }

    BLImage Picture::pixels(int level) const {
        level = std::clamp(level, 0, kLevels - 1);
        const auto kept = [this](int at) {
            Store& all = store();
            std::lock_guard<std::mutex> hold(all.cacheGuard);
            const BLImage* found = all.cache.find(serial_ * kLevels + std::uint64_t(at));
            return found != nullptr ? *found : BLImage();
        };
        BLImage image = kept(level);
        if (!image.is_empty() || unreadable_) {
            return image;
        }
        std::lock_guard<std::mutex> once(decoding_);
        int from = level;
        for (; from >= 0; --from) {
            image = kept(from);
            if (!image.is_empty()) {
                break;
            }
        }
        if (from < 0) {
            if (!newui::decodeImage(bytes_->data(), bytes_->size(), image)) {
                unreadable_ = true;
                return BLImage();
            }
            from = 0;
            keepPixels(serial_ * kLevels, image);
        }
        for (; from < level && (image.width() > 1 || image.height() > 1); ++from) {
            image = halved(image);
            keepPixels(serial_ * kLevels + std::uint64_t(from) + 1, image);
        }
        return image;
    }

    PictureHandle pictures::add(std::string bytes, const std::string& name, std::string* error) {
        const std::string key = contentHash(bytes);
        if (PictureHandle there = find(key)) {
            return there;
        }
        return made(key, name, std::string(), std::move(bytes), 0, error);
    }

    PictureHandle pictures::add(std::string bytes, const std::string& name, int width, int height) {
        if (width <= 0 || height <= 0) {
            return add(std::move(bytes), name);
        }
        const std::string key = contentHash(bytes);
        if (PictureHandle there = find(key)) {
            return there;
        }
        return enter(std::make_shared<Picture>(key, name, std::string(), std::make_shared<const std::string>(std::move(bytes)), width, height), false);
    }

    PictureHandle pictures::embed(const std::string& path, std::string* error) {
        std::string bytes;
        return readFile(path, bytes, error) ? add(std::move(bytes), nameOf(path), error) : nullptr;
    }

    PictureHandle pictures::link(const std::string& path, std::string* error) {
        const std::string key = linkKey(path);
        const std::int64_t written = timeOf(path);
        PictureHandle there = find(key);
        if (there != nullptr && written != 0 && there->written() == written) {
            return there;
        }
        std::string bytes;
        return readFile(path, bytes, error) ? made(key, nameOf(path), path, std::move(bytes), written, error) : nullptr;
    }

    PictureHandle pictures::find(const std::string& key) {
        Store& all = store();
        std::lock_guard<std::mutex> hold(all.guard);
        const auto found = all.pictures.find(key);
        return found != all.pictures.end() ? found->second.lock() : nullptr;
    }

    std::string pictures::linkKey(const std::string& path) {
        return "link:" + path;
    }

    std::string pictures::extensionOf(const std::string& bytes) {
        const auto starts = [&bytes](std::string_view mark, std::size_t at = 0) { return bytes.size() >= at + mark.size() && std::string_view(bytes).substr(at, mark.size()) == mark; };
        if (starts("\x89PNG\r\n")) {
            return "png";
        }
        if (starts("\xFF\xD8\xFF")) {
            return "jpg";
        }
        if (starts("RIFF") && starts("WEBP", 8)) {
            return "webp";
        }
        if (starts(std::string_view("II*\0", 4)) || starts(std::string_view("MM\0*", 4))) {
            return "tif";
        }
        if (starts("GIF8")) {
            return "gif";
        }
        if (starts("qoif")) {
            return "qoi";
        }
        return starts("BM") ? "bmp" : std::string();
    }

    bool pictures::isPictureFile(const std::string& path) {
        const std::string extension = lowerExtension(path);
        return std::any_of(kExtensions.begin(), kExtensions.end(), [&extension](const char* own) { return extension == own; });
    }

    std::string pictures::filePatterns() {
        std::string patterns;
        for (const char* extension : kExtensions) {
            patterns += (patterns.empty() ? "*" : ";*") + std::string(extension);
        }
        return patterns;
    }

    std::size_t pictures::decodedBytes() {
        Store& all = store();
        std::lock_guard<std::mutex> hold(all.cacheGuard);
        return all.cache.bytes();
    }

    void pictures::setDecodedLimit(std::size_t bytes) {
        Store& all = store();
        std::lock_guard<std::mutex> hold(all.cacheGuard);
        all.cache.setLimit(bytes);
    }

}
