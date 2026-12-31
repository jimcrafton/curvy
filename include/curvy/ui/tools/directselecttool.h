#pragma once

#include "curvy/document/pathediting.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/tools/marquee.h"
#include "curvy/ui/tools/tool.h"

#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // Direct Select (docs/pen-plan.md, PI-24): selects and moves the anchors, handles and segments of stored paths. A click selects an anchor
    // or a segment's two (Shift adds or removes), a drag moves the selected anchors, a handle, or bends the segment; a drag from empty canvas
    // or from a fill is a marquee over the anchors of every path. Alt-drag breaks a handle, or pulls handles out of an anchor without any.
    // The arrow keys nudge, Delete removes, Escape clears. Each drag is one undo step. Live shapes and texts show their anchors hollow: what moves
    // them goes to an edit node and the shape stays live (PathEditSession); what changes their number asks to make the shape a path first. What is selected is SelectionModel::points(); the shape objects those are on are the selected items, so the
    // panels, and the Select tool afterwards, have them.
    // @reflect ignore=true
    class DirectSelectTool : public Tool {
    public:
        explicit DirectSelectTool(ToolContext context)
            : context_(std::move(context)), picker_(context_.document, context_.selection), session_(context_.document),
              snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

        std::string id() const override { return "directSelect"; }
        std::string title() const override { return "Direct Select"; }

        // Lets go of points on shapes that were deselected while another tool was current.
        void activate() override;
        void deactivate() override;
        void cancel() override;
        bool busy() const override { return drag_ != Drag::None || session_.active(); }
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;
        bool inputDown(const ToolEvent& event) override;
        // Deletes the anchor under the pen's eraser end, selected or not.
        bool eraserDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool keyUp(const ToolKeyEvent& event) override;
        bool claimsEscape() const override { return busy() || !context_.selection.points().empty() || !context_.selection.empty(); }
        void paintOverlay(BLContext& ctx) const override;

        std::vector<ToolOption> options() override;
        bool optionsStayOpen() const override { return true; }
        // How many points are selected.
        std::string optionsNote() const override;

        // What is under a view point.
        PathHit hitAt(const newui::Point& pt) const;
        // The label beside the pointer: what a press would do, or how far a drag has gone; empty for nothing.
        std::string badge() const;
        // Where the anchor or the end of the handle being dragged snapped.
        const SnapResult& snapped() const { return snap_; }
        // The arrow keys: each of dx and dy -1, 0 or 1. Nudges of the same points within a second join one undo step.
        bool nudge(int dx, int dy, bool large);
        // False when no point is selected, or none that can be deleted (which it says).
        bool deletePoints();
        // For the point ring, whichever of the point tools is current: true when an anchor is there, which is selected unless it already was.
        bool selectPointAt(const newui::Point& view);
        // The preview of path.simplify: what it would leave is drawn over the paths, and the card tells how many points go. It ends when the
        // command runs or another tool is chosen, and with Escape.
        bool simplifyPreview() const { return simplifying_; }
        void setSimplifyPreview(bool on);
        // The points path.simplify would work on, before and after.
        std::pair<std::size_t, std::size_t> simplifyCounts() const;

    private:
        // A path as path.simplify would leave it, kept until the path, the points or the options change.
        // @reflect ignore=true
        struct Simplified {
            std::shared_ptr<const PathShape> from;
            std::set<std::size_t> anchors;
            double tolerance = 0.0;
            double cornerAngle = 0.0;
            PathShape shape;
        };

        enum class Drag { None, Pressed, Moving, Handle, Pulling, Bending, Marquee, Scrubbing };

        // Selects these points, and the shape objects they are on.
        void choose(const std::vector<PointSelection>& points);
        // `anchors` of `node` joined to the selection, or taken out of it.
        std::vector<PointSelection> with(const NodeRef& node, const std::set<std::size_t>& anchors, bool add) const;
        std::size_t selectedCount() const;
        // The box of the selected points in the document.
        std::optional<BLBox> selectedBox() const;
        // The one selected anchor.
        std::optional<std::pair<std::shared_ptr<const PathShape>, PathPoints::Place>> single() const;
        void look() const;
        void beginDrag(const ToolEvent& event);
        void updateDrag(const ToolEvent& event);
        void finishMarquee();
        void moveSelected(double dx, double dy);
        // How far the anchor pressed goes: with the pointer, with Shift at steps of 45 degrees, snapped unless Ctrl is held.
        BLPoint anchorTravel(const ToolEvent& event);
        // Where the handle dragged ends, in the document: with the pointer, with Shift at steps of 45 degrees about its anchor, snapped unless
        // Ctrl is held.
        BLPoint handleEnd(const ToolEvent& event);
        // The artwork to snap to, without these anchors.
        void holdSnaps(const std::vector<PointSelection>& without);
        bool begin(const std::vector<PointSelection>& points);
        // Commits the drag; says what was done, or why it was not.
        void finish(const char* step);
        void repaint() const;
        ToolOption position(const std::string& id, const std::string& label, bool isX);
        ToolOption handleLength(const std::string& id, const std::string& label, bool out);
        std::optional<double> lengthOf(bool out) const;
        void setLength(bool out, double length);
        // The paths path.simplify works on: those with selected points, else the selected ones.
        const std::vector<Simplified>& simplified() const;
        std::vector<ToolOption> simplifyOptions();

        ToolContext context_;
        mutable PathPicker picker_;   // it keeps what it read of the artwork, painting included
        PathEditSession session_;
        Snapper snapper_;
        SnapResult snap_;                      // of the anchor or handle being dragged
        std::optional<SnapHold> hold_;         // from the start of a drag of anchors or a handle to its end
        std::vector<PointSelection> before_;  // the points selected before the session made paths of strokes
        Drag drag_ = Drag::None;
        PathHit press_;
        PathHit hover_;
        Marquee marquee_;
        BLPoint pressAt_;
        BLPoint delta_;
        newui::Point pressView_;
        newui::Point pointer_;
        bool pointerSeen_ = false;
        bool alt_ = false;
        bool deselectOnUp_ = false;   // a Shift+press on what was selected: without a drag it leaves the selection
        bool aloneOnUp_ = false;      // a press on one of several: without a drag it becomes the only one
        double scrubFrom_ = 0.0;
        bool simplifying_ = false;
        mutable std::vector<Simplified> simplified_;

        std::size_t nudgeMark_ = 0;
        std::size_t nudgeDepth_ = std::numeric_limits<std::size_t>::max();
        double nudgeTime_ = 0.0;
        std::vector<PointSelection> nudged_;
    };

}
