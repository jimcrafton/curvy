#pragma once

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <blend2d/blend2d.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace curvy {

    // Draws cooked artwork (each shape as a path, filled and stroked from its fill.* and stroke.* attributes) into a Blend2D context. The render
    // node draws with it, and so does the canvas's older direct path until the canvas shows the render node's image.
    // Geometry a jitnodes `render` node set up (render.* details) has its points with a `radius` drawn as soft sprites by jitnodes' splat
    // renderer, over the shapes and clipped to the page: additive ones added to what is below, the others composited over it
    // (docs/splats.md).
    // @reflect ignore=true
    class ArtworkPainter {
    public:
        // An object (layer or group) whose opacity is below 1 or whose blend is not Normal; its shapes are painted into a layer of their own and
        // composited, so the object fades and blends as one.
        struct Effect {
            std::uint32_t uid = 0;
            float opacity = 1.0f;
            int blend = 0;
        };
        // By the object node's uid. A shape's key holds the uids of the objects around it, so the cooked geometry needs nothing stamped.
        using EffectMap = std::map<std::uint32_t, Effect>;

        // The effects of every object in `root` and the subnets inside it.
        static EffectMap effectsOf(const jitnodes::Network& root);

        // Draws `geometry` with the page's top-left at (originX, originY) and `scale` pixels per point, clipped to the page (`pageWidth` x
        // `pageHeight` points). `dimmed` (optional) names the shapes drawn faded, by key. `visible` (optional, in the page origin's pixel space)
        // skips the shapes that lie wholly outside it.
        static void paint(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX, double originY,
                          double scale, const EffectMap& effects, const std::function<bool(const std::string&)>& dimmed = {},
                          const BLBox* visible = nullptr);
        // The splats alone (what paint() draws over the shapes), as paint() places them; nothing when the geometry has none. A writer draws
        // them into a picture this way.
        static void paintSplats(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX,
                                double originY, double scale);
        // True when `geometry` has splats paintSplats would draw.
        static bool hasSplats(const jitnodes::Geometry& geometry);
    };

}
