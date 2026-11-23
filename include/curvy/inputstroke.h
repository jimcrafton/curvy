#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace curvy {

    // One reading of the pen or mouse while a stroke is drawn. A plain value, so a script can hold copies of it.
    struct InputSample {
        double x = 0.0;            // document units
        double y = 0.0;
        float viewX = 0.0f;        // where it was on screen
        float viewY = 0.0f;
        double time = 0.0;         // seconds on the QueryPerformanceCounter clock
        float pressure = 1.0f;     // 0..1; 1 for a mouse or a pen that reports none
        float tiltX = 0.0f;        // degrees
        float tiltY = 0.0f;
        float twist = 0.0f;        // degrees
        bool hasPressure = false;
        bool hasTilt = false;
        bool pen = false;
        bool eraser = false;
        bool barrel = false;
        std::uint32_t keys = 0;    // newui key modifier mask while it was taken
    };

    // The samples of one stroke, in the order they came. Turning them into geometry is the job of InputAttributePipeline.
    struct StrokeData {
        std::vector<InputSample> samples;
        bool closed = false;

        std::size_t size() const { return samples.size(); }
        bool empty() const { return samples.empty(); }
        // Seconds between the first and the last sample.
        double duration() const {
            return samples.size() < 2 ? 0.0 : samples.back().time - samples.front().time;
        }
        // The length of the polyline through the samples, in document units.
        double length() const;
        // True when any sample came from a pen.
        bool pen() const;
        bool eraser() const;
    };

}
