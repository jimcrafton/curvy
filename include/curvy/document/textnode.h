#pragma once

#include "curvy/document/textlayout.h"

#include <jitnodes/graph/node.h>

#include <string>
#include <vector>

namespace curvy {

    inline const char* const textNodeType = "curvyText";
    inline const char* const glyphsNodeType = "curvyGlyphs";

    // What a Text node puts on its points, one per glyph; nodes between it and the Glyphs node may change them.
    namespace textattribs {
        inline const char* const glyph = "glyph";           // the glyph's id in its face
        inline const char* const font = "font";             // string: the face's name
        inline const char* const size = "size";             // points
        inline const char* const advance = "advance";       // points
        inline const char* const character = "character";
        inline const char* const word = "word";
        inline const char* const line = "line";
        inline const char* const kern = "kern";             // more space before the glyph, 1/1000 of the size; moves what follows in the line
        inline const char* const shift = "shift";           // points above the baseline
        inline const char* const rotate = "rotate";         // degrees clockwise, about the middle of its advance on the baseline
        inline const char* const scale = "scale";           // about the same point
        inline const char* const opacity = "opacity";
        // On a curve: the way the baseline runs at the glyph, degrees clockwise, and the kern its place already has.
        inline const char* const turn = "turn";
        inline const char* const kernPlaced = "kern.placed";
        inline const char* const curveAt = "curve.at";      // how far along the curve the middle of its advance is
        // A colour of its own instead of the fill's, and how much of it (0 to 1).
        inline const char* const tintR = "tint.r";
        inline const char* const tintG = "tint.g";
        inline const char* const tintB = "tint.b";
        inline const char* const tint = "tint";
        inline const char* const align = "text.align";      // detail: TextStyle::align
        // Details of the cursor, there while it shows: the point it stands at, on which side of it (0 left, 1 right), and its width, top and
        // bottom in points from the baseline.
        inline const char* const cursorPoint = "cursor.point";
        inline const char* const cursorSide = "cursor.side";
        inline const char* const cursorWidth = "cursor.width";
        inline const char* const cursorTop = "cursor.top";
        inline const char* const cursorBottom = "cursor.bottom";
        // On the primitives a Glyphs node makes: the glyph's opacity, which a fill or stroke after it multiplies its own by, and its tint, which
        // a fill after it takes.
        inline const char* const glyphOpacity = "glyph.opacity";
        inline const char* const glyphTintR = "glyph.tint.r";
        inline const char* const glyphTintG = "glyph.tint.g";
        inline const char* const glyphTintB = "glyph.tint.b";
        inline const char* const glyphTint = "glyph.tint";
    }

    // The Text node's `revealBy`: everything shows, or as many characters, words or lines as `reveal` says.
    inline constexpr float kRevealAll = 0.0f, kRevealCharacters = 1.0f, kRevealWords = 2.0f, kRevealLines = 3.0f;

    // What a Text node's parameters say now, and the text laid out so. Its x and y are where the layout's (0, 0) goes: the first baseline's
    // start, or the box's top left corner.
    TextStyle textStyleOf(const jitnodes::Node& node);
    // Whether it runs along a curve (kind Path). While there is no curve to follow it is laid out as point text.
    bool isPathKind(const jitnodes::Node& node);
    inline constexpr float kPointKind = 0.0f, kAreaKind = 1.0f, kPathKind = 2.0f;
    TextLayout textLayoutOf(const jitnodes::Node& node);
    // How many characters (those drawn as one count once, line breaks not), words or lines a Text node can reveal.
    std::size_t revealCount(const jitnodes::Node& node, float revealBy);

    // Lays out a string: one point per glyph (docs/text-plan.md), but for the lines that do not fit an area text's box. It makes no primitives,
    // so nothing is drawn without a Glyphs node after it. Glyphs that are not revealed yet keep their places, with an opacity of 0.
    // @reflect ignore=true
    class TextNode : public jitnodes::Node {
    public:
        TextNode();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
        // A cursor that blinks changes by itself.
        bool dependsOnPlayhead() const override;

    private:
        void reveal(jitnodes::Geometry& geometry, const TextLayout& layout, const jitnodes::CookContext& context) const;
    };

    // Each glyph's outline at its point, a shape of its own.
    // @reflect ignore=true
    class GlyphsNode : public jitnodes::Node {
    public:
        GlyphsNode();

        // A box around the letters of each line instead of their outlines, with the first one's shape key: what a text nobody has seen yet is
        // cooked to. Not saved, and a copy of the node makes outlines. Whoever changes it marks the node dirty.
        void setBoxes(bool boxes) { boxes_ = boxes; }
        bool boxes() const { return boxes_; }

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;

    private:
        bool boxes_ = false;
    };

    void registerTextNodes();

}
