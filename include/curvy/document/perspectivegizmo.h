#pragma once

#include "curvy/document/perspectiverig.h"

#include <blend2d/blend2d.h>

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace curvy {

    // The setup box of the perspective rig: a sample box drawn in the rig's perspective, dragged to move the vanishing points (docs/perspective-setup.md).
    // Everything is plain geometry in document points; sizes are given in screen pixels times `scale` (1 / zoom) so the box looks the same size at any
    // zoom. The rig stays a list of points: the gizmo is worked out from them (and from `anchor`, where the box sits in one and two point) every time.
    //
    // In three point the three points are not independent: the centre of vision is the orthocenter of their triangle, and the box is drawn round it. A
    // drag that would make the triangle obtuse (the centre of vision leaving it) stops short of that.
    // @reflect ignore=true
    class PerspectiveGizmo {
    public:
        // Which part of the box a press landed on. Top is the top or the bottom face.
        enum class Side { None, Left, Right, Top };

        struct Face {
            std::vector<BLPoint> corners;
            Side side = Side::None;
            bool filled = true;   // false: the one point seen from inside the box, drawn as an outline
        };

        struct Layout {
            bool valid = false;
            std::vector<Face> faces;                                // back to front
            std::vector<std::pair<BLPoint, BLPoint>> rays;          // from each point to the box's corners
            std::optional<BLPoint> centre;                          // three point: the centre of vision
            std::vector<BLPoint> triangle;                          // three point: the three points
            BLPoint aim;                                            // where the box is (the Cone style's direction)
        };

        static constexpr int kVariants = 3;
        static constexpr double kMinDistance = 160.0;   // pixels: how close a point may be dragged to the box's axis
        static constexpr double kMaxDistance = 6000.0;
        static constexpr double kAcuteMargin = 1.05;    // the vertical point stays this far beyond the limit of an acute triangle

        // The points of a fresh rig: kind 1..3 (the number of points), variant 1..3 (how the horizon sits against the box, see docs), the box centred
        // on `anchor`. An empty list for a kind or variant out of range.
        static std::vector<BLPoint> setup(int kind, int variant, const BLPoint& anchor, double scale);
        static const char* variantName(int kind, int variant);

        PerspectiveGizmo(const PerspectiveRig& rig, const BLPoint& anchor, double scale);

        std::size_t kind() const { return points_.size(); }
        Layout layout() const;

        // The points after dragging `side` by `factor` (above 1 pushes the points further away). Left moves the left point, Right the right one, Top
        // both; `secondary` moves the vertical point instead (three point only). The box stays where it is, so in three point the horizon moves.
        // Unchanged points for a kind or side the drag does not apply to.
        std::vector<BLPoint> dragged(Side side, bool secondary, double factor) const;

        // The point's place after the single point of a one point rig is dragged by `delta`.
        std::vector<BLPoint> moved(const BLPoint& delta) const;

        // The least distance of the vertical point from the horizon that keeps the triangle acute, for these two distances from the axis.
        static double minVertical(double left, double right);

    private:
        std::vector<BLPoint> points_;
        BLPoint anchor_;
        double scale_ = 1.0;
    };

}
