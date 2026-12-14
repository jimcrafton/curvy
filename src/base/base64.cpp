#include "curvy/base/base64.h"

#include <cstdint>

namespace curvy {

    namespace {

        constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

        int valueOf(char c) {
            if (c >= 'A' && c <= 'Z') {
                return c - 'A';
            }
            if (c >= 'a' && c <= 'z') {
                return c - 'a' + 26;
            }
            if (c >= '0' && c <= '9') {
                return c - '0' + 52;
            }
            if (c == '+') {
                return 62;
            }
            if (c == '/') {
                return 63;
            }
            return -1;
        }

    }

    std::string encodeBase64(std::string_view bytes) {
        std::string out;
        out.reserve((bytes.size() + 2) / 3 * 4);
        std::size_t i = 0;
        for (; i + 3 <= bytes.size(); i += 3) {
            const std::uint32_t n = (std::uint32_t(std::uint8_t(bytes[i])) << 16) | (std::uint32_t(std::uint8_t(bytes[i + 1])) << 8) |
                                    std::uint32_t(std::uint8_t(bytes[i + 2]));
            out += kAlphabet[(n >> 18) & 63];
            out += kAlphabet[(n >> 12) & 63];
            out += kAlphabet[(n >> 6) & 63];
            out += kAlphabet[n & 63];
        }
        const std::size_t left = bytes.size() - i;
        if (left > 0) {
            std::uint32_t n = std::uint32_t(std::uint8_t(bytes[i])) << 16;
            if (left == 2) {
                n |= std::uint32_t(std::uint8_t(bytes[i + 1])) << 8;
            }
            out += kAlphabet[(n >> 18) & 63];
            out += kAlphabet[(n >> 12) & 63];
            out += left == 2 ? kAlphabet[(n >> 6) & 63] : '=';
            out += '=';
        }
        return out;
    }

    std::optional<std::string> decodeBase64(std::string_view text) {
        if (text.size() % 4 != 0) {
            return std::nullopt;
        }
        std::string out;
        out.reserve(text.size() / 4 * 3);
        for (std::size_t i = 0; i < text.size(); i += 4) {
            const bool last = i + 4 == text.size();
            const std::size_t padding = last ? (text[i + 3] == '=' ? (text[i + 2] == '=' ? 2 : 1) : 0) : 0;
            std::uint32_t n = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                if (k >= 4 - padding) {
                    n <<= 6;
                    continue;
                }
                const int v = valueOf(text[i + k]);
                if (v < 0) {
                    return std::nullopt;
                }
                n = (n << 6) | std::uint32_t(v);
            }
            out += char((n >> 16) & 0xFF);
            if (padding < 2) {
                out += char((n >> 8) & 0xFF);
            }
            if (padding < 1) {
                out += char(n & 0xFF);
            }
        }
        return out;
    }

}
