#pragma once

#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>

#include <cstdint>
#include <memory>

namespace curvy {

    // The picture a camera sees now, drawn by the document's render node (RenderNode::renderCamera) and kept until something in it changes:
    // what the canvas's Camera view and the Preview panel show.
    // @reflect ignore=true
    class CameraPicture {
    public:
        // The picture in width x height pixels; empty when the document has no render node or it could not draw.
        const BLImage& at(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated = 0);

    private:
        BLImage image_;
        std::shared_ptr<const void> geometry_;
        Camera camera_;
        int width_ = 0;
        int height_ = 0;
        std::uint32_t isolated_ = 0;
        std::uint64_t revision_ = 0;
    };

}
