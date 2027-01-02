#pragma once

#include <jitnodes/geo/geometry.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Which part of a shape a point is on: its outline (the stroke) or its fill.
    // Gap and Glyph are a text's: the space between two letters, and a letter (textcaret.h finds them, not partAt).
    enum class ShapePart { None, Outline, Fill, Gap, Glyph };

    // @reflect ignore=true
    struct ShapeHit {
        std::size_t shape = 0;       // ordinal in geometry.shapes()
        std::uint32_t first = 0;     // its first primitive
        std::string key;             // empty for an anonymous shape
    };

    // What a marquee takes: Inside = every point of the shape's outline lies in the region; Touches = any point of the outline lies in the
    // region, or the region's edge crosses the shape's fill or stroke (so a region wholly inside a big filled shape touches it).
    enum class RegionMode { Inside, Touches };

    // A cooked geometry seen as shapes (the primitives with one key, a compound shape has holes): their paths, what lies under a point, and what a
    // region takes. It only looks at the geometry, which must outlive it; drawing, bounds, hit testing and marquee picking all go through it.
    // @reflect ignore=true
    class ShapeGeometry {
    public:
        explicit ShapeGeometry(const jitnodes::Geometry& geometry) : geometry_(geometry) {}

        const jitnodes::Geometry& geometry() const { return geometry_; }

        // The path of one shape (all its primitives), with the points mapped to origin + point * scale.
        // A mesh (triangles, patches) has none: it is not drawn, rendered or exported before PN-16.
        BLPath path(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const;
        bool hasMesh(const jitnodes::ShapeRange& shape) const;
        // The outlines of a mesh's triangles and patches, which the canvas shows it by.
        BLPath meshOutline(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const;
        // path() and meshOutline(): what the shape is seen, picked and measured by on the canvas.
        BLPath outline(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const;

        // The topmost shape (drawn last) that covers (x, y), in the geometry's own units: inside its fill, or within `tolerance` of its stroke
        // (a stroke thinner than twice the tolerance counts as that wide). A shape with neither a fill nor a stroke is not hit, but a mesh is,
        // inside its cells or that near their edges. A picture is hit
        // anywhere in its box, or with `throughClear` only where it is not transparent.
        std::optional<ShapeHit> hitAt(float x, float y, float tolerance, bool throughClear = false) const;
        // Which part of shape `shape` (an ordinal in geometry.shapes()) lies under (x, y): the outline when it has a stroke and the point is within
        // half the stroke's width plus `tolerance` of it; otherwise the fill when the shape is closed, has a fill and the point is inside it by its
        // fill rule (even-odd or non-zero), or when it is a picture's box or a mesh's cell; else None.
        ShapePart partAt(std::size_t shape, float x, float y, float tolerance) const;

        // The keys of the shapes a region takes, in drawing order, each once. `polygon` is the region in the geometry's units (a rectangle, an
        // ellipse, a freehand loop and a polygon are all this), filled with the even-odd rule and closed by itself. A shape with neither a fill,
        // a picture, a stroke nor a mesh (nothing to see) and an anonymous shape are skipped; a light is taken when its point is in the region.
        // With RegionMode::Inside the parts of one node's shapes ("#..." keys, a text's letters) are taken together or not at all.
        std::vector<std::string> keysInRegion(const std::vector<BLPoint>& polygon, RegionMode mode) const;

        // The region of a rectangle given by two opposite corners.
        static std::vector<BLPoint> rectRegion(double x0, double y0, double x1, double y1);
        // The region of an ellipse inscribed in the rectangle given by two opposite corners.
        static std::vector<BLPoint> ellipseRegion(double x0, double y0, double x1, double y1);

    private:
        const jitnodes::Geometry& geometry_;
    };

}
