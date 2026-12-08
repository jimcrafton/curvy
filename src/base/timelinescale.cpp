#include "curvy/base/timelinescale.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace curvy {

    TimelineScale TimelineScale::fit(const FrameRange& range, float width, float margin) {
        TimelineScale scale;
        scale.range = range;
        scale.left = margin;
        const int span = (std::max)(range.last - range.first, 1);
        scale.pixelsPerFrame = (std::max)(width - 2.0f * margin, 1.0f) / float(span);
        return scale;
    }

    int TimelineScale::frameAt(float at) const {
        const double frame = double(range.first) + double(at - left) / double(pixelsPerFrame);
        return std::clamp(int(std::lround(frame)), range.first, range.last);
    }

    int TimelineScale::stepFor(float pixels) const {
        static const int steps[] = {1, 2, 5, 6, 10, 12, 24, 48, 60, 120, 240, 480, 600, 1200, 2400};
        for (int step : steps) {
            if (float(step) * pixelsPerFrame >= pixels) {
                return step;
            }
        }
        return steps[std::size(steps) - 1];
    }

}
