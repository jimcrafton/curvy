#pragma once

#include "curvy/base/framerange.h"

namespace curvy {

    // Where frames sit across the timeline's ruler and rows: frame `range.first` at x = `left`, `pixelsPerFrame` apart. Shared by every
    // part drawn against time, so the ruler and the rows line up.
    // @reflect ignore=true
    struct TimelineScale {
        FrameRange range;
        float left = 0.0f;
        float pixelsPerFrame = 1.0f;

        // The whole range across `width`, `margin` in from both ends.
        static TimelineScale fit(const FrameRange& range, float width, float margin);

        float x(double frame) const { return left + float(frame - double(range.first)) * pixelsPerFrame; }
        // The frame nearest to `x`, inside the range.
        int frameAt(float x) const;
        // The smallest of 1, 2, 5, 6, 10, 12, 24 ... frames that is at least `pixels` wide.
        int stepFor(float pixels) const;
    };

}
