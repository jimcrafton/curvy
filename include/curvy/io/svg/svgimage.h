#pragma once

// The href of an SVG <image> (docs/images-symbols-undo-plan.md, DG-54).

#include "curvy/document/picture.h"

#include <optional>
#include <string>

namespace curvy::svg {

    // The bytes of a "data:" URI; nothing when it is not one, or its base64 is broken.
    std::optional<std::string> dataOf(const std::string& href);

    // The file a link names, a relative one from `folder`. Nothing for what is not on this computer (a web address, another computer's
    // share: opening a drawing asks nobody else for anything), nor for a relative link without a folder.
    std::optional<std::string> linkedFile(const std::string& href, const std::string& folder);

    // The link to `file` from an SVG in `folder`: relative, or a file: address when they are on different drives or there is no folder.
    std::string linkTo(const std::string& file, const std::string& folder);

    // The picture as a data URI, a PNG of it when its own kind of file is one browsers do not show. Empty when it cannot be read.
    std::string dataUri(const Picture& picture);

    // Whether browsers show this kind of file ("png", "jpg" ...).
    bool shownByBrowsers(const std::string& extension);

}
