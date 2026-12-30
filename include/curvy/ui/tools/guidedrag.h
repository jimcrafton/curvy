#pragma once

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/snapper.h"

#include <functional>
#include <optional>

namespace curvy {

    // The drag gesture of the guides, above every tool: a press in a ruler pulls a new guide out of it, a press on an unlocked guide picks it up, and a press
    // in the corner where the rulers meet drags the ruler origin out (crosshair preview, set on release; a corner press that hardly moves is a click and
    // calls onCornerClick instead, which the owner uses for the unit menu). While
    // the pointer moves only the canvas's preview changes; the document gets one edit (and so one undo step) when the button is released:
    // add or move the guide, or delete a picked-up one that was dropped back on a ruler. Each call is given the canvas the drag runs on (its
    // rulers, guides and preview); the drag keeps no view.
    // @reflect ignore=true
    class GuideDrag {
    public:
        explicit GuideDrag(SketchDocument& document, const SnapOptions* snaps = nullptr, ArtworkSnaps* artwork = nullptr);

        // True when this press starts a drag (the caller then does not give it to the tool). `snaps`, here and below: the guide goes onto the
        // artwork, the artboards and the trace shapes near the pointer (never onto another guide).
        bool begin(CanvasView& canvas, const newui::Point& viewPoint, bool grabExisting = true, bool snaps = true);
        // Follows the pointer; false when no drag is running.
        bool move(CanvasView& canvas, const newui::Point& viewPoint, bool snaps = true);
        // Ends the drag and makes the edit; false when no drag was running.
        bool end(CanvasView& canvas, const newui::Point& viewPoint, bool snaps = true);
        // Drops the drag without an edit.
        void cancel(CanvasView& canvas);

        bool active() const { return active_; }
        // Called when a press in the rulers' corner was released without a drag (a click).
        newui::Delegate<GuideDrag> onCornerClick;
        // The guide as it would be dropped now (only while active).
        const Guide& guide() const { return guide_; }
        const SnapResult& snapped() const { return snap_; }

    private:
        bool overOwnRuler(const CanvasView& canvas, const newui::Point& viewPoint) const;
        void follow(CanvasView& canvas, const newui::Point& viewPoint, bool snaps);

        SketchDocument& document_;
        Snapper snapper_;
        SnapResult snap_;
        bool active_ = false;
        bool origin_ = false;                 // dragging the ruler origin out of the corner
        newui::Point pressedAt_;
        std::optional<std::size_t> index_;   // the guide being moved; empty for one pulled out of a ruler
        Guide guide_;
    };

}
