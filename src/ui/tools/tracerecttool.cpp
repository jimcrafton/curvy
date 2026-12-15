#include "curvy/ui/tools/tracerecttool.h"

#include "curvy/document/sketchdocument.h"

#include <stdexcept>

namespace curvy {

    TraceItem TraceRectTool::itemOf(const BLBox& box) const {
        TraceItem item = TraceItem::rect(box.x0, box.y0, box.x1, box.y1);
        item.kind = kind_;
        return item;
    }

    void TraceRectTool::finishBox(const BLBox& box) {
        try {
            context_.document.addTraceItem(itemOf(box));
            context_.say(kind_ == TraceItem::Kind::Ellipse ? "Trace ellipse added" : "Trace rectangle added");
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void TraceRectTool::paintBox(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom) const {
        TraceLayer::paintItem(ctx, itemOf(box), origin, zoom);
    }

}
