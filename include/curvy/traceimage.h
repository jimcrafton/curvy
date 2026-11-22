#pragma once

#include <blend2d/blend2d.h>

#include <memory>
#include <string>

namespace curvy {

    // A reference picture on the trace layer, linked by file path (the pixels are never saved in the document). The box is in document points,
    // top left and size, and keeps the picture's proportions unless a script sets it otherwise. The decoded pixels are shared by copies of the
    // value and are not part of equality, so a missing file (no pixels) still saves, compares and moves like any other image.
    // @reflect ignore=true
    struct TraceImage {
        static constexpr double kDefaultOpacity = 0.5;
        static constexpr double kMinSize = 1.0;

        enum class Corner { TopLeft, TopRight, BottomRight, BottomLeft };

        std::string path;
        double x = 0.0;
        double y = 0.0;
        double width = 0.0;
        double height = 0.0;
        double opacity = kDefaultOpacity;
        bool visible = true;
        std::shared_ptr<const BLImage> pixels;
        int pixelWidth = 0;
        int pixelHeight = 0;

        // Reads the file with the codecs of Blend2D (PNG, JPEG, BMP, QOI ...). The box is the picture's pixel size at (0, 0), one pixel to a
        // point. False, with `error` said, when the file is not an image this program can read.
        static bool load(const std::string& path, TraceImage& out, std::string* error = nullptr);
        // Reads the pixels of `path` again into this value (the box stays); false when the file is still unreadable.
        bool reload();

        bool loaded() const { return pixels != nullptr; }
        // True when every number is finite, the box has a size and the opacity is 0..1.
        bool valid() const;
        BLBox bounds() const;
        bool contains(const BLPoint& point) const;
        BLPoint corner(Corner which) const;

        TraceImage translated(double dx, double dy) const;
        // The same picture with this width and height and the same top left corner (at least kMinSize each); the same value when either is not
        // a positive finite number.
        TraceImage withSize(double newWidth, double newHeight) const;
        // The box dragged out from a corner: the opposite corner stays, the picture keeps its proportions and follows the pointer on the axis
        // that moved further (in proportion), and never gets smaller than kMinSize.
        TraceImage withCornerAt(Corner which, const BLPoint& to) const;

        // Draws the picture (or, for a missing file, a crossed placeholder box in the trace colour) with the page's top left at `origin` in the
        // context's pixels. Nothing when it is hidden.
        void paint(BLContext& ctx, const BLPoint& origin, double zoom) const;

        bool operator==(const TraceImage& other) const;
        bool operator!=(const TraceImage& other) const { return !(*this == other); }
    };

}
