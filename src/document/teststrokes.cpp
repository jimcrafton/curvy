#include "curvy/document/teststrokes.h"

#include <cmath>

namespace curvy {

    namespace {

        constexpr double kPi = 3.14159265358979323846;

        InputSample sample(double x, double y, double time, float pressure, bool pen) {
            InputSample s;
            s.x = x;
            s.y = y;
            s.viewX = float(x);
            s.viewY = float(y);
            s.time = 1.0 + time;
            s.pressure = pressure;
            s.hasPressure = pen;
            s.pen = pen;
            return s;
        }

    }

    std::vector<std::string> teststrokes::names() {
        return {"Slow curve", "Quick flick", "Circle, mouse", "Synthetic ramp"};
    }

    StrokeData teststrokes::make(const std::string& name) {
        StrokeData stroke;
        if (name == "Slow curve") {
            const int count = 90;
            for (int i = 0; i < count; ++i) {
                const double u = double(i) / double(count - 1);
                const float pressure = float(0.2 + 0.7 * std::sin(u * kPi) * std::sin(u * kPi * 0.5 + 0.3));
                stroke.samples.push_back(sample(20.0 + u * 280.0, 90.0 + 50.0 * std::sin(u * 2.0 * kPi), u * 3.0, pressure, true));
            }
        } else if (name == "Quick flick") {
            const int count = 30;
            for (int i = 0; i < count; ++i) {
                const double u = double(i) / double(count - 1);
                const float pressure = float(0.3 + 0.6 * std::sin(u * kPi));
                stroke.samples.push_back(sample(30.0 + u * 260.0, 130.0 - 90.0 * std::sin(u * kPi * 0.9), u * 0.25, pressure, true));
            }
        } else if (name == "Circle, mouse") {
            const int count = 120;
            for (int i = 0; i < count; ++i) {
                const double u = double(i) / double(count - 1);
                const double angle = u * 2.0 * kPi;
                stroke.samples.push_back(sample(160.0 + 60.0 * std::cos(angle), 90.0 + 60.0 * std::sin(angle), u * 2.0, 1.0f, false));
            }
        } else if (name == "Synthetic ramp") {
            const int count = 60;
            for (int i = 0; i < count; ++i) {
                const double u = double(i) / double(count - 1);
                stroke.samples.push_back(sample(20.0 + u * 280.0, 90.0, u * 1.5, float(u), true));
            }
        }
        return stroke;
    }

}
