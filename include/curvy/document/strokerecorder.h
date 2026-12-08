#pragma once

#include "curvy/document/inputstroke.h"
#include "curvy/document/toolevent.h"

namespace curvy {

    // Collects the samples of one stroke from tool events. It knows nothing of the document, so it can be tested alone.
    // @reflect ignore=true
    class StrokeRecorder {
    public:
        // The least distance, in document units, between two kept samples; a sample nearer than that to the last is dropped (the final sample
        // of a stroke is always kept, see end()).
        void setMinDistance(double distance) { minDistance_ = distance < 0.0 ? 0.0 : distance; }
        double minDistance() const { return minDistance_; }

        void begin(const ToolEvent& event);
        // False when the sample was dropped.
        bool add(const ToolEvent& event);
        // Adds the last sample even when it is near the previous one (so the stroke reaches where the pen came up) and stops recording.
        void end(const ToolEvent& event);
        void cancel();
        bool recording() const { return recording_; }
        const StrokeData& data() const { return data_; }

        static InputSample sampleOf(const ToolEvent& event);

    private:
        StrokeData data_;
        bool recording_ = false;
        double minDistance_ = 0.0;
        bool lastDropped_ = false;
        InputSample dropped_;
    };

}
