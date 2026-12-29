#include "curvy/io/pathgeometry.h"

#include "curvy/document/pathpoints.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace curvy {

    namespace {

        // Adds the straight segment from `from` to `to` as a cubic one (handles at a third and two thirds).
        void straightCubic(std::vector<BLPoint>& points, const BLPoint& from, const BLPoint& to) {
            points.push_back(BLPoint(from.x + (to.x - from.x) / 3.0, from.y + (to.y - from.y) / 3.0));
            points.push_back(BLPoint(from.x + (to.x - from.x) * 2.0 / 3.0, from.y + (to.y - from.y) * 2.0 / 3.0));
            points.push_back(to);
        }

        bool samePoint(const BLPoint& a, const BLPoint& b) {
            return std::fabs(a.x - b.x) < 1e-9 && std::fabs(a.y - b.y) < 1e-9;
        }

        // One subpath read from a BLPath: its segments as (kind, points) before they become a Subpath.
        struct Segment {
            int kind;   // 1 line, 2 quadratic, 3 cubic
            BLPoint p[3];
        };

        void finishSubpath(const BLPoint& start, std::vector<Segment>& segments, bool closed, std::vector<Subpath>& out) {
            if (segments.empty()) {
                return;
            }
            const bool curved = std::any_of(segments.begin(), segments.end(), [](const Segment& s) { return s.kind != 1; });
            Subpath subpath;
            subpath.closed = closed;
            subpath.cubic = curved;
            if (!curved) {
                subpath.points.push_back(start);
                for (const Segment& segment : segments) {
                    subpath.points.push_back(segment.p[0]);
                }
                if (closed && subpath.points.size() > 2 && samePoint(subpath.points.front(), subpath.points.back())) {
                    subpath.points.pop_back();
                }
            } else {
                BLPoint at = start;
                subpath.points.push_back(start);
                for (const Segment& segment : segments) {
                    if (segment.kind == 1) {
                        straightCubic(subpath.points, at, segment.p[0]);
                        at = segment.p[0];
                    } else if (segment.kind == 2) {
                        const BLPoint& c = segment.p[0];
                        const BLPoint& end = segment.p[1];
                        subpath.points.push_back(BLPoint(at.x + (c.x - at.x) * 2.0 / 3.0, at.y + (c.y - at.y) * 2.0 / 3.0));
                        subpath.points.push_back(BLPoint(end.x + (c.x - end.x) * 2.0 / 3.0, end.y + (c.y - end.y) * 2.0 / 3.0));
                        subpath.points.push_back(end);
                        at = end;
                    } else {
                        subpath.points.push_back(segment.p[0]);
                        subpath.points.push_back(segment.p[1]);
                        subpath.points.push_back(segment.p[2]);
                        at = segment.p[2];
                    }
                }
                if (closed) {
                    if (!samePoint(at, start)) {
                        straightCubic(subpath.points, at, start);
                    }
                    subpath.points.pop_back();   // the closing anchor is the first one
                }
            }
            if (subpath.points.size() >= 2) {
                out.push_back(std::move(subpath));
            }
            segments.clear();
        }

    }

    std::vector<Subpath> subpathsOf(const BLPath& path) {
        std::vector<Subpath> out;
        const BLPathView view = path.view();
        const std::size_t size = view.size;
        const std::uint8_t* commands = view.command_data;
        const BLPoint* vertices = view.vertex_data;
        std::vector<Segment> segments;
        BLPoint start(0.0, 0.0);
        std::size_t i = 0;
        while (i < size) {
            const std::uint8_t command = commands[i];
            if (command == BL_PATH_CMD_MOVE) {
                finishSubpath(start, segments, false, out);
                start = vertices[i];
                ++i;
            } else if (command == BL_PATH_CMD_ON) {
                Segment segment{1, {vertices[i], BLPoint(), BLPoint()}};
                segments.push_back(segment);
                ++i;
            } else if (command == BL_PATH_CMD_QUAD && i + 1 < size) {
                Segment segment{2, {vertices[i], vertices[i + 1], BLPoint()}};
                segments.push_back(segment);
                i += 2;
            } else if (command == BL_PATH_CMD_CUBIC && i + 2 < size) {
                Segment segment{3, {vertices[i], vertices[i + 1], vertices[i + 2]}};
                segments.push_back(segment);
                i += 3;
            } else if (command == BL_PATH_CMD_CLOSE) {
                finishSubpath(start, segments, true, out);
                ++i;
            } else {
                ++i;
            }
        }
        finishSubpath(start, segments, false, out);
        return out;
    }

    jitnodes::GeometryHandle geometryOf(const std::vector<Subpath>& subpaths, const std::string& key) {
        auto geometry = std::make_shared<jitnodes::Geometry>();
        std::size_t total = 0;
        for (const Subpath& subpath : subpaths) {
            total += subpath.points.size();
        }
        geometry->resizePoints(total);
        float* x = geometry->x();
        float* y = geometry->y();
        std::uint32_t start = 0;
        for (const Subpath& subpath : subpaths) {
            for (std::size_t i = 0; i < subpath.points.size(); ++i) {
                x[start + i] = float(subpath.points[i].x);
                y[start + i] = float(subpath.points[i].y);
            }
            jitnodes::Primitive prim;
            prim.start = start;
            prim.count = std::uint32_t(subpath.points.size());
            prim.closed = subpath.closed;
            prim.kind = subpath.cubic ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
            geometry->addShapePrimitive(prim, key);
            start += prim.count;
        }
        PathPoints::writeTypes(*geometry);
        return geometry;
    }

}
