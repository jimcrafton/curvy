#include "curvy/base/utf8.h"

#include <newui/utils.h>

namespace curvy {

    std::u16string utf8ToUtf16(const std::string& text) { return newui::utf8ToUtf16(text); }

    std::string utf16ToUtf8(const std::u16string& text) { return newui::utf16ToUtf8(text); }

    std::string asciiLower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') {
                c = char(c - 'A' + 'a');
            }
        }
        return text;
    }

}
