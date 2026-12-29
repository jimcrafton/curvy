#pragma once

// Images as readers make them (docs/images-symbols-undo-plan.md, DG-54).

#include "curvy/document/picture.h"

#include <jitnodes/graph/network.h>

#include <blend2d/blend2d.h>

#include <string>

namespace curvy {

    // A picture and the box it fills, in points.
    // @reflect ignore=true
    struct NewImage {
        PictureHandle picture;
        std::string file;                  // of a linked picture that is missing: the image then shows as a crossed box
        BLRect box{0.0, 0.0, 0.0, 0.0};    // of the whole picture, cropped or not
        BLBox part{0.0, 0.0, 1.0, 1.0};    // what the crop leaves of it, as shares of its width and height
        double opacity = 1.0;
        bool smooth = true;
    };

    // Puts an Image node called `name` into the network of a shape object and shows it.
    jitnodes::NodeId addImageNode(jitnodes::Network& chain, const std::string& name, const NewImage& image);

}
