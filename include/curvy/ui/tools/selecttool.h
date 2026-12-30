#pragma once

#include "curvy/ui/tools/marquee.h"
#include "curvy/document/itemtransformsession.h"
#include "curvy/document/noderef.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/snapper.h"
#include "curvy/ui/tools/artboarddrag.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/cameradrag.h"
#include "curvy/ui/tools/kerningdrag.h"
#include "curvy/ui/tools/pathtextdrag.h"
#include "curvy/ui/tools/lightdrag.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/tools/tool.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // The shape under a canvas point, leaving out what is dimmed (outside the group being edited).
    std::optional<ShapeHit> pickableShapeAt(const ToolContext& context, const newui::Point& pt);
    // Selects the shape (the node that made it) under a canvas point, or clears the selection on empty canvas; `additive` adds instead.
    // `innermost` (Ctrl) takes the shape itself instead of the outermost group around it (SelectionModel::pickInnermostShapeKey).
    // True when the press did something.
    bool selectShapeAt(const ToolContext& context, const newui::Point& pt, bool additive, bool innermost = false);

    // The default tool: a click selects what is under the pointer at the current level (a whole group, or a shape that is in no group; see
    // SelectionModel::pickShapeKey), a double-click on a group enters it (Illustrator's isolation: the rest is dimmed and not pickable),
    // Escape or a double-click on empty canvas leaves it, and a drag on empty canvas is a marquee. Settings::selectRegion, selectTwoButton and selectContainment are its options. Primary button
    // = takes what the region fully contains, secondary = what it touches (selectTwoButton; off: both use selectContainment). Shift adds,
    // Ctrl+click picks the innermost shape (Ctrl+Shift adds it), Ctrl still adds in a marquee, Alt subtracts. The polygon takes one press per corner and closes with Enter or a press on its first corner; Escape cancels a region.
    // Also here, because they are selection commands of this tool: Ctrl+A / Tab cycling (selectAll, cycle), Shift+M cycles the region, Escape clears.
    // Resting the pointer on a shape's outline or fill shows its scrub chip (SelectScrub, Settings::scrubKeys and scrubHints).
    // ED-06 (docs/editing-and-shapes-plan.md): a press on a selected item (an unselected one is selected first, as a click does) and a drag
    // past the threshold moves the selection: Shift keeps to 0, 45 and 90 degrees, it snaps (Snapper::snapMove, then alignMove; Ctrl turns
    // it off), Alt held when the drag starts moves copies instead (one undo step "Duplicate", which Ctrl+D then repeats). Arrow keys nudge by
    // Settings::nudgeDistance (Shift ten times); nudges in a row merge into one undo step. The selection's box has eight handles that scale
    // (about the opposite side, about the centre with Alt, in proportion from a corner with Shift, flipping past the opposite side) and a
    // knob that rotates (about the pivot of a single item, the box's centre for several or with Alt; Shift steps 15 degrees). Each drag
    // previews live (ItemTransformSession), shows a readout beside the pointer and ends as one undo step; Escape cancels it.
    // ED-07: the pivot of what is selected shows with the box: a shape's local transform a ring; a layer's or group's own transform (the
    // object selected, or its transform node picked in the graph view, which the box then moves, scales and turns) a diamond. Dragging one moves that pivot without moving anything (DimensionEditor's pivot move, one undo step "Move Pivot"; it snaps to
    // the box's corners, edge midpoints and centre, then as Snapper says, Ctrl not at all); a double-click puts it back at its owner's centre.
    // TX-12: a double-click on a text edits it (the Text tool, then this one again). The handles of a selected area text are its box's and
    // resize that (one undo step "Resize Text Box"), so the text wraps again instead of being scaled; a red + says that not all of it fits.
    // EX-22: a press on an artboard's name selects the artboard and a drag from there moves it (ArtboardDrag); in Object mode a click on an
    // artboard where there is no artwork selects it too. The arrow keys nudge a selected artboard.
    // EX-25: a press on a camera's edge or name selects it. In Object mode a drag from there pans it, and the selected camera has handles that
    // zoom and turn it (CameraDrag); the arrow keys move its centre. What it does not see is dimmed while it is selected.
    // @reflect ignore=true
    class SelectTool : public Tool {
    public:
        explicit SelectTool(ToolContext context)
            : context_(std::move(context)), scrub_(context_), session_(context_.document), pivotEditor_(context_.document, context_.selection), artboardDrag_(context_), cameraDrag_(context_), lightDrag_(context_), kerningDrag_(context_), pathTextDrag_(context_),
              snapper_(context_.document, &context_.settings.snap, context_.snaps) {}

        std::string id() const override { return "select"; }
        std::string title() const override { return "Select"; }

        void cancel() override;
        bool busy() const override { return marquee_.active() || scrub_.scrubbing() || drag_ != Drag::None || artboardDrag_.pressed() || cameraDrag_.pressed() || lightDrag_.pressed() || kerningDrag_.pressed(); }
        // There it only selects and drags lights.
        bool worksInCameraView() const override { return true; }
        std::optional<newui::CursorKind> cursorAt(const ToolEvent& event) const override;
        bool inputDown(const ToolEvent& event) override;
        // On a group enters it; on empty canvas inside a group leaves it; anything else is not used (an ordinary press follows).
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool keyUp(const ToolKeyEvent& event) override;
        // The scrub chip's keys while it shows (SelectScrub).
        bool claimsKey(const ToolKeyEvent& event) const override { return scrub_.claims(event); }
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to the next selection"; }

        const Marquee& marquee() const { return marquee_; }
        SelectScrub& scrub() { return scrub_; }
        // The keys of the shapes the marquee would take now (what the canvas outlines while the region is being drawn).
        const std::vector<std::string>& marqueeHits() const { return marqueeHits_; }
        // selectShapeAt with this tool's context.
        bool selectAt(const newui::Point& pt, bool additive, bool innermost = false) { return selectShapeAt(context_, pt, additive, innermost); }
        // Cycles the region shape (Rectangle, Ellipse, Freehand, Polygon) and says which.
        void cycleRegion();
        // Every shape of the document (its nodes) replaces the selection.
        void selectAll();
        // The next / previous shape in drawing order replaces the selection (wrapping round). False when no shape is selected.
        bool cycle(int step);
        // DG-39: Object or Local (SelectionModel::transformMode) for what a drag, a nudge and the pivots change; says which. A workspace
        // change sets it again (WorkspaceController).
        void setTransformMode(TransformMode mode);
        void toggleTransformMode();
        // Selects the camera whose edge, name or handle is under the pointer and starts its drag; false when there is none.
        bool pressCamera(const ToolEvent& event);

        // The box the handles are on (the selected items' paths, not their strokes) while they show: no drag, marquee or scrub running and
        // something unlocked selected.
        std::optional<BLBox> handleBox() const;
        // The handle under a document point; none when the handles do not show or the point is elsewhere.
        BoxHandle handleAt(const BLPoint& document) const;
        // Moves the selection one nudge (Settings::nudgeDistance, ten with `large`) in the direction (dx, dy), each -1, 0 or 1. A nudge of
        // the same items within a second of the last, with no other step between, joins its undo step. True when something moved.
        bool nudge(int dx, int dy, bool large);
        // The pivot marks shown with the box of one item (selectedPivots), and during a pivot drag; empty otherwise, and for a selection of
        // several items.
        std::vector<DimensionEditor::PivotMark> pivotMarks() const;
        bool dragging() const {
            return drag_ == Drag::Moving || drag_ == Drag::Scaling || drag_ == Drag::Rotating || drag_ == Drag::Pivot || drag_ == Drag::TextBox;
        }
        // What the label beside the pointer says during a drag (dx and dy, W x H, or the angle, in document units); empty otherwise.
        std::string readout() const;

    private:
        enum class Drag { None, Pressed, Moving, Scaling, Rotating, Pivot, TextBox };

        // The one selected area text whose box the handles resize; kNoNode for another selection. One that is turned, sheared or flipped
        // scales as any item does.
        NodeRef boxedText() const;
        // Its box in the document.
        BLBox textBoxOf(const NodeRef& text) const;
        void resizeTextBox(const ToolEvent& event);

        // The press moved past the threshold: the session begins (on copies, for an Alt-drag).
        void beginDrag(const ToolEvent& event);
        void updateDrag(const ToolEvent& event);
        void finishDrag(const ToolEvent& event);
        void cancelDrag();
        // The pointer's travel since the press, kept to 45 degree steps with Shift, otherwise snapped unless Ctrl is held.
        BLPoint moveDelta(const ToolEvent& event);
        // Where the dragged handle goes: the pointer, snapped unless Ctrl is held.
        BLPoint scalePoint(const ToolEvent& event, bool aboutCentre, bool proportional);
        BLPoint rotatePivot(bool aboutCentre) const;
        // DimensionEditor::pivots() of the transforms the selected items stand for (SketchDocument::transformItemOf), unlocked ones only.
        std::vector<DimensionEditor::PivotMark> selectedPivots() const;
        // A layer or group around `node` is what a selected item stands for (transformItemOf): a press there drags that object.
        bool withinSelectedObject(const NodeRef& node) const;
        // The pointer's document point for a pivot drag: onto the box's nine points within reach, else as Snapper says; Ctrl: as it is.
        BLPoint pivotPoint(const ToolEvent& event);
        std::optional<ShapeHit> hitAt(const newui::Point& pt) const { return pickableShapeAt(context_, pt); }
        std::vector<NodeRef> picked(const std::vector<std::string>& keys) const;
        bool marqueeMayStart(const newui::Point& pt) const;
        void beginMarquee(const newui::Point& pt, bool secondary, std::uint32_t keys);
        void updateMarqueeHits();
        void finishMarquee();
        // The selected artboard, when nothing else is selected; invalid otherwise.
        NodeRef selectedArtboard() const;
        // The selected camera's frame, when nothing else is selected.
        std::optional<CameraFrame> selectedCamera() const;
        // The camera and the part of its frame that a press at `pt` takes: the selected one's handles (Object mode), then any one's edge or
        // name. The part is None where there is none.
        std::pair<NodeRef, CameraPart> cameraPartAt(const newui::Point& pt) const;

        ToolContext context_;
        Marquee marquee_;
        std::vector<std::string> marqueeHits_;
        SelectScrub scrub_;

        NodeRef boxedText_;                                   // the area text whose box is being resized
        std::optional<jitnodes::GraphSnapshot> boxBefore_;

        ItemTransformSession session_;
        DimensionEditor pivotEditor_;
        ArtboardDrag artboardDrag_;
        CameraDrag cameraDrag_;
        LightDrag lightDrag_;
        KerningDrag kerningDrag_;
        PathTextDrag pathTextDrag_;
        std::optional<DimensionEditor::PivotMark> pivotPress_;   // the mark pressed; none for any other press
        Snapper snapper_;
        SnapResult lastSnap_;
        std::optional<SnapHold> hold_;                        // from the start of a drag to its end
        Drag drag_ = Drag::None;
        BoxHandle handle_;                                    // the handle pressed; none for a move
        BLBox gestureBox_ = BLBox(0.0, 0.0, 0.0, 0.0);        // the selection's box when the press came
        BLPoint pressAt_;                                     // in document units
        newui::Point pressView_;
        newui::Point pointerView_;
        std::uint32_t pressKeys_ = 0;
        bool clickSelectsAlone_ = false;                      // a press on one item of a wider selection: without a drag it selects that one
        std::vector<NodeRef> originals_;                      // the selection before an Alt-drag's copies replaced it
        std::vector<NodeRef> copies_;
        std::size_t duplicateMark_ = 0;
        std::string duplicateStep_;
        BLPoint delta_;                                       // the last move previewed
        double sx_ = 1.0;
        double sy_ = 1.0;
        double radians_ = 0.0;
        std::size_t nudgeMark_ = 0;                           // the undo depth before the run of nudges began
        std::size_t nudgeDepth_ = std::numeric_limits<std::size_t>::max();
        std::string nudgeStep_;
        double nudgeTime_ = 0.0;
        std::vector<NodeRef> nudgeItems_;
    };

}
