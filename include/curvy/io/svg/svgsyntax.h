#pragma once

// SVG's value syntax (ported from v1's sketchsvg.cpp, docs/io-plan.md IO-4a): numbers and lengths, colours, transform lists and path data.

#include <jitnodes/core/matrix2d.h>

#include <blend2d/blend2d.h>
#include <newui/color.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy::svg {

    // A CSS pixel (SVG's user unit) in points: 96 pixels to the inch, 72 points.
    inline constexpr double kPointsPerPixel = 0.75;

    std::string trim(const std::string& text);
    // The numbers in a list separated by spaces and/or commas, up to the first thing that is not a number.
    std::vector<double> numberList(const std::string& text);
    // A length in user units (pixels): a number with an optional unit (px, pt, pc, mm, cm, in; em and ex as 16 and 8 pixels), or a
    // percentage of `percentBase`. False when it does not start with a number or the unit is unknown.
    bool parseLength(const std::string& text, double& out, double percentBase = 0.0);

    // "#rgb", "#rgba", "#rrggbb", "#rrggbbaa", rgb() / rgba() (numbers or percentages), hsl() / hsla(), "transparent" or a CSS colour
    // name, case ignored. Nothing for anything else ("none", "currentColor", "url(...)" are the caller's).
    std::optional<newui::Color> parseColor(const std::string& text);

    // A transform list ("translate(10 20) rotate(45 5 5) ..."), the first one outermost as SVG nests them. A function that cannot be read
    // ends the list: what was read before it is kept, and `complete` (when given) becomes false.
    jitnodes::Matrix2D parseTransform(const std::string& text, bool* complete = nullptr);

    // Path data, every command, arcs as cubic curves. A command that cannot be read ends the path: what was read before it is kept (as
    // SVG renderers do) and the result is false.
    bool parsePathData(const std::string& data, BLPath& path);

    // A subpath as curvy stores it: a polyline's points, or with `cubic` Bezier points in the order anchor, out handle, in handle, anchor
    // ... (3n+1 points open, 3n closed: the last segment ends at the first anchor).
    // @reflect ignore=true
    struct Subpath {
        std::vector<BLPoint> points;
        bool closed = false;
        bool cubic = false;
    };
    // The subpaths of `path`: a subpath of straight lines only stays a polyline, any curve makes it cubic (lines become straight cubic
    // segments, quadratic curves are raised to cubics). A closed subpath that comes back to its start drops the repeated point; a subpath
    // of a single point is left out.
    std::vector<Subpath> subpathsOf(const BLPath& path);

    // Writing. A number with at most `decimals` decimals, trailing zeros dropped, "0" for anything that rounds to zero ("-0" never).
    std::string formatNumber(double value, int decimals);
    // Text for an attribute value or element content: & < > " and line breaks escaped.
    std::string escapeXml(const std::string& text);
    // "#rrggbb" of a colour's red, green and blue (0..1 each).
    std::string hexColor(float r, float g, float b);
    // Path data for `path`: M, L, Q, C and Z, absolute, numbers as formatNumber writes them.
    std::string pathText(const BLPath& path, int decimals);
    // The CSS mix-blend-mode names, in the order of curvy's blend modes (blendmodes::names()).
    const std::vector<std::string>& cssBlendModes();
    // A transform attribute's value for `m` ("translate(10 20)" when it only moves, else "matrix(a b c d e f)"); empty for the identity.
    std::string transformText(const jitnodes::Matrix2D& m, int decimals);

}
