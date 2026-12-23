#pragma once

#include "curvy/ui/tools/artboarddrag.h"
#include "curvy/ui/tools/boxdragtool.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // EX-22, the Artboard tool: a drag on the pasteboard makes an artboard (a BoxDragTool box: Shift square, Alt from its centre), a drag of
    // an artboard or its name moves it, and the handles of the active one resize it (ArtboardDrag). A press on an artboard selects it and
    // makes it active; Delete removes the active one.
    // @reflect ignore=true
    class ArtboardTool : public BoxDragTool {
    public:
        explicit ArtboardTool(ToolContext context) : BoxDragTool(std::move(context)), drag_(context_) {}

        std::string id() const override { return "artboard"; }
        std::string title() const override { return "Artboard"; }
        void cancel() override;
        bool busy() const override { return drag_.pressed() || BoxDragTool::busy(); }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to moving and duplicating artboards"; }

        // The box the handles are on: the active artboard's; none while a drag goes on or the canvas does not show a document.
        std::optional<BLBox> handleBox() const;
        const ArtboardDrag& drag() const { return drag_; }

    protected:
        void finishBox(const BLBox& box) override;
        void paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const override;

    private:
        bool canvasShown() const { return context_.documentOpen() && !context_.graphShown() && !context_.menuOpen(); }
        BoxHandle handleAt(const BLPoint& document) const;
        std::optional<NodeRef> artboardAt(const ToolEvent& event) const;

        ArtboardDrag drag_;
    };

}
