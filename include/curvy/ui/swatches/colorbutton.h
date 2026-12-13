#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <newui/color.h>
#include <newui/controls.h>

#include <optional>
#include <vector>

namespace curvy {

    // What one circle of the colour button shows: a colour, none (nullopt, drawn crossed out), or, for a selection whose shapes differ, both
    // halves: the first shape's and the first one that differs.
    // @reflect ignore=true
    struct ColorChip {
        std::optional<newui::Color> first;
        bool mixed = false;
        std::optional<newui::Color> second;

        bool operator==(const ColorChip& other) const;
        bool operator!=(const ColorChip& other) const { return !(*this == other); }
    };

    // The chip of one part (fill or stroke) of `shapes` (as SketchDocument::shapesAmong gives them); none when there are no shapes.
    ColorChip colorChipOf(SketchDocument& document, const std::vector<NodeRef>& shapes, SketchDocument::LookKind kind);
    ColorChip colorChipOf(const std::optional<newui::Color>& color);

    // The top bar's colour button (docs/shell-plan.md S3, docs/mockups/shell.html): the fill disc in front, the stroke ring behind it. It
    // shows what its owner gives it; a click is Control::onClick.
    // @reflect ignore=true
    class ColorButton : public newui::Control {
    public:
        ColorButton();

        const ColorChip& fill() const { return fill_; }
        const ColorChip& stroke() const { return stroke_; }
        void setChips(const ColorChip& fill, const ColorChip& stroke);

        void paint(BLContext& ctx) override;

    private:
        ColorChip fill_;
        ColorChip stroke_;
    };

}
