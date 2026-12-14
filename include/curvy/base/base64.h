#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace curvy {

    // Standard base64 (RFC 4648, with = padding), as the .curvy file keeps binary data such as the page snapshot in its json5 text.
    std::string encodeBase64(std::string_view bytes);
    // Nothing for text that is not base64 (a wrong length, a character outside the alphabet, padding in the middle).
    std::optional<std::string> decodeBase64(std::string_view text);

}
