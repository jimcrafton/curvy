#pragma once

#include <string>
#include <string_view>

namespace curvy {

    // SHA-256 of the bytes as 64 lower-case hexadecimal digits: the same bytes always have the same name.
    std::string contentHash(std::string_view bytes);

}
