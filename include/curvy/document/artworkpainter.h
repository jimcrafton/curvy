#pragma once

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <blend2d/blend2d.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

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
            // The uids from the root to the object, as one number: the same for shapes that lie in the same drawing of it. An object of a symbol
            // is drawn in each instance, at that one's time.
            std::uint64_t place = 0;
        };
        // By place. A shape's key holds the uids of the objects around it, so the cooked geometry needs nothing stamped.
        using EffectMap = std::map<std::uint64_t, Effect>;

        // The place of what is in the root network's node `uid`, or in the node `uid` of what is at `around`.
        static constexpr std::uint64_t kRootPlace = 14695981039346656037ull;
        static std::uint64_t placeIn(std::uint64_t around, std::uint32_t uid) { return (around ^ uid) * 1099511628211ull; }   // FNV-1a

        // The effects of every object in `root` and the subnets inside it.
        static EffectMap effectsOf(const jitnodes::Network& root);

        // One painter, two targets: BL_FORMAT_PRGB32, or (NEWUI_BLEND2D_FLOAT) BL_FORMAT_PRGB128F, in which nothing is rounded to 8 bits and
        // colour may go above 1. Both hold display-encoded (sRGB) colour, premultiplied.
        static BLFormat formatOf(const BLContext& ctx);
        // A display-encoded colour made `stops` brighter, as the target of `ctx` takes it: a float target keeps what goes above 1, an 8-bit one
        // clamps it.
        static BLVar styleFor(const BLContext& ctx, float r, float g, float b, float a, float stops = 0.0f);
        // A channel's linear light times 2^stops, encoded again; past white it goes on along the sRGB curve.
        static float brightened(float channel, float stops);

        // How to make the context that `geometry` is painted into: with worker threads when it has many shapes, and always for `floats`,
        // whose pixels take longer to fill. The picture is the same.
        static BLContextCreateInfo contextFor(const jitnodes::Geometry& geometry, bool floats = false);

        // Draws `geometry` with the document's origin (point 0, 0) at pixel (originX, originY) and `scale` pixels per point, clipped to `page`
        // (a rectangle of the document, in points: an artboard's). `dimmed` (optional) names the shapes drawn faded, by key. `visible`
        // (optional, in the target's pixels) skips the shapes that lie wholly outside it.
        static void paint(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY, double scale,
                          const EffectMap& effects, const std::function<bool(const std::string&)>& dimmed = {}, const BLBox* visible = nullptr);
        // The same with the effects of the objects in `root` (may be null), read only for the shapes that are drawn.
        static void paint(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY, double scale,
                          const jitnodes::Network* root, const std::function<bool(const std::string&)>& dimmed);
        // The splats alone (what paint() draws over the shapes), as paint() places them; nothing when the geometry has none. A writer draws
        // them into a picture this way.
        static void paintSplats(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY, double scale);
        // True when `geometry` has splats paintSplats would draw.
        static bool hasSplats(const jitnodes::Geometry& geometry);

        // Some of the shapes of `geometry` (a run of geometry.shapes()), without the splats, as paint() draws them; how a camera's planes are drawn.
        static void paintShapes(BLContext& ctx, const jitnodes::Geometry& geometry, const std::vector<jitnodes::ShapeRange>& shapes, const BLRect& page,
                                double originX, double originY, double scale, const EffectMap& effects,
                                const std::function<bool(const std::string&)>& dimmed = {});
        // The target's pixels those shapes reach, strokes included; nothing for shapes without a path.
        static std::optional<BLBox> boundsOf(const jitnodes::Geometry& geometry, const std::vector<jitnodes::ShapeRange>& shapes, double originX,
                                             double originY, double scale);
        // The effects each of the shapes lies in, outermost first.
        static std::vector<std::vector<Effect>> effectsAround(const std::vector<jitnodes::ShapeRange>& shapes, const EffectMap& effects);
        static std::vector<Effect> effectsOfKey(const std::string& key, const EffectMap& effects);
    };

}
