#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/textcaret.h"
#include "curvy/ui/tools/tool.h"

#include <blend2d/blend2d.h>
#include <jitnodes/core/matrix2d.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    // What is drawn over a text on the canvas (docs/text-plan.md, TX-13), in canvas pixels. A text that is gone draws nothing.

    // The amber line in a gap; with `labelled`, a label with the pair and its kerning above it.
    void paintGap(BLContext& ctx, const ToolContext& context, const NodeRef& text, std::size_t character, bool labelled);
    // The dashed outline of the letter that starts at `character` as the font draws it; a letter that draws nothing gets its box.
    void paintLetter(BLContext& ctx, const ToolContext& context, const NodeRef& text, std::size_t character);
    // Baseline, x-height and cap height of every line shown.
    void paintTypeGuides(BLContext& ctx, const ToolContext& context, const NodeRef& text);
    // From the document to the canvas's pixels.
    jitnodes::Matrix2D viewMatrix(const CanvasView& canvas);
    // The texts the selected items are or are in.
    std::vector<NodeRef> selectedTexts(const ToolContext& context);

    // The labelled line of a gap whose kerning was changed, for a moment after.
    // @reflect ignore=true
    // @ui role=tool: draws the line and label of the gap last kerned over the canvas
    class GapFlash {
    public:
        static constexpr int showMs = 1600;

        explicit GapFlash(const ToolContext& context) : context_(context) {}
        ~GapFlash() { stop(); }
        GapFlash(const GapFlash&) = delete;
        GapFlash& operator=(const GapFlash&) = delete;

        void show(const NodeRef& text, std::size_t character);
        void hide();
        bool shown() const { return shown_; }
        std::size_t character() const { return character_; }
        void paint(BLContext& ctx) const;

    private:
        void stop();

        ToolContext context_;
        NodeRef text_;
        std::size_t character_ = 0;
        bool shown_ = false;
        std::uintptr_t timer_ = 0;
    };

}
