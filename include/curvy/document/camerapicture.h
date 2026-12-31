#pragma once

#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace curvy {

    // What a camera, or the active artboard, looks like now: drawn by the document's render node (RenderNode::renderCamera, renderAt), sent
    // through its chain of image nodes (imagechain), and kept until something in it changes. What the canvas's Camera view and the Preview
    // panel show.
    // @reflect ignore=true
    class CameraPicture {
    public:
        // The picture in width x height pixels; empty when the document has no render node or it could not draw. Without `effects` it is as the
        // render node draws it, with the camera's haze and the layers' brightness, its highlight boost left out.
        const BLImage& at(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated = 0, bool effects = true,
                          RenderPixels pixels = RenderPixels::Bits8);
        // The active artboard, whole, at `scale` pixels per point, always with the effects.
        const BLImage& page(SketchDocument& document, double scale, RenderPixels pixels = RenderPixels::Bits8);
        // `drawn` (a picture of the camera made elsewhere, with motion blur) in place of what `at` draws, with or without the effects.
        const BLImage& finished(SketchDocument& document, const jitnodes::ImageHandle& drawn, bool effects);
        // True when `at` with the same arguments would give the picture it has.
        bool holds(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated = 0, bool effects = true,
                   RenderPixels pixels = RenderPixels::Bits8) const;

    private:
        struct Key {
            std::shared_ptr<const void> geometry;
            bool ofCamera = true;
            Camera camera;
            int width = 0;
            int height = 0;
            double scale = 0.0;
            std::uint32_t isolated = 0;
            std::uint64_t revision = 0;
            RenderPixels pixels = RenderPixels::Bits8;
            HighlightBoost boost;
            std::vector<std::string> lights;   // their names and labels, which the picture hands to the effects
            bool operator==(const Key& other) const;
        };
        static bool keyOf(SketchDocument& document, const NodeRef& camera, int width, int height, std::uint32_t isolated, bool effects,
                          RenderPixels pixels, Key& key);
        const BLImage& show(SketchDocument& document, const Key& key, bool effects);
        // Makes image_ from drawn_.
        const BLImage& finish(SketchDocument& document, bool effects);

        BLImage image_;
        jitnodes::ImageHandle drawn_;   // before the effects, so a change of an effect draws nothing again
        Key key_;
        std::vector<double> effects_;   // imagechain::stateOf; empty without effects
    };

}
