#pragma once

#include "curvy/document/dimensions.h"

#include <blend2d/blend2d.h>
#include <newui/cursor.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // A handle on a selection's box: which edge or corner (-1 left/top, 0 middle, 1 right/bottom on each axis), or the rotate knob above it.
    // @reflect ignore=true
    struct BoxHandle {
        int hx = 0;
        int hy = 0;
        bool rotate = false;
        bool valid = false;
    };

    // The handles the selection tools draw on a document-aligned box (TraceSelectTool, SelectTool): eight that scale and a knob that
    // rotates, at a fixed size on screen. Boxes and points are in document units; `zoom` is screen pixels per document unit.
    namespace boxhandles {

        constexpr double kHandlePixels = 8.0;
        constexpr double kHandleReach = 7.0;
        constexpr double kRotateOffset = 26.0;

        // Where the handle sits.
        BLPoint point(const BLBox& box, const BoxHandle& handle, double zoom);
        // The handle under `document`, the knob first, then corners, then edges; none when the pointer is elsewhere. A scale handle on an axis
        // where the box has no extent is not offered, nor the knob with `knob` false.
        BoxHandle at(const BLBox& box, const BLPoint& document, double zoom, bool knob = true);
        // The box, the knob (unless `knob` is false) and the handles in `tone` (0xRRGGBB); `origin` is where the document's (0, 0) is on screen.
        void paint(BLContext& ctx, const BLBox& box, const BLPoint& origin, double zoom, std::uint32_t tone, bool knob = true);
        // The box's corners, side midpoints and centre: what a drag of it snaps by.
        std::vector<BLPoint> snapPoints(const BLBox& box);
        // `travel` held to the nearest 45-degree direction (Shift while moving).
        BLPoint steppedTravel(const BLPoint& travel);
        // The cursor that says what the handle does.
        newui::CursorKind cursor(const BoxHandle& handle);

        // What dragging a scale handle of `box` to `at` does: factors about `pivot` (the opposite side, or the centre with `aboutCentre`).
        // `proportional` keeps the box's proportions (from a corner, along its diagonal). With `flip` a drag past the pivot flips the factor;
        // without, factors stay above a small minimum.
        struct Scale {
            BLPoint pivot;
            double sx = 1.0;
            double sy = 1.0;
        };
        Scale scaleDrag(const BLBox& box, const BoxHandle& handle, const BLPoint& at, bool aboutCentre, bool proportional, bool flip);
        // The turn, in radians, of a drag of the knob from `from` to `at` around `pivot`; `stepped` rounds it to 15 degrees.
        double rotateDrag(const BLPoint& pivot, const BLPoint& from, const BLPoint& at, bool stepped);

        // The pivot marks (DimensionEditor::pivots): a shape's local transform a ring with a cross, a layer's or group's a filled diamond.
        void paintPivots(BLContext& ctx, const std::vector<DimensionEditor::PivotMark>& marks, const BLPoint& origin, double zoom);
        // The mark under `document` (the last drawn wins), within a few pixels on screen.
        std::optional<std::size_t> pivotAt(const std::vector<DimensionEditor::PivotMark>& marks, const BLPoint& document, double zoom);

        // The readout label of a drag ("120 pt × 80 pt"), a pill below and right of `pointer` (screen pixels); nothing for empty text.
        void paintReadout(BLContext& ctx, const std::string& text, const BLPoint& pointer);

    }

}
