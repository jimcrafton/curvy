#pragma once

#include "curvy/ui/canvas/dimensionoverlay.h"
#include "curvy/ui/tools/tool.h"

#include <string>

namespace curvy {

    // Shows and edits the selection's measurements (DimensionOverlay): a click on a shape selects it (Shift or Ctrl adds), a click on empty
    // canvas clears the selection, a drag on a size label scrubs it and a double-click on one types a value. Esc ends a scrub, then clears the
    // selection. With points selected in Direct Select it measures those; a click on a shape or Esc leaves the points first. Only this tool shows them; a tool that makes shapes shows its own while drawing (Settings::showDimensions).
    // @reflect ignore=true
    class DimensionTool : public Tool {
    public:
        explicit DimensionTool(ToolContext context) : context_(std::move(context)), dimensions_(context_) {}

        std::string id() const override { return "dimension"; }
        std::string title() const override { return "Dimension"; }

        void cancel() override;
        bool busy() const override { return dimensions_.scrubbing() || dimensions_.editing(); }
        bool inputDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;

        DimensionOverlay& dimensions() { return dimensions_; }

    private:
        ToolContext context_;
        // Mutable because painting measures the selection, which is what the labels show.
        mutable DimensionOverlay dimensions_;
    };

}
