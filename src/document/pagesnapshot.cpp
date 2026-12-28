#include "curvy/document/pagesnapshot.h"

#include "curvy/base/base64.h"
#include "curvy/base/zipfile.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <json5/json5.hpp>
#include <json5/json5_input.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>

namespace curvy {

    namespace {

        std::string stringIn(const json5::value& object, const char* key) {
            if (!object.is_object()) {
                return std::string();
            }
            for (auto [name, child] : json5::object_view(object)) {
                if (std::string_view(name) == key && child.is_string()) {
                    return child.get_c_str();
                }
            }
            return std::string();
        }

        json5::value valueIn(const json5::value& object, const char* key) {
            if (object.is_object()) {
                for (auto [name, child] : json5::object_view(object)) {
                    if (std::string_view(name) == key) {
                        return child;
                    }
                }
            }
            return json5::value();
        }

        // Finds the end of the top-level `meta` object in json5 text read so far, skipping strings and comments. The file writes meta right
        // after format and version, so the scan stops early.
        class MetaScan {
        public:
            // Scans from where the last call stopped; true once meta's closing brace is found (end() is just past it).
            bool feed(const std::string& text) {
                for (; pos_ < text.size(); ++pos_) {
                    const char c = text[pos_];
                    if (lineComment_) {
                        lineComment_ = c != '\n';
                        continue;
                    }
                    if (blockComment_) {
                        if (c == '/' && pos_ > 0 && text[pos_ - 1] == '*') {
                            blockComment_ = false;
                        }
                        continue;
                    }
                    if (quote_ != 0) {
                        if (escaped_) {
                            escaped_ = false;
                        } else if (c == '\\') {
                            escaped_ = true;
                        } else if (c == quote_) {
                            quote_ = 0;
                        }
                        continue;
                    }
                    if (c == '/' && pos_ + 1 < text.size() && (text[pos_ + 1] == '/' || text[pos_ + 1] == '*')) {
                        lineComment_ = text[pos_ + 1] == '/';
                        blockComment_ = !lineComment_;
                        ++pos_;
                        continue;
                    }
                    if (c == '"' || c == '\'') {
                        quote_ = c;
                    } else if (c == '{' || c == '[') {
                        if (depth_ == 1 && c == '{' && keyBefore(text, pos_) == "meta") {
                            inMeta_ = true;
                        }
                        ++depth_;
                    } else if (c == '}' || c == ']') {
                        --depth_;
                        if (depth_ == 1 && inMeta_) {
                            end_ = pos_ + 1;
                            ++pos_;
                            return true;
                        }
                        if (depth_ <= 0) {
                            ++pos_;
                            return false;   // the whole file, and no meta in it
                        }
                    }
                }
                return false;
            }

            std::size_t end() const { return end_; }

        private:
            // The key a value at `brace` belongs to: back over spaces and its ':' to the name or quoted string before it.
            static std::string keyBefore(const std::string& text, std::size_t brace) {
                const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
                std::size_t i = brace;
                while (i > 0 && space(text[i - 1])) {
                    --i;
                }
                if (i == 0 || text[i - 1] != ':') {
                    return std::string();
                }
                --i;
                while (i > 0 && space(text[i - 1])) {
                    --i;
                }
                if (i >= 2 && (text[i - 1] == '"' || text[i - 1] == '\'')) {
                    const std::size_t close = i - 1;
                    const std::size_t open = text.rfind(text[close], close - 1);
                    return open == std::string::npos ? std::string() : text.substr(open + 1, close - open - 1);
                }
                const std::size_t end = i;
                while (i > 0 && (std::isalnum(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == '_' || text[i - 1] == '$')) {
                    --i;
                }
                return text.substr(i, end - i);
            }

            std::size_t pos_ = 0;
            std::size_t end_ = 0;
            int depth_ = 0;
            char quote_ = 0;
            bool escaped_ = false;
            bool lineComment_ = false;
            bool blockComment_ = false;
            bool inMeta_ = false;
        };

    }

    BLImage renderPageSnapshot(SketchDocument& document, int side) {
        const std::vector<NodeRef> boards = document.artboards();
        const Artboard first = boards.empty() ? Artboard() : document.artboard(boards.front());
        const BLRect sheet = first.rect;
        const double width = sheet.w, height = sheet.h;
        if (!(width > 0.0) || !(height > 0.0) || side <= 0) {
            return BLImage();
        }
        const double scale = double(side) / (std::max)(width, height);
        jitnodes::RenderView view;
        view.transform = jitnodes::Matrix2D::translation(-sheet.x, -sheet.y).then(jitnodes::Matrix2D::scaling(scale));
        view.width = (std::max)(1, int(std::lround(width * scale)));
        view.height = (std::max)(1, int(std::lround(height * scale)));
        const jitnodes::NodeId id = document.rendererNode();
        auto* renderer = id != jitnodes::invalidNodeId && document.network().hasNode(id) ? dynamic_cast<RenderNode*>(&document.network().node(id)) : nullptr;
        if (renderer != nullptr) {
            try {
                return renderer->renderAt(document.artworkIn(sheet), view, &document.network(), 0, &first)->image();
            } catch (const std::exception&) {
            }
        }
        BLImage page(view.width, view.height, BL_FORMAT_PRGB32);
        BLContext ctx(page);
        ctx.clear_all();
        if (!first.transparent()) {
            ctx.fill_all(first.background.toBLRgba32());
        }
        ctx.end();
        return page;
    }

    std::string encodePng(const BLImage& image) {
        if (image.is_empty()) {
            return std::string();
        }
        BLImageCodec codec;
        BLArray<uint8_t> bytes;
        if (codec.find_by_name("PNG") != BL_SUCCESS || image.write_to_data(bytes, codec) != BL_SUCCESS) {
            return std::string();
        }
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    BLImage decodePng(const std::string& bytes) {
        BLImage image;
        BLImageCodec codec;
        BLArray<BLImageCodec> codecs;
        if (bytes.empty() || codec.find_by_name("PNG") != BL_SUCCESS || codecs.append(codec) != BL_SUCCESS ||
            image.read_from_data(bytes.data(), bytes.size(), codecs) != BL_SUCCESS) {
            return BLImage();
        }
        return image;
    }

    namespace {

        // `text` read from the start of a file, `scan` fed with it, `found` whether it reached meta's end.
        std::optional<CurvyFileInfo> infoOf(const std::string& text, const MetaScan& scan, bool found);

        std::string readWhole(const std::filesystem::path& file) {
            std::ifstream in(file, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }

    }

    StoredSnapshot storeSnapshotInFile(SketchDocument& document, const std::string& path, const std::string& original,
                                       std::filesystem::file_time_type written, const std::string& png) {
        const std::filesystem::path file = std::filesystem::u8path(path);
        std::error_code problem;
        const std::filesystem::file_status status = std::filesystem::status(file, problem);
        if (problem || (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none) {
            return StoredSnapshot::ReadOnly;
        }
        MetaScan scan;
        const bool found = scan.feed(original);
        const std::optional<CurvyFileInfo> info = infoOf(original, scan, found);
        if (!info || info->version != kCurvyFileVersion) {
            return StoredSnapshot::OtherVersion;
        }

        const SketchDocument::FileStamp stamp{info->appVersion, info->saved};
        std::string text;
        try {
            document.setSnapshot(std::string());
            if (document.fileText(path, &stamp) != original) {
                document.setSnapshot(png);
                return StoredSnapshot::NotRoundTrip;
            }
            document.setSnapshot(png);
            text = document.fileText(path, &stamp);
        } catch (const std::exception&) {
            return StoredSnapshot::NotRoundTrip;
        }

        const std::filesystem::file_time_type now = std::filesystem::last_write_time(file, problem);
        if (problem || now != written || readWhole(file) != original) {
            return StoredSnapshot::Changed;
        }
        std::filesystem::path temporary = file;
        temporary += ".snapshot.tmp";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out << text;
            out.flush();
            if (!out) {
                out.close();
                std::filesystem::remove(temporary, problem);
                return StoredSnapshot::WriteFailed;
            }
        }
        std::filesystem::last_write_time(temporary, written, problem);   // the rename keeps it: the file reads as saved when it was
        std::filesystem::rename(temporary, file, problem);
        if (problem) {
            std::filesystem::remove(temporary, problem);
            return StoredSnapshot::WriteFailed;
        }
        return StoredSnapshot::Written;
    }

    std::optional<CurvyFileInfo> readCurvyFileInfo(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        std::string text;
        MetaScan scan;
        bool found = false;
        char head[4] = {};
        in.read(head, sizeof(head));
        const bool package = ZipReader::recognises(std::string_view(head, std::size_t(in.gcount())));
        in.clear();
        in.seekg(0);
        if (package) {
            try {
                text = ZipReader(in).read("drawing.json5").value_or(std::string());
            } catch (const std::exception&) {
                return std::nullopt;
            }
            found = scan.feed(text);
            return infoOf(text, scan, found);
        }
        char chunk[64 * 1024];
        while (!found && in) {
            in.read(chunk, sizeof(chunk));
            text.append(chunk, std::size_t(in.gcount()));
            found = scan.feed(text);
        }
        return infoOf(text, scan, found);
    }

    namespace {

    std::optional<CurvyFileInfo> infoOf(const std::string& text, const MetaScan& scan, bool found) {
        // From the start to meta's end, closed: format, version and meta. Without a meta the whole file is parsed.
        const std::string head = found ? text.substr(0, scan.end()) + "}" : text;
        json5::document parsed;
        if (json5::from_string(head, parsed)) {
            return std::nullopt;
        }
        const json5::value root = parsed;
        if (stringIn(root, "format") != "curvy") {
            return std::nullopt;
        }
        CurvyFileInfo info;
        const json5::value version = valueIn(root, "version");
        info.version = version.is_number() ? int(version.get<double>()) : 0;
        const json5::value meta = valueIn(root, "meta");
        info.saved = stringIn(meta, "saved");
        info.appVersion = stringIn(meta, "appVersion");
        if (const std::optional<std::string> png = decodeBase64(stringIn(meta, "snapshot"))) {
            info.snapshot = decodePng(*png);
        }
        return info;
    }

    }

}
