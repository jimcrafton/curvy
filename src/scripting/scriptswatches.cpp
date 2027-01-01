#include "scriptmoduleinternal.h"

#include "curvy/document/snapper.h"
#include "curvy/document/tracedimensions.h"

#include <cmath>
#include <stdexcept>

namespace curvy {

    namespace scripting::detail {

        void bindSwatches(py::module_& module) {
            py::class_<Swatch>(module, "Swatch", "A colour (red, green, blue, alpha in 0..1) with an optional name. Changing one changes a copy only; use the document's swatch calls to edit a palette.")
                .def(py::init([](float r, float g, float b, float a, const std::string& name) {
                         Swatch swatch;
                         swatch.r = r;
                         swatch.g = g;
                         swatch.b = b;
                         swatch.a = a;
                         swatch.name = name;
                         return swatch;
                     }),
                     py::arg("r"), py::arg("g"), py::arg("b"), py::arg("a") = 1.0f, py::arg("name") = "")
                .def_readwrite("r", &Swatch::r)
                .def_readwrite("g", &Swatch::g)
                .def_readwrite("b", &Swatch::b)
                .def_readwrite("a", &Swatch::a)
                .def_readwrite("name", &Swatch::name)
                .def_readonly("link", &Swatch::link)
                .def_property("gradient", [](const Swatch& s) { return s.gradient; },
                              [](Swatch& s, const std::optional<Gradient>& gradient) {
                                  const std::string name = s.name;
                                  const std::uint32_t link = s.link;
                                  if (gradient && gradient->kind != Gradient::Kind::Solid && !gradient->stops.empty()) {
                                      s = Swatch::ofGradient(*gradient);
                                  } else {
                                      s.gradient.reset();
                                  }
                                  s.name = name;
                                  s.link = link;
                              }, "The Gradient of a gradient swatch (its kind, stops, spread and blend; not its axis), or None for a colour. Setting one "
                                 "makes r, g, b and a its first stop's.")
                .def("__repr__", [](const Swatch& s) {
                    return "Swatch(" + std::to_string(s.r) + ", " + std::to_string(s.g) + ", " + std::to_string(s.b) + ", " + std::to_string(s.a) + ", '" + s.name + "')";
                });

            py::class_<SnapOptions>(module, "SnapOptions", "Which snaps are on (a copy: assign it back to `doc.snap_options`). `enabled` is the master switch; points (corners, midpoints, centres), edges, crossings, guides, artboards, line_up, perspective, artwork (its anchors, midpoints, paths, boxes and baselines) and smart_guides (lining up with its anchors, corners and centres) switch one kind each. All default to True. locked_artwork, False at first, snaps to locked objects too; grid, False at first, snaps to the grid's lines, grid_size points apart from the ruler origin on (10 at first, above 0).")
                .def(py::init<>())
                .def_readwrite("enabled", &SnapOptions::enabled)
                .def_readwrite("points", &SnapOptions::points)
                .def_readwrite("edges", &SnapOptions::edges)
                .def_readwrite("crossings", &SnapOptions::crossings)
                .def_readwrite("guides", &SnapOptions::guides)
                .def_readwrite("artboards", &SnapOptions::artboards)
                .def_readwrite("line_up", &SnapOptions::lineUp)
                .def_readwrite("perspective", &SnapOptions::perspective)
                .def_readwrite("artwork", &SnapOptions::artwork)
                .def_readwrite("smart_guides", &SnapOptions::smartGuides)
                .def_readwrite("locked_artwork", &SnapOptions::lockedArtwork)
                .def_readwrite("grid", &SnapOptions::grid)
                .def_property("grid_size", [](const SnapOptions& o) { return o.gridSize; },
                              [](SnapOptions& o, double size) {
                                  if (!std::isfinite(size) || size <= 0.0) {
                                      throw std::invalid_argument("grid_size: the size must be above 0");
                                  }
                                  o.gridSize = size;
                              })
                .def("__repr__", [](const SnapOptions& o) {
                    return std::string("SnapOptions(enabled=") + (o.enabled ? "True" : "False") + ", points=" + (o.points ? "True" : "False") + ", edges=" + (o.edges ? "True" : "False") +
                           ", crossings=" + (o.crossings ? "True" : "False") + ", guides=" + (o.guides ? "True" : "False") +
                           ", artboards=" + (o.artboards ? "True" : "False") + ", line_up=" + (o.lineUp ? "True" : "False") +
                           ", perspective=" + (o.perspective ? "True" : "False") + ", artwork=" + (o.artwork ? "True" : "False") +
                           ", smart_guides=" + (o.smartGuides ? "True" : "False") + ", locked_artwork=" + (o.lockedArtwork ? "True" : "False") +
                           ", grid=" + (o.grid ? "True" : "False") + ", grid_size=" + std::to_string(o.gridSize) + ")";
                });

            py::class_<Guide>(module, "Guide", "A ruler guide (a copy: edit through the document). `vertical` is True for a line at x = position, False for y = position; position is in document points.")
                .def(py::init([](bool vertical, double position) { return Guide{vertical, position}; }), py::arg("vertical"), py::arg("position"))
                .def_readonly("vertical", &Guide::vertical)
                .def_readonly("position", &Guide::position)
                .def("__eq__", [](const Guide& a, const Guide& b) { return a == b; })
                .def("__repr__", [](const Guide& g) { return std::string("Guide(") + (g.vertical ? "vertical" : "horizontal") + ", " + std::to_string(g.position) + ")"; });
            py::class_<TraceImage>(module, "TraceImage", "A reference picture on the trace layer, linked by file path (a copy: edit it, then store it with set_trace_image). x, y, width and height are its box in points from the page's top left; opacity runs 0 to 1.")
                .def_readwrite("x", &TraceImage::x)
                .def_readwrite("y", &TraceImage::y)
                .def_readwrite("width", &TraceImage::width)
                .def_readwrite("height", &TraceImage::height)
                .def_readwrite("opacity", &TraceImage::opacity)
                .def_readwrite("visible", &TraceImage::visible)
                .def_readonly("path", &TraceImage::path)
                .def_readonly("pixel_width", &TraceImage::pixelWidth)
                .def_readonly("pixel_height", &TraceImage::pixelHeight)
                .def_property_readonly("loaded", [](const TraceImage& i) { return i.loaded(); }, "False while the linked file is missing or unreadable (the picture then shows as a crossed box).")
                .def("__repr__", [](const TraceImage& i) { return "TraceImage('" + i.path + "', " + std::to_string(i.x) + ", " + std::to_string(i.y) + ", " + std::to_string(i.width) + ", " + std::to_string(i.height) + ")"; });
            py::class_<TraceItem>(module, "TraceItem", "A guide shape on the trace layer (a copy: edit through the document). Kinds 'rect' and 'ellipse' (x, y the top left corner of the box, width and height its size), 'polyline', 'curve' and 'arc' (points and closed; x, y, width, height are its bounding box) and 'line' (x, y its start, width and height the vector to its end; see end_x, end_y), in points from the page's top left.")
                .def(py::init([](double x1, double y1, double x2, double y2) { return TraceItem::rect(x1, y1, x2, y2); }), py::arg("x1"), py::arg("y1"), py::arg("x2"), py::arg("y2"),
                     "A rectangle between two opposite corners.")
                .def_static("line", [](double x1, double y1, double x2, double y2) { return TraceItem::line(x1, y1, x2, y2); }, py::arg("x1"), py::arg("y1"), py::arg("x2"), py::arg("y2"),
                            "A straight line from the first point to the second.")
                .def_static("ellipse", [](double x1, double y1, double x2, double y2) { return TraceItem::ellipse(x1, y1, x2, y2); }, py::arg("x1"), py::arg("y1"), py::arg("x2"), py::arg("y2"),
                            "The ellipse inscribed in the box between two opposite corners.")
                .def_static("polyline", [](const std::vector<std::pair<double, double>>& points, bool closed) {
                                std::vector<BLPoint> vertices;
                                for (const std::pair<double, double>& point : points) {
                                    vertices.push_back(BLPoint(point.first, point.second));
                                }
                                return TraceItem::polyline(vertices, closed);
                            }, py::arg("points"), py::arg("closed") = false,
                            "Straight pieces through a list of (x, y) points; closed joins the last point back to the first (needs 3 or more).")
                .def_static("curve", [](const std::vector<std::pair<double, double>>& points, bool closed) {
                                std::vector<BLPoint> vertices;
                                for (const std::pair<double, double>& point : points) {
                                    vertices.push_back(BLPoint(point.first, point.second));
                                }
                                return TraceItem::curve(vertices, closed);
                            }, py::arg("points"), py::arg("closed") = false,
                            "A smooth curve through a list of (x, y) points: two are a straight piece, more bend it; closed joins the last back to the first (needs 3 or more).")
                .def_static("arc", [](std::pair<double, double> start, std::pair<double, double> via, std::pair<double, double> end) {
                                return TraceItem::arc(BLPoint(start.first, start.second), BLPoint(via.first, via.second), BLPoint(end.first, end.second));
                            }, py::arg("start"), py::arg("via"), py::arg("end"),
                            "The circular arc from `start` through `via` to `end` (three (x, y) points on the circle); points holds those three.")
                .def_static("arc_from_centre", [](std::pair<double, double> centre, std::pair<double, double> start, std::pair<double, double> end, bool clockwise) {
                                return TraceItem::arcFromCentre(BLPoint(centre.first, centre.second), BLPoint(start.first, start.second), BLPoint(end.first, end.second), clockwise);
                            }, py::arg("centre"), py::arg("start"), py::arg("end"), py::arg("clockwise") = false,
                            "The arc about `centre` from `start` round to the direction of `end`, counterclockwise as seen on the page unless clockwise; stored as three points like arc().")
                .def("figures", [](const TraceItem& t) {
                         std::vector<std::pair<std::string, double>> out;
                         for (const TraceFigure& figure : tracedimensions::figures(t)) {
                             out.emplace_back(figure.name, figure.value);
                         }
                         return out;
                     }, "The shape's measurements as (name, value) pairs: lengths in points, angles ('angle', 'sweep') in degrees. rect/ellipse: width, height; line: length, angle; arc: radius, sweep, length; polyline: length1, length2, ...; curve: length.")
                .def("with_figure", [](const TraceItem& t, const std::string& name, double value) {
                         const std::optional<TraceItem> changed = tracedimensions::apply(t, name, value);
                         if (!changed.has_value()) {
                             throw std::runtime_error("cannot set '" + name + "' to that value on this shape");
                         }
                         return *changed;
                     }, py::arg("name"), py::arg("value"),
                     "A copy with one measurement set (see figures; the rules are in docs/trace-layer.md). Raises when the figure is read-only, unknown or the value does not fit; store the result with set_trace_item.")
                .def_property_readonly("points", [](const TraceItem& t) {
                    std::vector<std::pair<double, double>> out;
                    for (const BLPoint& point : t.points) {
                        out.emplace_back(point.x, point.y);
                    }
                    return out;
                })
                .def_property_readonly("closed", [](const TraceItem& t) { return t.closed; })
                .def_property_readonly("end_x", [](const TraceItem& t) { return t.endX(); })
                .def_property_readonly("end_y", [](const TraceItem& t) { return t.endY(); })
                .def_property_readonly("kind", [](const TraceItem& t) { return TraceItem::kindName(t.kind); })
                .def_readonly("x", &TraceItem::x)
                .def_readonly("y", &TraceItem::y)
                .def_readonly("width", &TraceItem::width)
                .def_readonly("height", &TraceItem::height)
                .def("__eq__", [](const TraceItem& a, const TraceItem& b) { return a == b; })
                .def("__repr__", [](const TraceItem& t) {
                    return "TraceItem(" + TraceItem::kindName(t.kind) + ", " + std::to_string(t.x) + ", " + std::to_string(t.y) + ", " + std::to_string(t.width) + ", " + std::to_string(t.height) + ")";
                });

            py::class_<Palette>(module, "Palette", "A named list of swatches (a copy: edit through the document).")
                .def_readonly("name", &Palette::name)
                .def_readonly("swatches", &Palette::swatches)
                .def("__len__", [](const Palette& p) { return p.swatches.size(); })
                .def("__repr__", [](const Palette& p) { return "Palette('" + p.name + "', " + std::to_string(p.swatches.size()) + " swatches)"; });
        }

    }

}
