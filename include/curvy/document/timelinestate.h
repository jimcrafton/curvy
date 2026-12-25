#pragma once

#include "curvy/base/framerange.h"

#include <optional>

namespace curvy {

    // What the timeline's views show: the timeline in the bottom dock (TimelineView) and the settings panel (TimelinePanel).
    // @reflect ignore=true
    struct TimelineState {
        int frame = 0;
        FrameRange range;
        std::optional<FrameRange> work;
        double fps = 24.0;
        bool playing = false;
        bool autoKey = false;
        bool loop = true;
        // False while no document is open: the timeline's controls are disabled and it draws no playhead.
        bool documentOpen = true;
        // EX-25: the document has a camera (the bar's Camera view button shows), and the canvas shows what it sees.
        bool hasCamera = false;
        bool cameraView = false;
        // EX-27: Camera view shows the image effects (the bar's Effects button, enabled in Camera view).
        bool effects = true;
        // EX-33: Camera view shows the frame with motion blur (the bar's Preview motion blur button, enabled in Camera view).
        bool motionBlur = false;
    };

}
