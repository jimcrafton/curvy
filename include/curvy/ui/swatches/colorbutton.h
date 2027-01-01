#pragma once

#include "curvy/document/gradient.h"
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
        Gradient::Stops stops;         // when the part is a gradient: painted from left to right in place of `first` and `second`
        Gradient::Stops secondStops;

        bool operator==(const ColorChip& other) const;
        bool operator!=(const ColorChip& other) const { return !(*this == other); }
    };

    // The chip of one part (fill or stroke) of `shapes` (as SketchDocument::shapesAmong gives them); none when there are no shapes.
    ColorChip colorChipOf(SketchDocument& document, const std::vector<NodeRef>& shapes, SketchDocument::LookKind kind);
    ColorChip colorChipOf(const std::optional<newui::Color>& color);

    // Paint a chip centred on (cx, cy): the fill as a disc of radius 9, the stroke as a ring of radius 8 and width 4. None is drawn in the text
    // colour crossed out in red, a mixed chip as its two halves. What ColorButton and the colour card's tabs show.
    void paintFillChip(BLContext& ctx, double cx, double cy, const ColorChip& chip);
    void paintStrokeChip(BLContext& ctx, double cx, double cy, const ColorChip& chip);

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

    // A Fill or Stroke tab of the colour card (docs/mockups/fillStrokeCard.html): a toggle ToolbarButton (the lit tab has its checked frame)
    // that paints its part's chip in place of text.
    // @reflect ignore=true
    class ColorChipTab : public newui::ToolbarButton {
    public:
        enum class Part { Fill, Stroke };

        explicit ColorChipTab(Part part);

        Part part() const { return part_; }
        const ColorChip& chip() const { return chip_; }
        void setChip(const ColorChip& chip);

        void paint(BLContext& ctx) override;

    private:
        Part part_;
        ColorChip chip_;
    };

}
