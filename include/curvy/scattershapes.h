#pragma once

#include <jitnodes/geo/geometry.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace curvy {

    // The artwork the Scatter brush stands along a stroke: small closed shapes centred on the origin. The list is fixed; a tool or a script
    // picks one by index or name.
    // @reflect ignore=true
    class ScatterShapes {
    public:
        struct Entry {
            std::string name;
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;   // the fill the copies get when the brush is first used
        };

        static std::size_t count();
        static const Entry& entry(std::size_t index);
        // The index of the shape called `name`, or count() when there is none.
        static std::size_t find(const std::string& name);
        // The outline of shape `index` as one closed polygon (an out-of-range index gives the first shape).
        static std::shared_ptr<jitnodes::Geometry> geometry(std::size_t index);
    };

}
