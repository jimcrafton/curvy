#pragma once

#include <blend2d/blend2d.h>

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // A colour of a gradient at an offset (0..1) along it: red, green, blue and alpha in 0..1, sRGB, not premultiplied.
    // @reflect ignore=true
    struct GradientStop {
        double offset = 0.0;
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        std::uint32_t link = 0;   // the linked swatch it follows (Swatch::link), 0 for none
        // In a point gradient: its place as fractions of the box, and its reach in parts of the box's longer side. 0: none of its own
        // (Gradient::pointOf).
        double x = 0.0, y = 0.0, radius = 0.0;

        bool operator==(const GradientStop& o) const {
            return offset == o.offset && r == o.r && g == o.g && b == o.b && a == o.a && link == o.link && x == o.x && y == o.y && radius == o.radius;
        }
    };

    // The paint of a fill or a stroke that is not one colour (docs/gradients-plan.md). The numbers of the enums are the parameters' values.
    // @reflect ignore=true
    struct Gradient {
        // Points: each stop is a colour at a place in the box, and every other place has the mean of them, those near it in parts of their reach
        // counting most.
        // Conic: once round its start, clockwise from the direction of its end.
        // Function: the colour at each place is what a program makes of it (FunctionPaint).
        enum class Kind { Solid, Linear, Radial, Points, Conic, Function };
        enum class Spread { Pad, Repeat, Reflect };
        // Where the axis is: by the angle across the shape's box; its start and end as fractions of the box; or in the object's own space.
        enum class Axis { Angle, Box, User };
        enum class Blend { Srgb, Linear };
        using Stops = std::vector<GradientStop>;

        bool operator==(const Gradient& o) const { return text() == o.text(); }

        Kind kind = Kind::Linear;
        Stops stops;   // by offset
        Spread spread = Spread::Pad;
        Axis axis = Axis::Angle;
        double startX = 0.0, startY = 0.5, endX = 1.0, endY = 0.5;
        double angle = 0.0;    // degrees
        double aspect = 1.0;   // a radial one's size across its axis, in parts of that along it
        double skew = 0.0;     // how far it leans along its axis for a step across it
        // Where a radial one's colours start, from its centre along and across its axis in parts of the radius; less than 1 away from it.
        double focusX = 0.0, focusY = 0.0;
        bool alongStroke = false;
        bool perLetter = false;   // on a text: over each letter's box, not the whole text's
        Blend blend = Blend::Srgb;

        // Of a function paint: its wrangle code, whose x and y go from 0 to 1 over the box, or are those of the object's space with the axis
        // `User`; its a, b, c and d; the time in seconds; and the values of what else it reads, by name.
        std::string function;
        std::array<double, 4> numbers{};
        double time = 0.0;
        std::vector<std::pair<std::string, float>> inputs;

        // "offset r g b a[ x y radius][ @link]; ...": what the parameter holds. A text that is not stops gives none, and the reason.
        static std::string textOf(const Stops& stops);
        static Stops stopsFrom(const std::string& text, std::string* problem = nullptr);
        // All of it as one text, which the geometry carries to what draws it (PaintColumns).
        std::string text() const;
        static Gradient fromText(const std::string& text);

        static void sort(Stops& stops);
        // What a solid colour starts as: the colour fading to white.
        static Stops startingStops(float r, float g, float b, float a);
        // `t` of the way (not clamped to 0..1) from one list to another with as many stops, the colours by `blend`; the first when they have not.
        static Stops between(const Stops& from, const Stops& to, double t, Blend blend);
        // The colour at an offset, by `blend`.
        static GradientStop colorAt(const Stops& stops, double offset, Blend blend);
        GradientStop colorAt(double offset) const { return colorAt(stops, offset, blend); }

        static constexpr double kStartRadius = 0.45, kLeastRadius = 0.02, kMostRadius = 2.0;
        // The stop with a place: its own, or by its offset on the way from a quarter into the box to three quarters.
        static GradientStop pointOf(GradientStop stop);
        // A stop at a place of a point gradient over `box`, in the colour it has there and with the mean of the others' reach.
        GradientStop pointAt(double x, double y, const BLBox& box) const;
        // A point gradient's place in the units of `box`, and the reach.
        static BLPoint placeIn(const BLBox& box, const GradientStop& stop);
        static double reachIn(const BLBox& box, const GradientStop& stop);

        // A point or conic gradient, or a function paint, drawn over `area`.
        // @reflect ignore=true
        struct DrawnPicture {
            BLImage image;
            BLBox area{0.0, 0.0, 0.0, 0.0};
            // From the image's pixels to the box's units.
            BLMatrix2D place() const;
            // The mean of its colours.
            GradientStop mean() const;
        };
        // Over `box` and `margin` around it, at most `density` pixels to the unit: fewer where stretching them smoothly shows the same colours,
        // unless `exact`. A conic one and a function are always exact; of a function only what is in `only` can be drawn. The last ones drawn are kept.
        DrawnPicture drawnPicture(const BLBox& box, double margin, double density, bool exact, float intensity, BLFormat format, const BLBox* only = nullptr) const;

        // The ends of the axis over `box`; a radial one's start is its centre and its length the radius.
        std::pair<BLPoint, BLPoint> axisOver(const BLBox& box) const;
        // The ellipse and the lean: what the gradient between these ends goes through.
        BLMatrix2D leanOf(const BLPoint& start, const BLPoint& end) const;
        // The place of the focus between these ends, before the lean.
        BLPoint focusOver(const BLPoint& start, const BLPoint& end) const;
        // How far along the gradient between these ends (0 to 1, and past them) the colour at `p` is, a place before the lean.
        double offsetAt(const BLPoint& start, const BLPoint& end, const BLPoint& p) const;

        // One in user space as it is when what it paints goes through `m`. A linear one comes out without skew.
        Gradient through(const BLMatrix2D& m) const;
        // One in user space with its ends as fractions of `box`; as it is when the box has no width or height.
        Gradient inBox(const BLBox& box) const;
        // Makes it radial in user space, its first colour on one circle and its last on the other (SVG's focal circle, PDF's two). False when
        // neither circle holds the other, which comes out only nearly the same.
        bool setCircles(BLPoint from, double fromRadius, BLPoint to, double toRadius);

        // The stops to draw with when stops are blended in sRGB, `intensity` stops brighter (ArtworkPainter::brightened): more of them where
        // linear light or the brightness bends the colours between. Never empty.
        Stops drawnStops(float intensity = 0.0f) const;

        // One short piece of a stroke coloured along its length, or the disc that fills the outside of a corner.
        // @reflect ignore=true
        struct Piece {
            BLPoint from{0.0, 0.0}, to{0.0, 0.0};
            bool disc = false;
            GradientStop color;
        };
        // The pieces of a path's stroke, coloured by length over the whole path; each reaches `overlap` into the next. `step` is the shortest.
        std::vector<Piece> piecesAlong(const BLPath& path, double step, double overlap, float intensity = 0.0f) const;
    };

}
