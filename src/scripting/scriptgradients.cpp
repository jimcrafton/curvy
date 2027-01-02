#include "scriptmoduleinternal.h"

#include "curvy/document/appearancenode.h"
#include "curvy/document/functionpaint.h"
#include "curvy/io/pdf/pdfcalculator.h"

#include <cmath>
#include <stdexcept>

namespace curvy {

    namespace scripting::detail {

        namespace {

            // The fill or the stroke of a shape (ScriptDocument's fill_of and stroke_of give one).
            class ScriptLook {
            public:
                ScriptLook(std::shared_ptr<DocumentGuard> guard, const NodeRef& shape, SketchDocument::LookKind kind)
                    : guard_(std::move(guard)), shape_(shape), kind_(kind) {}

                SketchDocument& document() const { return guard_->get(); }
                const NodeRef& shape() const { return shape_; }
                SketchDocument::LookKind kind() const { return kind_; }

            private:
                std::shared_ptr<DocumentGuard> guard_;
                NodeRef shape_;
                SketchDocument::LookKind kind_;
            };
            class ScriptFillLook : public ScriptLook {
            public:
                ScriptFillLook(std::shared_ptr<DocumentGuard> guard, const NodeRef& shape) : ScriptLook(std::move(guard), shape, SketchDocument::LookKind::Fill) {}
            };
            class ScriptStrokeLook : public ScriptLook {
            public:
                ScriptStrokeLook(std::shared_ptr<DocumentGuard> guard, const NodeRef& shape) : ScriptLook(std::move(guard), shape, SketchDocument::LookKind::Stroke) {}
            };

            template <typename Enum>
            Enum fromName(const std::string& name, const std::vector<std::string>& names, const char* what, int first = 0) {
                for (std::size_t i = 0; i < names.size(); ++i) {
                    if (names[i] == name) {
                        return Enum(int(i) + first);
                    }
                }
                std::string all;
                for (const std::string& one : names) {
                    all += (all.empty() ? "'" : ", '") + one + "'";
                }
                throw py::value_error(std::string(what) + " is one of " + all);
            }
            const std::vector<std::string> kKinds = {"linear", "radial", "points", "conic", "function"};
            const std::vector<std::string> kSpreads = {"pad", "repeat", "reflect"};
            const std::vector<std::string> kSpaces = {"srgb", "linear"};
            const std::vector<std::string> kAxisSpaces = {"box", "user"};

            double finite(double value, const char* what) {
                if (!std::isfinite(value)) {
                    throw py::value_error(std::string(what) + " is a finite number");
                }
                return value;
            }

            GradientStop stopOf(double offset, const Rgba& color, std::uint32_t link = 0) {
                GradientStop stop;
                const auto share = [](double value) { return std::clamp(finite(value, "a stop's number"), 0.0, 1.0); };
                stop.offset = share(offset);
                stop.r = float(share(std::get<0>(color)));
                stop.g = float(share(std::get<1>(color)));
                stop.b = float(share(std::get<2>(color)));
                stop.a = float(share(std::get<3>(color)));
                stop.link = link;
                return stop;
            }

            void setPlace(GradientStop& stop, const std::optional<std::pair<double, double>>& place) {
                if (!place) {
                    stop.x = stop.y = stop.radius = 0.0;
                    return;
                }
                stop.x = std::clamp(finite(place->first, "a place's number"), -10.0, 10.0);
                stop.y = std::clamp(finite(place->second, "a place's number"), -10.0, 10.0);
                stop.radius = stop.radius > 0.0 ? stop.radius : Gradient::kStartRadius;
            }
            void setRadius(GradientStop& stop, double radius) {
                if (!(finite(radius, "a radius") > 0.0)) {
                    throw py::value_error("a radius is more than 0");
                }
                stop = Gradient::pointOf(stop);
                stop.radius = std::clamp(radius, 1e-3, 10.0);
            }

            // GradientStop objects, or pairs of an offset and a colour.
            Gradient::Stops stopsOf(const py::iterable& list) {
                Gradient::Stops stops;
                for (const py::handle& one : list) {
                    if (py::isinstance<GradientStop>(one)) {
                        stops.push_back(one.cast<GradientStop>());
                    } else {
                        const auto pair = one.cast<std::pair<double, Rgba>>();
                        stops.push_back(stopOf(pair.first, pair.second));
                    }
                }
                if (stops.empty()) {
                    throw py::value_error("a gradient has at least one stop");
                }
                Gradient::sort(stops);
                return stops;
            }

            using Axis = std::tuple<double, double, double, double>;
            std::optional<Axis> axisOf(const Gradient& gradient) {
                return gradient.axis == Gradient::Axis::Angle ? std::nullopt : std::optional<Axis>(Axis(gradient.startX, gradient.startY, gradient.endX, gradient.endY));
            }
            void setAxis(Gradient& gradient, const std::optional<Axis>& axis) {
                if (!axis) {
                    gradient.axis = Gradient::Axis::Angle;
                    return;
                }
                const auto [x0, y0, x1, y1] = *axis;
                for (const double value : {x0, y0, x1, y1}) {
                    finite(value, "an axis's number");
                }
                gradient.axis = gradient.axis == Gradient::Axis::User ? Gradient::Axis::User : Gradient::Axis::Box;
                gradient.startX = x0;
                gradient.startY = y0;
                gradient.endX = x1;
                gradient.endY = y1;
            }

            void setFocus(Gradient& gradient, const std::pair<double, double>& focus) {
                if (std::hypot(finite(focus.first, "a focus's number"), finite(focus.second, "a focus's number")) >= 1.0) {
                    throw std::invalid_argument("a focus is inside the gradient's circle: less than 1 from its centre");
                }
                gradient.focusX = focus.first;
                gradient.focusY = focus.second;
            }

            using Numbers = std::tuple<double, double, double, double>;
            void setNumbers(Gradient& gradient, const Numbers& numbers) {
                const auto [a, b, c, d] = numbers;
                gradient.numbers = {finite(a, "a"), finite(b, "b"), finite(c, "c"), finite(d, "d")};
            }

            // A program that cannot run is refused.
            void setFunction(Gradient& gradient, const std::string& program) {
                if (const std::optional<SyntaxProblem>& problem = FunctionPaint(program).problem()) {
                    throw py::value_error("line " + std::to_string(problem->line) + ": " + problem->message);
                }
                gradient.function = program;
            }

            NodeRef lookNode(const ScriptLook& look) {
                return look.document().lookNodeOf(look.shape(), look.kind());
            }

            template <typename Look>
            void bindLook(py::module_& module, const char* name, const char* doc) {
                py::class_<Look>(module, name, doc)
                    .def_property("gradient", [](const Look& look) { return look.document().shapeGradient(look.shape(), look.kind()); },
                                  [](const Look& look, const std::optional<Gradient>& gradient) {
                                      look.document().setShapeGradient(look.shape(), look.kind(), gradient);
                                  },
                                  "The Gradient it is painted with at the current time (a copy: change it and set it back), or None for one colour or none. "
                                  "Setting one shows it, making the node when the shape has none; None paints it with its colour again. What is keyed gets a "
                                  "key at the current time. One undo step.")
                    .def_property("function", [](const Look& look) -> std::optional<std::string> {
                                      const std::optional<Gradient> own = look.document().shapeGradient(look.shape(), look.kind());
                                      return own && own->kind == Gradient::Kind::Function ? std::optional<std::string>(own->function) : std::nullopt;
                                  },
                                  [](const Look& look, const std::string& program) {
                                      Gradient gradient = look.document().shapeGradient(look.shape(), look.kind()).value_or(Gradient());
                                      gradient.kind = Gradient::Kind::Function;
                                      setFunction(gradient, program);
                                      look.document().setShapeGradient(look.shape(), look.kind(), gradient);
                                  },
                                  "The wrangle program of a function paint, or None. It reads x and y (0 to 1 over the shape's box), a, b, c, d (Gradient.numbers), "
                                  "time and number attributes of the shape, and sets Cd.x, Cd.y, Cd.z and alpha, which start as the plain colour. Setting one "
                                  "paints with it, as one undo step; ValueError, with the line, for a program that cannot run.")
                    .def_property_readonly("function_note", [](const Look& look) {
                                               const std::optional<Gradient> own = look.document().shapeGradient(look.shape(), look.kind());
                                               return own && own->kind == Gradient::Kind::Function ? pdf::Calculator::noteOf(own->function) : std::string();
                                           }, "Why its function paint cannot run or goes to PDF as a picture, with the line; empty when neither.")
                    .def_property_readonly("node", [](const Look& look) -> py::object {
                                               const NodeRef ref = lookNode(look);
                                               return ref.valid() ? wrapNode(look.document(), ref) : py::none();
                                           }, "Its node, as a jitnodes node, or None when the shape has none: key its angle, aspect, startX and the others to animate the gradient.")
                    .def("key_stops", [](const Look& look, const std::optional<double>& time) {
                             SketchDocument& document = look.document();
                             const NodeRef ref = lookNode(look);
                             if (!ref.valid()) {
                                 throw std::runtime_error("the shape has no such node");
                             }
                             const double back = document.time();
                             document.setTime(time.value_or(back));
                             document.keyGraphParams({{ref, AppearanceNode::stopsKeyParam}}, "Key Stops");
                             document.setTime(back);
                         }, py::arg("time") = py::none(),
                         "Keys the gradient's stops as one list at a time in seconds, by default the current one. Between two keys with as many stops the "
                         "colours and offsets go from one to the other; a key with another count holds. One undo step.")
                    .def("tie_stop", [](const Look& look, std::size_t stop, std::uint32_t link) { look.document().tieStopSwatch(lookNode(look), stop, link); },
                         py::arg("stop"), py::arg("link"),
                         "Gives a stop (from 0) the colour of the linked swatch with this link, which it follows from then on. One undo step; RuntimeError "
                         "without such a stop or swatch.")
                    .def("use_swatch", [](const Look& look, const Swatch& swatch) { look.document().applyGradientSwatch({look.shape()}, look.kind(), swatch); },
                         py::arg("swatch"),
                         "Paints it with a gradient swatch; it keeps its own axis, aspect and skew. With a linked one it follows the swatch from then on, until "
                         "its colour, kind or stops are changed. One undo step; RuntimeError for a swatch without a gradient.");
            }

        }

        void bindGradients(py::module_& module) {
            py::class_<GradientStop>(module, "GradientStop", "A colour of a gradient at an offset (0 to 1) along it, or of a point gradient at a place. A copy, as the Gradient "
                                                             "that holds it.")
                .def(py::init([](double offset, const Rgba& color, std::uint32_t link) { return stopOf(offset, color, link); }), py::arg("offset"), py::arg("color"),
                     py::arg("link") = 0)
                .def_static("point", [](const std::pair<double, double>& place, const Rgba& color, double radius, std::uint32_t link) {
                                GradientStop stop = stopOf(place.first + place.second - 0.5, color, link);
                                setPlace(stop, place);
                                setRadius(stop, radius);
                                return stop;
                            }, py::arg("place"), py::arg("color"), py::arg("radius") = Gradient::kStartRadius, py::arg("link") = 0,
                            "One of a point gradient, at (x, y) in fractions of the shape's box; the radius, in parts of the box's longer side, is how far its colour reaches.")
                .def_property("place", [](const GradientStop& s) { return s.radius > 0.0 ? std::optional<std::pair<double, double>>(std::make_pair(s.x, s.y)) : std::nullopt; }, &setPlace,
                              "(x, y) in a point gradient, in fractions of the shape's box. None: by its offset, from a quarter into the box to three quarters.")
                .def_property("radius", [](const GradientStop& s) { return Gradient::pointOf(s).radius; }, &setRadius,
                              "How far its colour reaches in a point gradient, in parts of the longer side of the shape's box. Setting it gives the stop a place of its own.")
                .def_property("offset", [](const GradientStop& s) { return s.offset; }, [](GradientStop& s, double offset) { s.offset = stopOf(offset, Rgba()).offset; })
                .def_property("color", [](const GradientStop& s) { return Rgba(s.r, s.g, s.b, s.a); },
                              [](GradientStop& s, const Rgba& color) {
                                  GradientStop changed = stopOf(s.offset, color);
                                  changed.x = s.x;
                                  changed.y = s.y;
                                  changed.radius = s.radius;
                                  s = changed;
                              }, "(r, g, b, a) in 0..1. Setting it unties the stop from its swatch.")
                .def_readonly("link", &GradientStop::link, "The linked swatch it follows (Swatch.link), or 0.")
                .def("__repr__", [](const GradientStop& s) {
                    return "GradientStop(" + Gradient::textOf({s}) + ")";
                });

            py::class_<Gradient>(module, "Gradient",
                                 "A gradient for a shape's fill or stroke (docs/gradients-plan.md). A copy that touches no document: set it on doc.fill_of(node).gradient or "
                                 "doc.stroke_of(node).gradient.")
                .def(py::init([](const std::string& kind, const py::iterable& stops, const std::string& spread, const std::optional<Axis>& axis, const std::string& axisSpace, double angle,
                                 double aspect, double skew, bool alongStroke, const std::string& space,
                                 const std::pair<double, double>& focus, bool perLetter, const std::optional<std::string>& function, const Numbers& numbers) {
                         Gradient g;
                         g.kind = fromName<Gradient::Kind>(kind, kKinds, "a gradient's kind", 1);
                         if (g.kind == Gradient::Kind::Function) {
                             setFunction(g, function.value_or(FunctionPaint::kStarting));
                         }
                         setNumbers(g, numbers);
                         if (g.kind != Gradient::Kind::Function || py::len_hint(stops) > 0) {
                             g.stops = stopsOf(stops);
                         }
                         g.spread = fromName<Gradient::Spread>(spread, kSpreads, "a gradient's spread");
                         g.axis = fromName<Gradient::Axis>(axisSpace, kAxisSpaces, "axis_space", 1);
                         setAxis(g, axis);
                         g.angle = finite(angle, "an angle");
                         g.aspect = (std::max)(finite(aspect, "an aspect"), 0.01);
                         g.skew = finite(skew, "a skew");
                         g.alongStroke = alongStroke;
                         g.blend = fromName<Gradient::Blend>(space, kSpaces, "a gradient's space");
                         setFocus(g, focus);
                         g.perLetter = perLetter;
                         return g;
                     }),
                     py::arg("kind"), py::arg("stops") = py::tuple(), py::arg("spread") = "pad", py::arg("axis") = py::none(), py::arg("axis_space") = "box", py::arg("angle") = 0.0,
                     py::arg("aspect") = 1.0, py::arg("skew") = 0.0, py::arg("along_stroke") = false, py::arg("space") = "srgb",
                     py::arg("focus") = std::make_pair(0.0, 0.0), py::arg("per_letter") = false, py::arg("function") = py::none(),
                     py::arg("numbers") = std::make_tuple(0.0, 0.0, 0.0, 0.0),
                     "stops: GradientStop objects or (offset, (r, g, b, a)) pairs; a 'function' needs none but a program (Fill.function).")
                .def_property("kind", [](const Gradient& g) { return kKinds.at(std::size_t((std::max)(int(g.kind) - 1, 0))); },
                              [](Gradient& g, const std::string& kind) { g.kind = fromName<Gradient::Kind>(kind, kKinds, "a gradient's kind", 1); }, "'linear', 'radial', 'function' (a wrangle program: function), 'conic' (once round the start of its axis, clockwise from the direction of its end) or 'points': each stop's colour at its "
                              "place, and everywhere else their mean by nearness in units of their radius.")
                .def_property("stops", [](const Gradient& g) { return g.stops; }, [](Gradient& g, const py::iterable& stops) { g.stops = stopsOf(stops); },
                              "A list of GradientStop (copies), by offset; set it to such a list or to (offset, (r, g, b, a)) pairs.")
                .def_property("spread", [](const Gradient& g) { return kSpreads.at(std::size_t(g.spread)); },
                              [](Gradient& g, const std::string& spread) { g.spread = fromName<Gradient::Spread>(spread, kSpreads, "a gradient's spread"); },
                              "What is past its ends: 'pad' (the last colours), 'repeat' or 'reflect'.")
                .def_property("axis", &axisOf, &setAxis,
                              "(x0, y0, x1, y1) from its start to its end (a radial one's centre and a place on its rim), or None to go by the angle across the shape's box. "
                              "In fractions of that box, which it follows, unless axis_space is 'user'.")
                .def_property("axis_space", [](const Gradient& g) { return std::string(g.axis == Gradient::Axis::User ? "user" : "box"); },
                              [](Gradient& g, const std::string& space) {
                                  const auto wanted = fromName<Gradient::Axis>(space, kAxisSpaces, "axis_space", 1);
                                  g.axis = wanted == Gradient::Axis::User || g.axis != Gradient::Axis::Angle ? wanted : g.axis;
                              },
                              "'box' or 'user': the units of the space the shape's object draws in, where the gradient stays when the shape moves in it.")
                .def_property("angle", [](const Gradient& g) { return g.angle; }, [](Gradient& g, double angle) { g.angle = finite(angle, "an angle"); },
                              "Degrees, clockwise; used while axis is None.")
                .def_property("aspect", [](const Gradient& g) { return g.aspect; },
                              [](Gradient& g, double aspect) { g.aspect = (std::max)(finite(aspect, "an aspect"), 0.01); },
                              "How wide a radial gradient is across its axis, in parts of its length: below or above 1 it is an ellipse.")
                .def_property("skew", [](const Gradient& g) { return g.skew; }, [](Gradient& g, double skew) { g.skew = finite(skew, "a skew"); },
                              "How far it leans along its axis for a step across it.")
                .def_property("focus", [](const Gradient& g) { return std::make_pair(g.focusX, g.focusY); }, &setFocus,
                              "Where a radial gradient's colours start: (along, across) its axis from the centre, in parts of the radius; less than 1 away.")
                .def_property("function", [](const Gradient& g) { return g.function; }, &setFunction,
                              "The wrangle program of the kind 'function' (Fill.function). With axis_space 'user' its x and y are the units of the space the "
                              "shape's object draws in, not fractions of the box.")
                .def_property("numbers", [](const Gradient& g) { return std::make_tuple(g.numbers[0], g.numbers[1], g.numbers[2], g.numbers[3]); }, &setNumbers,
                              "What the program reads as a, b, c and d: the parameters functionA to functionD of the node, which can be keyed.")
                .def_readwrite("per_letter", &Gradient::perLetter, "On a text: over the box of each letter, not of the whole text.")
                .def_readwrite("along_stroke", &Gradient::alongStroke, "On a stroke: the colours go by the length along the path.")
                .def_property("space", [](const Gradient& g) { return kSpaces.at(std::size_t(g.blend)); },
                              [](Gradient& g, const std::string& space) { g.blend = fromName<Gradient::Blend>(space, kSpaces, "a gradient's space"); },
                              "How colours blend between stops: 'srgb', as SVG and PDF do, or 'linear' light.")
                .def("color_at", [](const Gradient& g, double offset) {
                         const GradientStop s = g.colorAt(finite(offset, "an offset"));
                         return Rgba(s.r, s.g, s.b, s.a);
                     }, py::arg("offset"), "The colour at an offset, as (r, g, b, a).")
                .def("__repr__", [](const Gradient& g) {
                    return "Gradient('" + kKinds.at(std::size_t((std::max)(int(g.kind) - 1, 0))) + "', " + std::to_string(g.stops.size()) + " stops)";
                });

            bindLook<ScriptFillLook>(module, "Fill", "The fill of a shape (Document.fill_of).");
            bindLook<ScriptStrokeLook>(module, "Stroke", "The stroke of a shape (Document.stroke_of).");
            documentClass(module)
                .def("fill_of", [](const ScriptDocument& d, const py::object& node) { return ScriptFillLook(d.guard(), refOf(d.get(), node)); }, py::arg("node"),
                     "The Fill of the shape (`node` is any node of its chain), whose gradient can be read and set.")
                .def("stroke_of", [](const ScriptDocument& d, const py::object& node) { return ScriptStrokeLook(d.guard(), refOf(d.get(), node)); }, py::arg("node"),
                     "The Stroke of the shape, as fill_of.");
        }

    }

}
