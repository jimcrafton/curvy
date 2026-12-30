#include "curvy/ui/tools/dimensiontool.h"

#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/selecttool.h"

#include <newui/keyboard_constants.h>

namespace curvy {

    using namespace newui;

    void DimensionTool::cancel() {
        dimensions_.cancel();
        context_.canvas.style().markDirty();
    }

    bool DimensionTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        if (dimensions_.press(event.view)) {
            return true;
        }
        context_.selection.clearPoints();
        return selectShapeAt(context_, event.view, (event.keys & kmShift) != 0, (event.keys & kmCtrl) != 0);
    }

    bool DimensionTool::inputDoubleClick(const ToolEvent& event) {
        if (context_.menuOpen() || (event.keys & (kmShift | kmCtrl | kmAlt)) != 0) {
            return false;
        }
        return dimensions_.beginEdit(event.view);
    }

    void DimensionTool::inputMove(const ToolEvent& event) {
        if (dimensions_.scrubbing()) {
            dimensions_.move(event.view, event.keys);
        }
    }

    void DimensionTool::inputUp(const ToolEvent&) {
        if (dimensions_.scrubbing()) {
            dimensions_.release();
        }
    }

    bool DimensionTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk != vkEscape || (event.mask & kmShift) != 0) {
            return false;
        }
        if (dimensions_.scrubbing()) {
            dimensions_.cancel();
            context_.say("Resize cancelled");
            return true;
        }
        if (!context_.graphShown() && context_.selection.clearPoints()) {
            context_.say("Points cleared");
            return true;
        }
        if (!context_.graphShown() && !context_.selection.empty()) {
            context_.selection.clear();
            context_.say("Selection cleared");
            return true;
        }
        return false;
    }

    void DimensionTool::paintOverlay(BLContext& ctx) const {
        dimensions_.paint(ctx);
    }

}
