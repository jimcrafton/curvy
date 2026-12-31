#pragma once

#include "curvy/document/pathediting.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // The Pen (docs/pen-plan.md, PI-25). A click places a corner, a drag a smooth anchor: Shift keeps 45 degrees, Alt breaks the handle, Space
    // held moves the anchor. A click on the first anchor closes the path; Enter, Escape, a double-click or another tool ends an open one;
    // Backspace and undo take back the last anchor. What is drawn stays in the tool until it ends, then becomes one undo step: a new shape
    // object where the shape tools put theirs, or more of a stored path when it was drawn on from the end of one or ended at one. Between
    // drawings it adds a point to a segment and deletes a point of the selected paths, and with Alt converts any anchor or pulls handles
    // out of it.
    // @reflect ignore=true
    class PenTool : public Tool {
    public:
        // What a press does.
        enum class Action { Place, Close, Join, Continue, AddPoint, DeletePoint, Convert, Live };

        // @reflect ignore=true
        struct Aim {
            Action action = Action::Place;
            PathHit hit;   // none for closing a path that is not in the document yet
            BLPoint at;    // the anchor or the point of the segment, in the document
        };

        explicit PenTool(ToolContext context)
            : context_(std::move(context)), picker_(context_.document, context_.selection), session_(context_.document),
              snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

        std::string id() const override { return "pen"; }
        std::string title() const override { return "Pen"; }

        // Puts what is drawn into the document.
        void cancel() override { finishDrawing(); }
        void finishDrawing() override;
        bool stepDrawing(bool forward) override;
        bool busy() const override { return drawing() || session_.active(); }
        bool inputDown(const ToolEvent& event) override;
        // Deletes the anchor under the pen's eraser end; not while a path is being drawn.
        bool eraserDown(const ToolEvent& event) override;
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool keyUp(const ToolKeyEvent& event) override;
        bool claimsEscape() const override { return busy() || !context_.selection.empty(); }
        std::optional<newui::CursorKind> cursorAt(const ToolEvent&) const override { return newui::CursorKind::Cross; }
        void paintOverlay(BLContext& ctx) const override;

        bool drawing() const { return !drawn_.empty(); }
        // What is drawn so far, in the document. Drawn on from a path, the first is the end of that path.
        const std::vector<PathAnchor>& drawn() const { return drawn_; }
        Aim aimAt(const newui::Point& pt, bool alt) const;
        // Where the anchor or the end of the handle being placed snapped.
        const SnapResult& snapped() const { return snap_; }
        // The label beside the pointer; empty for nothing.
        std::string badge() const;

    private:
        enum class Gesture { None, Placing, Starting, Ending, Converting, Asking };

        void look() const;
        // Where a press at `event` places an anchor: snapped, and with Shift at 45 degrees from the last one.
        BLPoint placed(const ToolEvent& event);
        // Where a handle dragged out of `anchor` ends: with the pointer, with Shift at steps of 45 degrees, snapped unless Ctrl is held.
        BLPoint handleEnd(const ToolEvent& event, const BLPoint& anchor);
        void hover(const ToolEvent& event);
        void drag(const ToolEvent& event);
        void convert(const PathHit& hit);
        void addPoint(const PathHit& hit);
        void deletePoint(const PathHit& hit);
        // Add, delete or convert (`alt`) a point of a live shape: asks to make it a path first.
        void editLive(const PathHit& hit, bool alt);
        void removeLast();
        // Ends the drawing at `end` when it closes or joins, else at its last anchor.
        void complete(const std::optional<Aim>& end);
        void addShape(std::vector<PathAnchor> anchors, bool closed);
        // The object the path goes into is not locked; says so otherwise.
        bool targetOpen();
        void repaint() const;

        ToolContext context_;
        mutable PathPicker picker_;   // it keeps what it read of the artwork, painting included
        PathEditSession session_;
        Snapper snapper_;
        SnapResult snap_;
        std::optional<SnapHold> hold_;   // while a handle is dragged out of an anchor of a path in the document
        std::vector<PathAnchor> drawn_;
        std::optional<PathEnd> from_;
        Gesture gesture_ = Gesture::None;
        Aim press_;
        Aim hover_;
        Action told_ = Action::Place;        // what the hint bar last told of
        std::optional<BLPoint> endHandle_;   // the in handle dragged out of the anchor the drawing ends at
        BLPoint next_;                       // where a press would place the next anchor
        BLPoint last_;                       // the pointer in the document at the last move
        ToolEvent seen_;
        newui::Point pressView_;
        bool pointerSeen_ = false;
        bool moved_ = false;
        bool broken_ = false;
        bool space_ = false;
    };

}
