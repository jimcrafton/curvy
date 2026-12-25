#pragma once

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/node.h>

#include <newui/color.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const lightNodeType = "curvyLight";
    // On the primitive a light makes; other primitives have 0.
    inline const char* const lightAttrib = "light.on";

    // What a light is at one time.
    // @reflect ignore=true
    struct Light {
        double x = 0.0, y = 0.0;                                       // in the content of its layer or group, before its own transform
        double depth = 0.0;                                            // points behind the plane of what it is in
        newui::Color colour = newui::Color(1.0f, 0.95f, 0.85f, 1.0f);   // sRGB; its alpha is not used
        double brightness = 0.0;                                       // stops
    };

    // A light (docs/image-effects-plan.md, EX-32): one point, as a shape of one primitive with its key, so what moves, hides, picks and copies
    // shapes does the same to it. A primitive of one point has no outline, so nothing that draws or writes shapes shows it. It is the whole chain of a
    // shape object, whose `depth` is the light's.
    // @reflect ignore=true
    class LightNode : public jitnodes::Node {
    public:
        LightNode();

        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;
    };

    namespace lights {

        // A light in cooked artwork.
        struct Point {
            std::uint32_t point = 0;    // its index in the geometry
            double x = 0.0, y = 0.0;    // as the geometry has them
            double depth = 0.0;         // with those of the objects around it
            newui::Color colour;
            double brightness = 0.0;    // stops, with those of the objects around it
            std::string key;            // of its shape
            std::size_t order = 0;      // how many of shapesWithout() are drawn before it
        };

        bool any(const jitnodes::Geometry& geometry);
        bool isLight(const jitnodes::Geometry& geometry, const jitnodes::ShapeRange& shape);
        // In drawing order.
        std::vector<Point> of(const jitnodes::Geometry& geometry);
        // The geometry's shapes that are no lights.
        std::vector<jitnodes::ShapeRange> shapesWithout(const jitnodes::Geometry& geometry);
        // The object a light's shape key names (the light node itself when it is in none), looked up from the root network; null when it is gone.
        const jitnodes::Node* ownerOf(const jitnodes::Network& root, const std::string& key);

    }

    void registerLightNode();

}
