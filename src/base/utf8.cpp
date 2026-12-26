#include "curvy/base/utf8.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace curvy {

    // wchar_t is UTF-16 on Windows, so the casts only change the type.
    static_assert(sizeof(wchar_t) == sizeof(char16_t));

    std::u16string utf8ToUtf16(const std::string& text) {
        if (text.empty()) {
            return {};
        }
        const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::u16string utf16(static_cast<std::size_t>(length), u'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), reinterpret_cast<wchar_t*>(utf16.data()), length);
        return utf16;
    }

    std::string utf16ToUtf8(const std::u16string& text) {
        if (text.empty()) {
            return {};
        }
        const wchar_t* wide = reinterpret_cast<const wchar_t*>(text.data());
        const int length = WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(static_cast<std::size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(text.size()), utf8.data(), length, nullptr, nullptr);
        return utf8;
    }

    std::string asciiLower(std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') {
                c = char(c - 'A' + 'a');
            }
        }
        return text;
    }

}
