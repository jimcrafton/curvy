#include "curvy/document/strokerecorder.h"

#include <cmath>

namespace curvy {

    InputSample StrokeRecorder::sampleOf(const ToolEvent& event) {
        InputSample s;
        s.x = event.document.x;
        s.y = event.document.y;
        s.viewX = event.view.x;
        s.viewY = event.view.y;
        s.time = event.time;
        s.pressure = event.pressure;
        s.tiltX = event.tiltX;
        s.tiltY = event.tiltY;
        s.twist = event.twist;
        s.hasPressure = event.hasPressure;
        s.hasTilt = event.hasTilt;
        s.pen = event.pen;
        s.eraser = event.eraser;
        s.barrel = event.barrel;
        s.keys = event.keys;
        return s;
    }

    void StrokeRecorder::begin(const ToolEvent& event) {
        data_ = StrokeData();
        data_.samples.push_back(sampleOf(event));
        recording_ = true;
        lastDropped_ = false;
    }

    bool StrokeRecorder::add(const ToolEvent& event) {
        if (!recording_) {
            return false;
        }
        const InputSample s = sampleOf(event);
        const InputSample& last = data_.samples.back();
        if (std::hypot(s.x - last.x, s.y - last.y) < minDistance_) {
            dropped_ = s;
            lastDropped_ = true;
            return false;
        }
        data_.samples.push_back(s);
        lastDropped_ = false;
        return true;
    }

    void StrokeRecorder::end(const ToolEvent& event) {
        if (!recording_) {
            return;
        }
        add(event);
        if (lastDropped_) {
            data_.samples.push_back(dropped_);
            lastDropped_ = false;
        }
        recording_ = false;
    }

    void StrokeRecorder::cancel() {
        data_ = StrokeData();
        recording_ = false;
        lastDropped_ = false;
    }

}
