#pragma once

#include "curvy/document/inputstroke.h"

#include <string>
#include <vector>

namespace curvy {

    // Made-up strokes (a plain value each, deterministic) for trying an input asset without drawing: the test-stroke strip of the library graph
    // and `curvy.input.test_stroke` use them. They carry time and, except the mouse one, pressure.
    // @reflect ignore=true
    class TestStrokes {
    public:
        // "Slow curve", "Quick flick", "Circle, mouse" and "Synthetic ramp".
        static std::vector<std::string> names();
        // An empty stroke for an unknown name.
        static StrokeData make(const std::string& name);
    };

}
