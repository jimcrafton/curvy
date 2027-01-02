#include "curvy/document/shapegeometry.h"

#include "curvy/document/imagenode.h"
#include "curvy/document/lightnode.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace curvy {

    namespace {

        constexpr double kSeenAlpha = 0.04;   // a picture more transparent than this shows nothing to click

        // Point in polygon by even-odd crossing. The edges are sorted into horizontal bands, so a point only looks at the edges of its own band:
        // a freehand loop has thousands of vertices and a brush stroke tens of thousands of outline points.
        class PolygonIndex {
        public:
            explicit PolygonIndex(const std::vector<BLPoint>& polygon) : polygon_(polygon) {
                minY_ = maxY_ = polygon.front().y;
                minX_ = maxX_ = polygon.front().x;
                for (const BLPoint& p : polygon) {
                    minX_ = std::min(minX_, p.x);
                    maxX_ = std::max(maxX_, p.x);
                    minY_ = std::min(minY_, p.y);
                    maxY_ = std::max(maxY_, p.y);
                }
                bands_ = std::clamp<std::size_t>(polygon.size() / 4, 1, 256);
                height_ = std::max(maxY_ - minY_, 1e-9);
                edges_.resize(bands_);
                for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
                    const double lo = std::min(polygon[i].y, polygon[j].y);
                    const double hi = std::max(polygon[i].y, polygon[j].y);
                    if (lo == hi) {
                        continue;
                    }
                    for (std::size_t b = band(lo); b <= band(hi); ++b) {
                        edges_[b].push_back({polygon[i], polygon[j]});
                    }
                }
            }

            bool inBounds(const BLPoint& p) const { return p.x >= minX_ && p.x <= maxX_ && p.y >= minY_ && p.y <= maxY_; }

            bool contains(const BLPoint& p) const {
                if (!inBounds(p)) {
                    return false;
                }
                bool in = false;
                for (const Edge& e : edges_[band(p.y)]) {
                    if ((e.a.y > p.y) != (e.b.y > p.y) && p.x < (e.b.x - e.a.x) * (p.y - e.a.y) / (e.b.y - e.a.y) + e.a.x) {
                        in = !in;
                    }
                }
                return in;
            }

        private:
            struct Edge {
                BLPoint a;
                BLPoint b;
            };

            std::size_t band(double y) const {
                return std::min(bands_ - 1, std::size_t(std::max(0.0, (y - minY_) / height_ * double(bands_))));
            }

            const std::vector<BLPoint>& polygon_;
            std::vector<std::vector<Edge>> edges_;
            std::size_t bands_ = 1;
            double minX_ = 0.0, maxX_ = 0.0, minY_ = 0.0, maxY_ = 0.0, height_ = 1.0;
        };

        // The outline of each cell of a mesh, a triangle or the four curves round a patch (its first 12 points); nothing for a line or a curve.
        // Calls use(at, count, closed, curves): at(i) is the i-th point, `curves` how many cubic segments there are.
        template <typename Use>
        void eachCell(const jitnodes::Geometry& geo, const jitnodes::Primitive& prim, const Use& use) {
            const jitnodes::PrimPoints points = geo.primPoints(prim);
            const float* px = geo.x();
            const float* py = geo.y();
            const std::uint32_t cell = jitnodes::cellPoints(prim.kind), ring = std::min(cell, 12u);
            for (std::uint32_t from = 0; cell != 0 && from + cell <= points.size(); from += cell) {
                use([&](std::uint32_t i) { return BLPoint(double(px[points[from + i]]), double(py[points[from + i]])); }, ring, true, ring == 12u ? 4u : 0u);
            }
        }

        // Points along the shape's outline: polylines are cut every few units (a concave region can leave between two vertices), cubic
        // segments are sampled.
        std::vector<BLPoint> outlinePoints(const jitnodes::Geometry& geo, const jitnodes::ShapeRange& shape) {
            std::vector<BLPoint> out;
            const auto add = [&out](const auto& at, std::uint32_t count, bool closed, std::uint32_t curves) {
                if (count == 0) {
                    return;
                }
                for (std::uint32_t s = 0; s < curves; ++s) {
                    const std::uint32_t k = s * 3;
                    const BLPoint p0 = at(k), p1 = at(k + 1), p2 = at(k + 2), p3 = at((k + 3) % count);
                    for (int i = 0; i < 16; ++i) {
                        const double t = double(i) / 16.0, u = 1.0 - t;
                        out.push_back(BLPoint(u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
                                              u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y));
                    }
                }
                const std::uint32_t lines = curves > 0 ? 0 : closed ? count : count - 1;
                for (std::uint32_t k = 0; k < lines; ++k) {
                    const BLPoint a = at(k), b = at((k + 1) % count);
                    const int cuts = std::clamp(int(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / 4.0)), 1, 400);
                    for (int i = 0; i < cuts; ++i) {
                        const double t = double(i) / double(cuts);
                        out.push_back(BLPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t));
                    }
                }
                if (!closed) {
                    out.push_back(at(count - 1));
                }
            };
            for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                const jitnodes::Primitive& prim = geo.primitives()[p];
                const std::uint32_t curves = jitnodes::cubicSegments(prim);
                if (jitnodes::cellPoints(prim.kind) != 0) {
                    eachCell(geo, prim, add);
                } else if (prim.kind != jitnodes::PrimKind::cubic || curves > 0) {
                    const jitnodes::PrimPoints points = geo.primPoints(prim);
                    add([&](std::uint32_t k) { return BLPoint(double(geo.x()[points[k]]), double(geo.y()[points[k]])); }, points.size(), prim.closed, curves);
                }
            }
            return out;
        }

        // The region's edge cut into points, at most about `budget` of them.
        std::vector<BLPoint> edgePoints(const std::vector<BLPoint>& polygon, std::size_t budget) {
            double length = 0.0;
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const BLPoint& a = polygon[i];
                const BLPoint& b = polygon[(i + 1) % polygon.size()];
                length += std::hypot(b.x - a.x, b.y - a.y);
            }
            const double step = std::max(1.0, length / double(budget));
            std::vector<BLPoint> out;
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const BLPoint& a = polygon[i];
                const BLPoint& b = polygon[(i + 1) % polygon.size()];
                const int cuts = std::max(1, int(std::ceil(std::hypot(b.x - a.x, b.y - a.y) / step)));
                for (int k = 0; k < cuts; ++k) {
                    const double t = double(k) / double(cuts);
                    out.push_back(BLPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t));
                }
            }
            return out;
        }

    }

    BLPath ShapeGeometry::path(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const {
        const jitnodes::Geometry& geo = geometry_;
        const float* px = geo.x();
        const float* py = geo.y();
        BLPath path;
        for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
            const jitnodes::Primitive& prim = geo.primitives()[p];
            const jitnodes::PrimPoints points = geo.primPoints(prim);
            if (points.size() < 2 || jitnodes::cellPoints(prim.kind) != 0) {   // a mesh is no path
                continue;
            }
            const auto at = [&](std::uint32_t k) { return BLPoint(originX + double(px[points[k]]) * scale, originY + double(py[points[k]]) * scale); };
            path.move_to(at(0));
            if (prim.kind == jitnodes::PrimKind::cubic) {
                const std::uint32_t segments = jitnodes::cubicSegments(prim);
                for (std::uint32_t s = 0; s < segments; ++s) {
                    const std::uint32_t k = s * 3;
                    path.cubic_to(at(k + 1), at(k + 2), at((k + 3) % points.size()));
                }
            } else {
                for (std::uint32_t k = 1; k < points.size(); ++k) {
                    path.line_to(at(k));
                }
            }
            if (prim.closed) {
                path.close();
            }
        }
        return path;
    }

    bool ShapeGeometry::hasMesh(const jitnodes::ShapeRange& shape) const {
        const std::vector<jitnodes::Primitive>& primitives = geometry_.primitives();
        return geometry_.hasVertices() && std::any_of(primitives.begin() + shape.first, primitives.begin() + shape.first + shape.count,
                                                      [](const jitnodes::Primitive& prim) { return jitnodes::cellPoints(prim.kind) != 0; });
    }

    BLPath ShapeGeometry::meshOutline(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const {
        BLPath path;
        if (!hasMesh(shape)) {
            return path;
        }
        for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
            eachCell(geometry_, geometry_.primitives()[p], [&](const auto& point, std::uint32_t count, bool, std::uint32_t curves) {
                const auto at = [&](std::uint32_t k) {
                    const BLPoint p = point(k % count);
                    return BLPoint(originX + p.x * scale, originY + p.y * scale);
                };
                path.move_to(at(0));
                for (std::uint32_t k = 0; k < curves * 3; k += 3) {
                    path.cubic_to(at(k + 1), at(k + 2), at(k + 3));
                }
                for (std::uint32_t k = 1; curves == 0 && k < count; ++k) {
                    path.line_to(at(k));
                }
                path.close();
            });
        }
        return path;
    }

    BLPath ShapeGeometry::outline(const jitnodes::ShapeRange& shape, double originX, double originY, double scale) const {
        BLPath whole = path(shape, originX, originY, scale);
        if (hasMesh(shape)) {
            whole.add_path(meshOutline(shape, originX, originY, scale));
        }
        return whole;
    }

    std::optional<ShapeHit> ShapeGeometry::hitAt(float x, float y, float tolerance, bool throughClear) const {
        const jitnodes::Geometry& geo = geometry_;
        if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
            return std::nullopt;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillA = column("fill.a");
        const float* strokeA = column("stroke.a");
        const float* strokeW = column("stroke.width");
        const float* evenOdd = column("fill.evenOdd");
        const PictureColumns pictures(geo);

        // Blend2D miscounts a point exactly level with a joint between two segments, which a corner on a whole coordinate produces.
        const BLPoint at = BLPoint(double(x), double(y) + 1.0 / 8192.0);
        const std::vector<jitnodes::ShapeRange> shapes = geo.shapes();
        for (std::size_t s = shapes.size(); s-- > 0;) {
            const jitnodes::ShapeRange& shape = shapes[s];
            const std::uint32_t i = shape.first;   // a shape is painted with its first primitive's look
            const bool filled = fillA != nullptr && fillA[i] > 0.0f;
            const bool stroked = strokeA != nullptr && strokeW != nullptr && strokeA[i] > 0.0f && strokeW[i] > 0.0f;
            const bool pictured = pictures.on(i);
            const BLPath cells = meshOutline(shape, 0.0, 0.0, 1.0);
            if (!filled && !stroked && !pictured && cells.is_empty()) {
                continue;
            }
            const BLPath outlinePath = path(shape, 0.0, 0.0, 1.0);
            if (outlinePath.is_empty() && cells.is_empty()) {
                continue;
            }
            bool hit = false;
            if (!cells.is_empty()) {
                BLStrokeOptions options;
                options.width = 2.0 * double(tolerance);
                BLPath edges;
                edges.add_stroked_path(cells, options, bl_default_approximation_options);
                hit = cells.hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN || edges.hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN;
            }
            if (!hit && filled) {
                const BLFillRule rule = evenOdd != nullptr && evenOdd[i] != 0.0f ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO;
                hit = outlinePath.hit_test(at, rule) == BL_HIT_TEST_IN;
            }
            if (!hit && pictured) {
                hit = outlinePath.hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN && (!throughClear || pictures.alphaAt(i, at) >= kSeenAlpha);
            }
            if (!hit && stroked) {
                BLStrokeOptions options;
                options.width = std::max(double(strokeW[i]), 2.0 * double(tolerance));
                BLPath outline;
                outline.add_stroked_path(outlinePath, options, bl_default_approximation_options);
                hit = outline.hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN;
            }
            if (hit) {
                return ShapeHit{s, shape.first, std::string(shape.key)};
            }
        }
        return std::nullopt;
    }

    ShapePart ShapeGeometry::partAt(std::size_t shapeIndex, float x, float y, float tolerance) const {
        const jitnodes::Geometry& geo = geometry_;
        if (!geo.hasPointAttrib("x")) {
            return ShapePart::None;
        }
        const std::vector<jitnodes::ShapeRange> shapes = geo.shapes();
        if (shapeIndex >= shapes.size()) {
            return ShapePart::None;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillA = column("fill.a");
        const float* strokeA = column("stroke.a");
        const float* strokeW = column("stroke.width");
        const float* evenOdd = column("fill.evenOdd");
        const PictureColumns pictures(geo);
        const jitnodes::ShapeRange& shape = shapes[shapeIndex];
        const std::uint32_t i = shape.first;
        const BLPath outlinePath = path(shape, 0.0, 0.0, 1.0);
        const BLPoint at = BLPoint(double(x), double(y) + 1.0 / 8192.0);
        if (meshOutline(shape, 0.0, 0.0, 1.0).hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN) {
            return ShapePart::Fill;
        }
        if (outlinePath.is_empty()) {
            return ShapePart::None;
        }
        if (strokeA != nullptr && strokeW != nullptr && strokeA[i] > 0.0f && strokeW[i] > 0.0f) {
            BLStrokeOptions options;
            options.width = double(strokeW[i]) + 2.0 * double(tolerance);
            BLPath band;
            band.add_stroked_path(outlinePath, options, bl_default_approximation_options);
            if (band.hit_test(at, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN) {
                return ShapePart::Outline;
            }
        }
        bool closed = false;
        for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
            closed = closed || geo.primitives()[p].closed;
        }
        if (closed && ((fillA != nullptr && fillA[i] > 0.0f) || pictures.on(i))) {
            const BLFillRule rule = evenOdd != nullptr && evenOdd[i] != 0.0f ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO;
            if (outlinePath.hit_test(at, rule) == BL_HIT_TEST_IN) {
                return ShapePart::Fill;
            }
        }
        return ShapePart::None;
    }

    std::vector<std::string> ShapeGeometry::keysInRegion(const std::vector<BLPoint>& polygon, RegionMode mode) const {
        const jitnodes::Geometry& geo = geometry_;
        std::vector<std::string> keys;
        std::set<std::string> outside;   // what has a part ("#...", a letter of a text) that is not all inside
        if (polygon.size() < 3 || geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
            return keys;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillA = column("fill.a");
        const float* strokeA = column("stroke.a");
        const float* strokeW = column("stroke.width");
        const float* evenOdd = column("fill.evenOdd");
        const PictureColumns pictures(geo);
        const std::vector<BLPoint> edge = mode == RegionMode::Touches ? edgePoints(polygon, 600) : std::vector<BLPoint>();
        const PolygonIndex index(polygon);
        const auto insidePolygon = [&index](const BLPoint& p, const std::vector<BLPoint>&) { return index.contains(p); };

        for (const jitnodes::ShapeRange& shape : geo.shapes()) {
            if (shape.key.empty()) {
                continue;
            }
            const std::uint32_t i = shape.first;
            const bool filled = (fillA != nullptr && fillA[i] > 0.0f) || pictures.on(i);
            const bool stroked = strokeA != nullptr && strokeW != nullptr && strokeA[i] > 0.0f && strokeW[i] > 0.0f;
            if (lights::isLight(geo, shape)) {
                const std::uint32_t point = geo.primPoints(geo.primitives()[i]).front();
                if (index.contains(BLPoint(double(geo.x()[point]), double(geo.y()[point])))) {
                    keys.push_back(std::string(shape.key));
                }
                continue;
            }
            const bool mesh = hasMesh(shape);
            if (!filled && !stroked && !mesh) {
                continue;
            }
            const std::vector<BLPoint> outline = outlinePoints(geo, shape);
            if (outline.empty()) {
                continue;
            }
            bool taken = false;
            if (mode == RegionMode::Inside) {
                taken = std::all_of(outline.begin(), outline.end(), [&](const BLPoint& p) { return insidePolygon(p, polygon); });
            } else {
                taken = std::any_of(outline.begin(), outline.end(), [&](const BLPoint& p) { return insidePolygon(p, polygon); });
                if (!taken) {
                    const BLPath shapePath = path(shape, 0.0, 0.0, 1.0), cells = meshOutline(shape, 0.0, 0.0, 1.0);
                    BLPath strokeOutline;
                    if (stroked) {
                        BLStrokeOptions options;
                        options.width = std::max(double(strokeW[i]), 1.0);
                        strokeOutline.add_stroked_path(shapePath, options, bl_default_approximation_options);
                    }
                    const BLFillRule rule = evenOdd != nullptr && evenOdd[i] != 0.0f ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO;
                    for (const BLPoint& p : edge) {
                        if ((mesh && cells.hit_test(p, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN) || (filled && shapePath.hit_test(p, rule) == BL_HIT_TEST_IN) || (stroked && strokeOutline.hit_test(p, BL_FILL_RULE_NON_ZERO) == BL_HIT_TEST_IN)) {
                            taken = true;
                            break;
                        }
                    }
                }
            }
            if (taken) {
                keys.push_back(std::string(shape.key));
            } else if (mode == RegionMode::Inside && shape.key.find('#') != std::string_view::npos) {
                outside.insert(std::string(shape.key.substr(0, shape.key.rfind('#'))));
            }
        }
        if (!outside.empty()) {
            keys.erase(std::remove_if(keys.begin(), keys.end(), [&outside](const std::string& key) {
                           const std::size_t part = key.rfind('#');
                           return part != std::string::npos && outside.count(key.substr(0, part)) != 0;
                       }), keys.end());
        }
        return keys;
    }

    std::vector<BLPoint> ShapeGeometry::rectRegion(double x0, double y0, double x1, double y1) {
        return {BLPoint(x0, y0), BLPoint(x1, y0), BLPoint(x1, y1), BLPoint(x0, y1)};
    }

    std::vector<BLPoint> ShapeGeometry::ellipseRegion(double x0, double y0, double x1, double y1) {
        constexpr int steps = 64;
        const double cx = (x0 + x1) * 0.5, cy = (y0 + y1) * 0.5, rx = std::abs(x1 - x0) * 0.5, ry = std::abs(y1 - y0) * 0.5;
        std::vector<BLPoint> out;
        out.reserve(steps);
        for (int i = 0; i < steps; ++i) {
            const double t = 6.283185307179586 * double(i) / double(steps);
            out.push_back(BLPoint(cx + rx * std::cos(t), cy + ry * std::sin(t)));
        }
        return out;
    }

}
