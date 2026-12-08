#pragma once

#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/document/tracelayer.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Selects, moves and deletes the shapes of the trace layer. A press on a shape's outline selects it (Shift adds or removes it) and a drag from
    // there moves everything selected; a press on empty canvas clears the selection and a drag from it is a marquee that takes the shapes it fully
    // contains. A move snaps (see Snapper; Ctrl turns it off). Delete or Backspace removes the selection, Escape drops a drag or, with none going
    // on, clears the selection. A move or a delete is one undo step and goes straight to SketchDocument's trace layer; the node graph and the canvas selection are never touched.
    // @reflect ignore=true
    class TraceSelectTool : public Tool {
    public:
        explicit TraceSelectTool(ToolContext context) : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap) {}

        // A selected shape set has handles on its bounding box: dragging a corner or an edge scales (about the opposite side, about the centre
        // with Alt, in proportion when "Keep proportions" is on, the other way round with Shift) and the knob above the box rotates about
        // its centre (Shift steps 15 degrees). The labels of X, Y, Width, Height and Rotate on the card scrub too. All of it previews live
        // and ends as one undo step (TraceTransform, SketchDocument::transformTraceItems).

        std::string id() const override { return "traceSelect"; }
        std::string title() const override { return "Trace select"; }

        void activate() override;
        void cancel() override;
        bool busy() const override { return mode_ != Mode::Idle; }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        void paintOverlay(BLContext& ctx) const override;
        // X and Y (the selection box's top left, typed to move), Width and height of the box, typed in the document's unit, with a lock that
        // keeps the proportions (the shapes scale about the box's top left corner), and Rotate by: degrees typed turn the selection about the
        // centre of its box (the field shows 0 again). A rotated rect or ellipse becomes a polyline or curve (TraceItem::rotatedAbout).
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to the selected shapes"; }
        bool optionsStayOpen() const override { return true; }

        // The selected shapes (indices into the trace layer), in ascending order. Indices that no longer exist are left out.
        std::vector<std::size_t> selection() const;
        // Deletes the selected shapes; false when nothing was selected or the layer refused (locked).
        bool deleteSelection();

        // Handle sizes, in screen pixels.
        static constexpr double kHandlePixels = 8.0;
        static constexpr double kHandleReach = 7.0;
        static constexpr double kRotateOffset = 26.0;
        // A scale handle: which edge or corner of the selection's box (-1 left/top, 0 middle, 1 right/bottom on each axis), or the rotate knob.
        // @reflect ignore=true
        struct Handle {
            int hx = 0;
            int hy = 0;
            bool rotate = false;
            bool valid = false;
        };
        // The handle under a document point (none when nothing is selected or the pointer is elsewhere). A scale handle on an axis where the
        // selection has no extent is not offered.
        Handle handleAt(const BLPoint& document) const;
        // True while a handle drag or a scrub is previewing a transform.
        bool previewing() const { return mode_ == Mode::Scaling || mode_ == Mode::Rotating || mode_ == Mode::Scrubbing; }
        // What the previewed gesture would do to the selection (the identity when none).
        TraceTransform previewTransform() const;

    private:
        enum class Mode { Idle, Pressed, Moving, Marquee, Scaling, Rotating, Scrubbing };
        enum class Scrub { None, X, Y, Width, Height, Rotation };

        BLPoint handlePoint(const BLBox& box, const Handle& handle) const;
        void beginHandle(const Handle& handle, const BLPoint& at);
        // Turns the pointer into transform_ for the handle being dragged.
        void dragHandle(const ToolEvent& event);
        ToolOption scrubbed(ToolOption option, Scrub scrub, double unit);
        bool scrubBegin(Scrub scrub, double& value);
        void scrubChange(double value);
        void scrubEnd(bool changed);
        bool commit(const TraceTransform& transform, const char* what);

        std::size_t hitAt(const BLPoint& document) const;
        bool selected(std::size_t index) const;
        void dropStale();
        // The bounding box of the selected shapes; nothing when none is selected.
        std::optional<BLBox> selectionBox() const;
        // The marquee's rectangle in document points, between the press and the pointer.
        BLBox marqueeBox() const;
        void finishMarquee();

        // How far the selection has been dragged: the pointer's travel, pulled so that one of the selection's own snap points lands on a
        // neighbouring shape or guide (the selection itself does not attract), unless Ctrl is held. Keeps the mark in lastSnap_.
        BLPoint dragDelta(const ToolEvent& event);

        ToolContext context_;
        Snapper snapper_;
        SnapResult lastSnap_;
        BLPoint delta_;
        std::vector<std::size_t> selected_;
        Mode mode_ = Mode::Idle;
        bool lockProportions_ = true;
        BLPoint pressAt_;
        BLPoint pointer_;
        TraceTransform transform_;
        BLBox gestureBox_ = BLBox(0.0, 0.0, 0.0, 0.0);   // the selection's box when a handle drag or a scrub began
        Handle handle_;           // the handle being dragged
        Scrub scrub_ = Scrub::None;
    };

}
