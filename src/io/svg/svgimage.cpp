#include "curvy/io/svg/svgimage.h"

#include "curvy/base/base64.h"
#include "curvy/document/pagesnapshot.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace curvy::svg {

    namespace {

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        std::string percentDecoded(const std::string& text) {
            std::string out;
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '%' && i + 2 < text.size() && std::isxdigit((unsigned char)text[i + 1]) && std::isxdigit((unsigned char)text[i + 2])) {
                    out += char(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
                    i += 2;
                } else {
                    out += text[i];
                }
            }
            return out;
        }

        std::string percentEncoded(const std::string& path) {
            static const char* digits = "0123456789ABCDEF";
            std::string out;
            for (const char c : path) {
                const auto byte = (unsigned char)c;
                if (byte < 128 && (std::isalnum(byte) || std::string("-._~/!$'()*+,;=@").find(c) != std::string::npos)) {
                    out += c;
                } else {
                    out += '%';
                    out += digits[byte >> 4];
                    out += digits[byte & 15];
                }
            }
            return out;
        }

    }

    std::optional<std::string> dataOf(const std::string& href) {
        const std::size_t comma = href.find(',');
        if (lower(href.substr(0, 5)) != "data:" || comma == std::string::npos) {
            return std::nullopt;
        }
        const std::string head = lower(href.substr(0, comma));
        const bool coded = href.find('%', comma) != std::string::npos;
        std::string body = coded ? percentDecoded(href.substr(comma + 1)) : href.substr(comma + 1);
        if (head.size() < 7 || head.compare(head.size() - 7, 7, ";base64") != 0) {
            return body;
        }
        body.erase(std::remove_if(body.begin(), body.end(), [](unsigned char c) { return std::isspace(c) != 0; }), body.end());
        body.append((4 - body.size() % 4) % 4, '=');
        return decodeBase64(body);
    }

    std::optional<std::string> linkedFile(const std::string& href, const std::string& folder) {
        std::string path = href.substr(0, href.find_first_of("?#"));
        const bool address = lower(path.substr(0, 5)) == "file:";
        if (address) {
            path = path.substr(5);
            if (path.compare(0, 12, "//localhost/") == 0) {
                path = path.substr(11);
            } else if (path.compare(0, 3, "///") == 0) {
                path = path.substr(2);
            }
        }
        path = percentDecoded(path);
        std::replace(path.begin(), path.end(), '\\', '/');
        if (path.size() > 2 && path[0] == '/' && path[2] == ':') {   // "/C:/pictures/a.png"
            path = path.substr(1);
        }
        const std::size_t colon = path.find(':');
        if (path.empty() || path.compare(0, 2, "//") == 0 || (colon != std::string::npos && colon != 1)) {
            return std::nullopt;
        }
        const std::filesystem::path file = std::filesystem::u8path(path);
        if (file.is_absolute()) {
            return file.lexically_normal().u8string();
        }
        return folder.empty() || address ? std::nullopt : std::optional<std::string>((std::filesystem::u8path(folder) / file).lexically_normal().u8string());
    }

    std::string linkTo(const std::string& file, const std::string& folder) {
        const std::filesystem::path path = std::filesystem::u8path(file);
        const std::filesystem::path relative = folder.empty() ? std::filesystem::path() : path.lexically_relative(std::filesystem::u8path(folder));
        if (!relative.empty()) {
            return percentEncoded(relative.generic_u8string());
        }
        const std::string whole = path.generic_u8string();
        if (whole.size() > 1 && whole[1] == ':') {
            return "file:///" + whole.substr(0, 2) + percentEncoded(whole.substr(2));
        }
        return "file://" + percentEncoded(whole);
    }

    bool shownByBrowsers(const std::string& extension) {
        return extension == "png" || extension == "jpg" || extension == "gif" || extension == "webp";
    }

    std::string dataUri(const Picture& picture) {
        if (shownByBrowsers(picture.extension())) {
            return "data:image/" + (picture.extension() == "jpg" ? std::string("jpeg") : picture.extension()) + ";base64," + encodeBase64(picture.bytes());
        }
        const std::string png = encodePng(picture.pixels());
        return png.empty() ? std::string() : "data:image/png;base64," + encodeBase64(png);
    }

}
