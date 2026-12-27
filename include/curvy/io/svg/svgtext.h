#pragma once

// How SVG places the characters of a <text>, turned into the texts curvy has: one style each, lines at an even distance, kerning between
// letters (docs/text-plan.md, TX-16). Numbers are in the file's units.

#include "curvy/document/textlayout.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy::svg {

    // What a run of characters looks like.
    // @reflect ignore=true
    struct TextFormat {
        TextStyle style;          // its align is the text-anchor's, its leading the line-height's
        double raise = 0.0;       // how far its baseline is above the line's
        double wordSpacing = 0.0;
        bool preserve = false;    // white space is kept
    };

    // One character with what its element's x, y, dx and dy lists say for it.
    // @reflect ignore=true
    struct TextCharacter {
        std::string bytes;        // UTF-8
        std::size_t format = 0;   // in the formats given with it
        int path = -1;            // which <textPath> it is in, -1 for none
        std::optional<double> x, y, dx, dy;
    };

    // A text to make. On a path, x is the distance along it from where the path's text starts, y how far below it.
    // @reflect ignore=true
    struct TextBlock {
        std::string text;
        std::size_t format = 0;
        int path = -1;
        double x = 0.0, y = 0.0;   // of the first baseline, at the place the text is aligned about
        double align = 0.0;
        double leading = 1.2;
        double width = 0.0;        // of its last line, kerning included
        KerningOverrides kerning;
    };

    std::vector<TextBlock> textBlocks(const std::vector<TextCharacter>& characters, const std::vector<TextFormat>& formats);

    using Properties = std::map<std::string, std::string>;

    // Sets the properties a "font" shorthand stands for ("italic bold 12px/30px Georgia, serif"); nothing when it names no size and family.
    void expandFont(const std::string& font, Properties& properties);
    // font-size in user units, and font-weight as a number, given their parent's.
    double fontSizeFrom(const std::string& text, double parent);
    double fontWeightFrom(const std::string& text, double parent);
    // A length that may be in em, ex or rem, for a font of this size.
    bool lengthInFont(const std::string& text, double size, double& out, double percentBase = 0.0);
    // What an element's properties say about its characters; font-size and font-weight are numbers already.
    TextFormat formatFrom(const Properties& properties);

    // The family of a font-family list to use: the first one installed; the first one named when none is, so that the text says what it
    // misses; a font for "serif", "sans-serif" and the like when it names nothing else.
    std::string familyFrom(const std::string& list);

    // A list to write for a family: its name, then the generic family that fits it.
    std::string familyList(const std::string& family);

    // ---- Writing ----

    // A text on the page that a <text> can say: its glyphs are the shapes of `geometry` from one on.
    // @reflect ignore=true
    struct LiveText {
        jitnodes::NodeId text = jitnodes::invalidNodeId;   // the Text node, in the network it was looked for in
        std::size_t shapes = 0;
        jitnodes::Matrix2D page;                           // from the Text node's space to the page
    };

    // The text whose Glyphs node is `glyphs`, drawn from `first` in `shapes` on. Nothing when the page shows its glyphs otherwise than the
    // Text node alone and a matrix make them: letters moved, coloured or faded one by one, or only some of them there.
    std::optional<LiveText> liveTextAt(jitnodes::Network& network, jitnodes::NodeId glyphs, const jitnodes::Geometry& geometry,
                                       const std::vector<jitnodes::ShapeRange>& shapes, std::size_t first);

    // The font attributes of a <text> for a Text node, and the CSS for what has no attribute.
    std::string fontAttributes(const jitnodes::Node& text, int decimals, std::string& css);
    // What goes inside it: its lines, or a <textPath> each on a curve, whose path data (in the Text node's space) goes into `curve`, for a
    // path with the id `curveId`.
    std::string textContent(const jitnodes::Network& network, jitnodes::NodeId text, int decimals, const std::string& curveId, std::string& curve);

}
