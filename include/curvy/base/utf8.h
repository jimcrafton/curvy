#pragma once

#include <string>

namespace curvy {

    // UTF-8 text (what files and Python use) to the UTF-16 the text controls hold, and back. Invalid input becomes U+FFFD, never an error.
    std::u16string utf8ToUtf16(const std::string& text);
    std::string utf16ToUtf8(const std::u16string& text);
    // A–Z made a–z, every other byte kept, so UTF-8 text stays valid: what a case-ignoring search compares.
    std::string asciiLower(std::string text);

}
