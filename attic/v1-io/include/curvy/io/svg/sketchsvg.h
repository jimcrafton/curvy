#pragma once

#include "curvy/document/sketchdocument.h"

#include <string>

namespace curvy {

    // SVG as sketch's file format.
    //
    // The writer emits one <path> per object, in back-to-front order, with the outline baked (a rotated
    // rectangle is just a path), plus data-* attributes that carry what plain SVG cannot: the object's type
    // and name, its frame angle, the original color space (a CMYK swatch is written as its RGB display color
    // and also as data-fill-color="cmyk c m y k", so it comes back as CMYK), and the page ppi. Gradients are
    // written as <linearGradient>/<radialGradient> in userSpaceOnUse units, so any SVG viewer shows what sketch
    // shows. Locked and hidden objects are kept (data-locked, display="none").
    //
    // The reader moved to src/io/svg (IO-4a, docs/io-plan.md); the writer waits for IO-4b.
    //
    // `progress`, when given, receives how far along the work is and is checked for a cancel (the call then returns an empty string).
    std::string svgFromDocument(const SketchDocument& document, TaskProgress* progress = nullptr);

}
