#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>

namespace curvy {

    // The color models a document and its colors can be in.
    enum class ColorSpace { RGB, CMYK, Gray, HSB };

    // "#rrggbb" (either case) as 0xRRGGBB; false, leaving `rgb` alone, for anything else.
    inline bool parseHexRgb(const std::string& text, std::uint32_t& rgb) {
        if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) {
            return false;
        }
        rgb = std::uint32_t(std::strtoul(text.c_str() + 1, nullptr, 16));
        return true;
    }

}
