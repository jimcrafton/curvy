#pragma once

#include "curvy/base/framerange.h"
#include "curvy/document/noderef.h"
#include "curvy/document/timelinerows.h"

#include <jitnodes/graph/animation.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // A parameter drawn as a curve in Curves mode: its node and float parameter.
    using CurveId = std::pair<NodeRef, std::string>;

    // The values a curve's height spans in Curves mode, `low` at the bottom.
    // @reflect ignore=true
    struct TimelineValueRange {
        double low = 0.0;
        double high = 1.0;
    };

    // A point in Curves mode: a frame (fractions kept) and a value.
    // @reflect ignore=true
    struct TimelineCurvePoint {
        double frame = 0.0;
        double value = 0.0;
    };

    // Where a key's tangent handles are drawn; a side has one only when the segment on that side is bezier.
    // @reflect ignore=true
    struct TimelineKeyHandles {
        std::optional<TimelineCurvePoint> in;
        std::optional<TimelineCurvePoint> out;
    };

    // The arithmetic of Curves mode (docs/timeline-research.md, stage 5), apart from the drawing.
    // @reflect ignore=true
    class TimelineCurves {
    public:
        // A parameter row drawn as a curve: keys that are not all held, or an expression with samples.
        static bool isCurve(const TimelineRow& row);
        static CurveId idOf(const TimelineRow& row) { return {row.node, row.param}; }
        // A keyed curve's colour, 0xRRGGBB, by parameter (an expression's is the theme's expression colour).
        static std::uint32_t colourOf(const std::string& param);
        static double valueAt(const TimelineRow& row, double frame, double fps);
        // The lowest and highest value the curve reaches over the frames, its keys and its handles; none for a row with no curve.
        static std::optional<TimelineValueRange> extent(const TimelineRow& row, const FrameRange& range, double fps);
        static TimelineKeyHandles handlesOf(const std::vector<jitnodes::Keyframe>& keys, std::size_t index, double fps);
        // Moves one handle of keys[index] to `to` (an automatic key becomes free first). The handle stays between its key and the next
        // one in time. Unless `broken`, the other handle turns with it (same slope, its own length).
        static void setHandle(std::vector<jitnodes::Keyframe>& keys, std::size_t index, bool out, TimelineCurvePoint to, double fps, bool broken);
    };

}
