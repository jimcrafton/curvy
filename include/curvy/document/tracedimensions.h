#pragma once

#include "curvy/document/tracelayer.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // One measurement of a trace shape, as the Trace Dimension tool labels it and as a script reads it. `value` is in points, or in degrees when
    // `angle` is set (the caller converts with Units for display). `anchor` is where the label sits, in document points.
    // @reflect ignore=true
    struct TraceFigure {
        std::string name;
        double value = 0.0;
        bool angle = false;
        BLPoint anchor;
        bool editable = false;
    };

    // The figures of a trace shape and how one is changed. Both are pure: they read or build TraceItem values and never touch a document, so
    // the tool and scripts use them the same way (the caller stores the result with SketchDocument::setTraceItem, one undo step).
    //   Rect, Ellipse:  "width", "height"; the top left corner stays.
    //   Line:           "length" only; the start and the direction stay.
    //   Arc:            "radius" (centre, start angle and sweep stay), "sweep" (degrees, 0 to 360 exclusive, direction stays; centre, radius and start
    //                   stay) and "length"; three points on a line give only a read-only "length".
    //   PolyLine:       "length1", "length2", ... one per piece; changing one moves every later vertex along it, so the closing piece of a closed
    //                   shape is read-only.
    //   Curve:          "length" (read-only).
    // @reflect ignore=true
    class TraceDimensions {
    public:
        static std::vector<TraceFigure> figures(const TraceItem& item);
        // The shape with the figure `name` set to `value` (points, or degrees for an angle); nothing when the figure does not exist, is read-only
        // or the value is not usable (not finite, zero or negative where a size is meant, a sweep of 360 or more, a shape that would not be valid).
        static std::optional<TraceItem> apply(const TraceItem& item, const std::string& name, double value);
    };

}
