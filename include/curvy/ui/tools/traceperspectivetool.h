#pragma once

#include "curvy/document/perspectivegizmo.h"
#include "curvy/document/perspectiverig.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/tools/tool.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Places and moves the vanishing points of the trace layer's perspective rig (see PerspectiveRig). A press on empty canvas drags out the
    // first point only while the rig is empty (later presses on empty canvas do nothing, so a finished setup is not disturbed); a press on a
    // point drags that one; the change is made on release, as one undo step, and shows while dragging. Delete removes the point last touched, Escape drops a drag or the selection. Points snap like the
    // other trace tools (Ctrl turns it off). Nothing here touches the node graph.
    //
    // With no rig the tool offers the setup picker (ToolContext::pickPerspective: 1, 2 or 3 point, and a variant), which makes the points and shows
    // the setup box (PerspectiveGizmo). Dragging a face of the box moves the point it heads for (the secondary button the vertical point in three
    // point); Enter puts the box away, B brings it back. The guides come from the active point (a press on a point or a face makes it active, Tab
    // steps to the next) in the layer's style; spacing and style are the tool's options.
    // @reflect ignore=true
    class TracePerspectiveTool : public Tool {
    public:
        explicit TracePerspectiveTool(ToolContext context) : context_(std::move(context)), snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

        std::string id() const override { return "tracePerspective"; }
        std::string title() const override { return "Perspective"; }

        void activate() override;
        void cancel() override;
        bool busy() const override { return mode_ != Mode::Idle; }
        bool inputDown(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool claimsKey(const ToolKeyEvent& event) const override;
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Spacing and style are saved with the document"; }

        // The point the last press picked, or PerspectiveRig::kNone.
        std::size_t selected() const { return selected_; }
        bool boxShown() const { return boxShown_; }
        void showBox(bool shown);
        // Makes a rig of `kind` points (1..3) and `variant` (1..3) round the middle of the canvas and shows the setup box; the picker calls it.
        void setUp(int kind, int variant);
        // Asks the host for the picker (no-op without one).
        void choose();
        // The point guides come from steps to the next one.
        void nextActive();
        // Where the setup box sits (document points), for the checks.
        BLPoint anchor() const { return anchor_; }

        // Pointer reach, in screen pixels, for picking a vanishing point.
        static constexpr double kPickPixels = 10.0;
        // Screen pixels of drag for one doubling of a point's distance (the same as the Space + Ctrl zoom drag).
        static constexpr double kDoublingPixels = 200.0;

    private:
        enum class Mode { Idle, Placing, Moving, Box };

        BLPoint snapped(const ToolEvent& event);
        void ensureAnchor();
        bool hitBox(const BLPoint& at, PerspectiveGizmo::Side& side) const;
        void beginBox(const ToolEvent& event, PerspectiveGizmo::Side side, bool secondary);
        void makeActive(std::size_t index);

        ToolContext context_;
        Snapper snapper_;
        SnapResult lastSnap_;
        Mode mode_ = Mode::Idle;
        std::size_t selected_ = PerspectiveRig::kNone;
        BLPoint point_;

        bool boxShown_ = true;
        bool anchorSet_ = false;
        BLPoint anchor_;
        std::optional<BLPoint> hover_;
        PerspectiveGizmo::Side boxSide_ = PerspectiveGizmo::Side::None;
        bool boxSecondary_ = false;
        newui::Point boxStartView_;
        BLPoint boxStartDocument_;
        double boxScale_ = 1.0;
        PerspectiveRig boxStartRig_;
        std::vector<BLPoint> boxPoints_;
    };

}
