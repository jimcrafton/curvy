#include "scriptmoduleinternal.h"

#include "curvy/document/pathediting.h"
#include "curvy/document/pathoperations.h"

#include <cmath>
#include <functional>
#include <map>

namespace curvy {

    namespace scripting::detail {

        namespace {

            using Pair = std::pair<double, double>;

            // One anchor of a path, a copy.
            struct ScriptPathPoint {
                double x = 0.0;
                double y = 0.0;
                std::optional<Pair> in, out;
                std::string type;
                std::size_t subpath = 0;
                bool closed = false;
            };

            PathShape shapeFrom(const ScriptPath& path) {
                std::optional<PathShape> shape = restShapeOf(path.document(), path.pathNode());
                if (!shape) {
                    throw std::runtime_error("the path is scaled to nothing");
                }
                return std::move(*shape);
            }

            std::vector<ScriptPathPoint> pointsOf(const ScriptPath& path) {
                std::vector<ScriptPathPoint> points;
                const PathShape shape = shapeFrom(path);
                for (std::size_t c = 0; c < shape.points.contours().size(); ++c) {
                    for (const PathAnchor& anchor : shape.points.contours()[c].anchors) {
                        ScriptPathPoint point;
                        point.x = anchor.at.x;
                        point.y = anchor.at.y;
                        if (anchor.hasIn()) {
                            point.in = Pair(anchor.in.x, anchor.in.y);
                        }
                        if (anchor.hasOut()) {
                            point.out = Pair(anchor.out.x, anchor.out.y);
                        }
                        point.type = pointTypeName(anchor.type);
                        point.subpath = c;
                        point.closed = shape.points.contours()[c].closed;
                        points.push_back(point);
                    }
                }
                return points;
            }

            BLPoint handleArg(const Pair& at) {
                if (!std::isfinite(at.first) || !std::isfinite(at.second)) {
                    throw py::value_error("a point's values are finite numbers");
                }
                return BLPoint(at.first, at.second);
            }

            PointType typeArg(const std::string& type) {
                const std::optional<PointType> kind = pointTypeNamed(type);
                if (!kind) {
                    throw py::value_error("a point's type is 'corner', 'smooth' or 'symmetric'");
                }
                return *kind;
            }

            // The handles as given; without a type, the one they show.
            PathAnchor anchorOf(double x, double y, const std::optional<Pair>& in, const std::optional<Pair>& out, const std::optional<std::string>& type) {
                PathAnchor anchor;
                anchor.at = handleArg(Pair(x, y));
                anchor.in = in ? handleArg(*in) : anchor.at;
                anchor.out = out ? handleArg(*out) : anchor.at;
                anchor.type = type ? typeArg(*type) : PathPoints::typeOf(anchor);
                return anchor;
            }

            py::object addPathTo(const ScriptObject& o, const std::vector<ScriptPathPoint>& points, bool closed, const OptionalRgba& fill,
                                 const OptionalRgba& stroke, float strokeWidth, const std::string& name) {
                std::map<std::size_t, PathContour> contours;
                for (const ScriptPathPoint& point : points) {
                    PathContour& contour = contours[point.subpath];
                    contour.closed = contour.closed || closed || point.closed;
                    contour.anchors.push_back(anchorOf(point.x, point.y, point.in, point.out, point.type));
                    contour.cubic = contour.cubic || contour.anchors.back().hasIn() || contour.anchors.back().hasOut();
                }
                std::vector<PathContour> made;
                for (auto& [subpath, contour] : contours) {
                    made.push_back(std::move(contour));
                }
                SketchDocument& document = o.document();
                const NodeRef last = document.addPath(o.ref(), PathPoints(std::move(made)), lookOf(fill, stroke, strokeWidth), name);
                return wrapObject(o.guard(), document.itemOf(last));
            }

            bool editPoints(const ScriptObject& o, const std::vector<long>& indices, double dx, double dy) {
                (void)handleArg(Pair(dx, dy));
                (void)o.node();
                const std::optional<PathShape> shape = pathShapeOf(o.document(), o.ref());
                if (!shape) {
                    throw std::runtime_error("the object has no points to edit");
                }
                std::set<std::size_t> anchors;
                for (const long index : indices) {
                    anchors.insert(pointIndex(shape->points.anchorCount(), index));
                }
                return offsetPathPoints(o.document(), shape->node, anchors, dx, dy);
            }

            // One undo step; RuntimeError for a locked path.
            void edit(const ScriptPath& path, const std::string& step, const std::function<void(PathPoints& points)>& change) {
                PathEditSession session(path.document());
                if (!session.begin(std::vector<NodeRef>{path.pathNode()})) {
                    throw std::runtime_error("the path is locked");
                }
                session.preview([&change](const PathShape&, PathPoints& points) { change(points); });
                if (!session.commit(step) && !session.refusal().empty()) {
                    throw std::runtime_error(session.refusal());
                }
            }

            std::size_t appendPoint(const ScriptPath& path, double x, double y, const std::optional<Pair>& in, const std::optional<Pair>& out,
                                    const std::optional<std::string>& type, long subpath) {
                const PathShape shape = shapeFrom(path);
                const std::vector<PathContour>& contours = shape.points.contours();
                const std::size_t contour = pointIndex(contours.size(), subpath);
                if (contours[contour].closed) {
                    throw py::value_error("the path is closed there: insert_point adds a point to it");
                }
                const PathAnchor anchor = anchorOf(x, y, in, out, type);
                edit(path, "Add Point", [&](PathPoints& points) { points.extend(contour, true, {anchor}); });
                return shape.points.numberOf(PathPoints::Place(contour, contours[contour].anchors.size()));
            }

            std::size_t insertPoint(const ScriptPath& path, long segment, double t) {
                if (!(t > 0.0 && t < 1.0)) {
                    throw py::value_error("t is between 0 and 1");
                }
                const PathShape shape = shapeFrom(path);
                std::size_t count = 0;
                for (const PathContour& contour : shape.points.contours()) {
                    count += contour.segmentCount();
                }
                std::size_t left = pointIndex(count, segment), contour = 0;
                while (left >= shape.points.contours()[contour].segmentCount()) {
                    left -= shape.points.contours()[contour++].segmentCount();
                }
                std::size_t added = 0;
                edit(path, "Add Point", [&](PathPoints& points) { added = points.numberOf(points.insert(contour, left, t)); });
                return added;
            }

            void closePath(const ScriptPath& path) {
                edit(path, "Close Path", [](PathPoints& points) {
                    for (std::size_t c = 0; c < points.contours().size(); ++c) {
                        points.close(c);
                    }
                });
            }

            void setPoint(const ScriptPath& path, long index, const std::optional<double>& x, const std::optional<double>& y,
                          const std::optional<Pair>& in, const std::optional<Pair>& out, const std::optional<std::string>& type) {
                std::optional<PointType> kind;
                if (type) {
                    kind = typeArg(*type);
                }
                const std::size_t number = pointIndex(shapeFrom(path).points.anchorCount(), index);
                const Pair to(x.value_or(0.0), y.value_or(0.0));
                (void)handleArg(to);
                PathEditSession session(path.document());
                if (!session.begin(std::vector<NodeRef>{path.pathNode()})) {
                    throw std::runtime_error("the path is locked");
                }
                session.preview([&](const PathShape&, PathPoints& points) {
                    const PathPoints::Place place = *points.find(number);
                    const BLPoint at = points.anchor(place).at;
                    points.moveTo(place, BLPoint(x.value_or(at.x), y.value_or(at.y)));
                    if (in && out) {
                        points.setHandle(place, false, handleArg(*in));
                        points.setHandle(place, true, handleArg(*out));
                        points.setType(place, kind.value_or(PathPoints::typeOf(points.anchor(place))));
                        return;
                    }
                    if (kind && !in && !out) {
                        points.convert(place, *kind);
                    } else if (kind) {
                        points.setType(place, *kind);
                    }
                    if (in || out) {
                        points.moveHandle(place, out.has_value(), handleArg(out ? *out : *in));
                    }
                });
                session.commit("Edit Point");
            }

            std::size_t deletePoints(const ScriptPath& path, const std::vector<long>& indices) {
                const std::size_t count = shapeFrom(path).points.anchorCount();
                PointSelection points;
                points.node = path.pathNode();
                for (const long index : indices) {
                    points.anchors.insert(pointIndex(count, index));
                }
                return deletePathPoints(path.document(), {points});
            }

            py::object cutAt(const ScriptPath& path, long index) {
                const std::size_t anchor = pointIndex(shapeFrom(path).points.anchorCount(), index);
                const std::vector<PointSelection> ends = cutPath(path.document(), path.pathNode(), {anchor});
                return ends.size() < 2 ? py::object(py::none()) : wrapObject(path.guard(), path.document().itemOf(ends[1].node));
            }

            void reversePath(const ScriptPath& path) {
                edit(path, "Reverse Path", [](PathPoints& points) {
                    for (std::size_t c = 0; c < points.contours().size(); ++c) {
                        points.reverse(c);
                    }
                });
            }

            std::size_t simplifyPath(const ScriptPath& path, double tolerance, double cornerAngle) {
                if (!std::isfinite(tolerance) || tolerance <= 0.0 || !std::isfinite(cornerAngle) || cornerAngle < 0.0 || cornerAngle > 180.0) {
                    throw py::value_error("the tolerance is more than 0, and corner_angle between 0 and 180");
                }
                SimplifyOptions options;
                options.tolerance = tolerance;
                options.cornerAngle = cornerAngle;
                std::size_t gone = 0;
                edit(path, "Simplify Path", [&](PathPoints& points) {
                    const std::size_t before = points.anchorCount();
                    points = simplified(points, {}, options);
                    gone = before - points.anchorCount();
                });
                return gone;
            }

            void smoothPath(const ScriptPath& path) {
                edit(path, "Smooth Path", [](PathPoints& points) { points = smoothed(points, {}); });
            }

            PathEnd endArg(const ScriptPath& path, long index) {
                const PathShape shape = shapeFrom(path);
                const std::optional<PathEnd> end = pathEndAt(shape, pointIndex(shape.points.anchorCount(), index));
                if (!end) {
                    throw py::value_error("a path is joined at the first or last point of an open piece");
                }
                return *end;
            }

        }

        py::object joinPaths(const ScriptDocument& d, const ScriptPath& first, long firstIndex, const ScriptPath& second, long secondIndex) {
            if (&first.document() != &d.get() || &second.document() != &d.get()) {
                throw py::value_error("the paths are of another document");
            }
            const PathEnd a = endArg(first, firstIndex), b = endArg(second, secondIndex);
            if (a.node == b.node && a.contour == b.contour && a.last == b.last) {
                throw py::value_error("the two ends are the same point");
            }
            joinPathEnds(d.get(), a, b);
            return wrapObject(d.guard(), d.get().itemOf(a.node));
        }

        NodeRef ScriptPath::pathNode() const {
            (void)node();
            const NodeRef found = storedPathOf(document(), ref());
            if (!found.valid()) {
                throw std::runtime_error("the object is no longer a path");
            }
            return found;
        }

        void bindPath(py::module_& module) {
            py::class_<ScriptPathPoint>(module, "PathPoint", "An anchor of a path with its handles, as it was when read: Path.set_point changes it. Made by hand it goes into "
                                                           "Object.add_path.")
                .def(py::init([](double x, double y, const std::optional<Pair>& in, const std::optional<Pair>& out, const std::optional<std::string>& type,
                                 std::size_t subpath, bool closed) {
                         ScriptPathPoint point;
                         point.x = x;
                         point.y = y;
                         point.in = in;
                         point.out = out;
                         point.type = pointTypeName(anchorOf(x, y, in, out, type).type);
                         point.subpath = subpath;
                         point.closed = closed;
                         return point;
                     }), py::arg("x"), py::arg("y"), py::arg("in_") = py::none(), py::arg("out") = py::none(), py::arg("type") = py::none(),
                     py::arg("subpath") = 0, py::arg("closed") = false,
                     "in_ and out are (x, y) positions or None. Without a type it is the one the handles show.")
                .def_readonly("x", &ScriptPathPoint::x)
                .def_readonly("y", &ScriptPathPoint::y)
                .def_readonly("in_", &ScriptPathPoint::in, "Where the handle of the segment before it is, as (x, y), or None.")
                .def_readonly("out", &ScriptPathPoint::out, "Where the handle of the segment after it is, as (x, y), or None.")
                .def_readonly("type", &ScriptPathPoint::type, "'corner', 'smooth' (its handles in one line) or 'symmetric' (equally long as well).")
                .def_readonly("subpath", &ScriptPathPoint::subpath, "Which piece of the path it is on, from 0.")
                .def_readonly("closed", &ScriptPathPoint::closed, "Whether that piece is closed.")
                .def("__repr__", [](const ScriptPathPoint& point) {
                    char text[96];
                    std::snprintf(text, sizeof(text), "PathPoint(%.6g, %.6g, '%s')", point.x, point.y, point.type.c_str());
                    return std::string(text);
                });
            py::class_<ScriptPath, ScriptObject>(module, "Path",
                                                 "A shape object that holds its own points: drawn, imported or converted (Document.to_path). Positions are in the "
                                                 "path's own space, before its transforms. Each change is one undo step.")
                .def_property_readonly("points", &pointsOf, "Its anchors as PathPoint objects, one piece after the other. set_point and delete_points count in this order.")
                .def("set_point", &setPoint, py::arg("index"), py::arg("x") = py::none(), py::arg("y") = py::none(), py::arg("in_") = py::none(),
                     py::arg("out") = py::none(), py::arg("type") = py::none(),
                     "Changes one anchor; what is not given stays. Its handles move with it. One handle given turns the other as the type asks, both are "
                     "taken as they are and, without a type, give it. A handle at the anchor itself is none. A type without a handle "
                     "converts as the editor does: 'corner' takes the handles off, 'smooth' keeps handles in one line and else makes them along the "
                     "direction of the neighbours, 'symmetric' makes them equally long too.")
                .def("append_point", &appendPoint, py::arg("x"), py::arg("y"), py::arg("in_") = py::none(), py::arg("out") = py::none(),
                     py::arg("type") = py::none(), py::arg("subpath") = -1,
                     "Adds an anchor after the last one of an open piece (the last piece) and returns its index. The segment to it leaves the anchor before "
                     "straight; set_point gives that one its out handle.")
                .def("insert_point", &insertPoint, py::arg("segment"), py::arg("t") = 0.5,
                     "Adds an anchor at t (between 0 and 1) of a segment, the curve staying as it is, and returns its index. Segments count from 0 through "
                     "the pieces; the closing one is a segment too.")
                .def("close", &closePath, "Closes every open piece of the path, by a segment from its last anchor to its first.")
                .def("cut", &cutAt, py::arg("index"),
                     "Cuts the path at this anchor, which both ends then have. An open piece becomes two paths: this one keeps the part before, the part "
                     "after is a copy of this object with the same look and transform, which is returned. A closed piece opens there, and an end is not "
                     "cut: None.")
                .def("reverse", &reversePath, "Turns the direction of every piece around; the drawing stays as it is.")
                .def("simplify", &simplifyPath, py::arg("tolerance"), py::arg("corner_angle") = 30.0,
                     "Takes out anchors while the curve stays within `tolerance`, in the path's own units; anchors where it turns by more than corner_angle "
                     "degrees stay. Returns how many went.")
                .def("smooth", &smoothPath, "Makes a smooth curve through the same anchors, with new handles.")
                .def("delete_points", &deletePoints, py::arg("indices"),
                     "Deletes these anchors and joins what is left; the shape goes when fewer than two are left. Returns how many were deleted.")
                .def("__repr__", [](const ScriptPath& path) {
                    SketchDocument& doc = path.guard()->get();
                    return !path.stale() && doc.hasNode(path.ref()) ? "Path('" + doc.node(path.ref()).name() + "')" : std::string("Path(<gone>)");
                });
            py::reinterpret_borrow<py::class_<ScriptObject>>(module.attr("Object"))
                .def("add_path", &addPathTo, py::arg("points"), py::arg("closed") = false, py::arg("fill") = py::none(),
                     py::arg("stroke") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "The same from PathPoint anchors with handles and types, such as Path.points; returns the new Path. Anchors with another subpath "
                     "number make another piece; a piece is closed when `closed` or one of its anchors says so.")
                .def("edit_points", &editPoints, py::arg("indices"), py::arg("dx"), py::arg("dy"),
                     "Moves these anchors of a shape object with their handles by (dx, dy) in the shape's own space, in an edit node behind what "
                     "makes the shape: a rectangle, star or text stays one, and a Path keeps its own points. With auto-key on, or when the edit node "
                     "has keys, the offsets are a pose key at the current time (Document.poses). Anchors count as in Path.points. One undo step; "
                     "returns whether anything moved.")
                .def("make_path", [](const ScriptObject& o) {
                         (void)o.node();
                         return wrapObject(o.guard(), o.document().itemOf(o.document().makePath(o.ref())));
                     },
                     "Bakes a shape object into a path with the points it has now, its point edits included, and returns it as a Path. What made the "
                     "shape goes, with its keys; its look and transform stay. One undo step.");
        }

        py::list pointSelectionOf(const ScriptDocument& d) {
            py::list list;
            if (d.selection() == nullptr) {
                return list;
            }
            for (const PointSelection& part : d.selection()->points()) {
                list.append(py::make_tuple(wrapObject(d.guard(), d.get().itemOf(part.node)), std::vector<std::size_t>(part.anchors.begin(), part.anchors.end())));
            }
            return list;
        }

        void setPointSelection(const ScriptDocument& d, const std::vector<std::pair<py::object, std::vector<long>>>& points) {
            if (d.selection() == nullptr) {
                throw std::runtime_error("this run has no editor selection");
            }
            std::vector<PointSelection> chosen;
            std::vector<NodeRef> items;
            for (const auto& [object, indices] : points) {
                const std::optional<PathShape> shape = restShapeOf(d.get(), refOf(d.get(), object));
                if (!shape) {
                    throw py::value_error("points are selected on shapes");
                }
                PointSelection part;
                part.node = shape->node;
                for (const long index : indices) {
                    part.anchors.insert(pointIndex(shape->points.anchorCount(), index));
                }
                part.anchors = shape->points.withShared(part.anchors);
                chosen.push_back(std::move(part));
                items.push_back(shape->item);
            }
            d.selection()->setPoints(chosen);
            if (!items.empty()) {
                d.selection()->replace(items);
            }
        }

    }

}
