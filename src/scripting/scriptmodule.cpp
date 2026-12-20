#include "curvy/scripting/scriptmodule.h"

#include "curvy/document/blendmodes.h"
#include "curvy/services/commandregistry.h"
#include "curvy/document/dimensions.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/userassetlibrary.h"
#include "curvy/document/inputattributes.h"
#include "curvy/document/teststrokes.h"
#include "curvy/services/keymap.h"
#include "curvy/services/messagelog.h"
#include "curvy/services/ringset.h"
#include "curvy/services/scrubset.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/services/settings.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/shapetable.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/snapper.h"
#include "curvy/services/taskcenter.h"
#include "curvy/document/timelinecurves.h"
#include "curvy/document/timelinerows.h"
#include "curvy/document/tracedimensions.h"
#include "curvy/scripting/wranglecheck.h"

#include <newui/fontmanager.h>
#include <pyGuard.h>
#include <pyHandles.h>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace py = pybind11;

namespace curvy {

    namespace {

        using Rgba = std::tuple<float, float, float, float>;

        void notifyFileHook(bool contentReplaced);

        std::string fileFailure(const std::string& what, const std::string& path, const SketchDocument& document) {
            return "could not " + what + " " + path + (document.lastError().empty() ? std::string() : ": " + document.lastError());
        }

        // Held by every script object that reaches into the document: a document that closed turns into an error, not a crash.
        class DocumentGuard {
        public:
            DocumentGuard(SketchDocument& document, ScriptTransaction& transaction)
                : document_(&document), transaction_(&transaction) {}

            SketchDocument& get() const {
                if (document_.get() == nullptr) {
                    throw std::runtime_error("the document is closed");
                }
                return *document_.get();
            }

            ScriptTransaction& transaction() const { return *transaction_; }

        private:
            ScriptDocumentRef document_;
            ScriptTransaction* transaction_;
        };

        // Around a call that moves or clears the undo history: what the script did so far is closed as a step first and a new one starts
        // after, so the depth the transaction noted stays meaningful.
        class HistoryChange {
        public:
            explicit HistoryChange(const DocumentGuard& guard) : document_(guard.get()), transaction_(guard.transaction()) {
                covered_ = transaction_.covers(document_);
                if (covered_) {
                    transaction_.end();
                }
            }

            ~HistoryChange() {
                if (covered_) {
                    transaction_.begin(document_);
                }
            }

            HistoryChange(const HistoryChange&) = delete;
            HistoryChange& operator=(const HistoryChange&) = delete;

        private:
            SketchDocument& document_;
            ScriptTransaction& transaction_;
            bool covered_ = false;
        };

        class ScriptDocument {
        public:
            ScriptDocument(SketchDocument& document, ScriptTransaction& transaction, SelectionModel* selection, SnapOptions* snap)
                : guard_(std::make_shared<DocumentGuard>(document, transaction)), selection_(selection), snap_(snap) {}

            SketchDocument& get() const { return guard_->get(); }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            SelectionModel* selection() const { return selection_; }
            SnapOptions* snap() const { return snap_; }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            SelectionModel* selection_;
            SnapOptions* snap_;
        };

        NodeRef refOf(SketchDocument& document, const py::object& value);
        py::object wrapNode(SketchDocument& document, const NodeRef& ref);

        // `doc.assets`: the asset operations that rewrite nodes, as undo steps of the document (the functions of jitnodes.assets act on a bare
        // network and would bypass the document's undo stack and shape sync).
        class ScriptAssets {
        public:
            explicit ScriptAssets(std::shared_ptr<DocumentGuard> guard) : guard_(std::move(guard)) {}

            std::size_t updateInstances(const std::optional<std::string>& name) const {
                jitnodes::python::EventRestriction::checkLibrary("update_instances");
                SketchDocument& doc = guard_->get();
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                const std::size_t count = jitnodes::updateAssetInstances(doc.network(), name ? *name : std::string());
                if (count > 0) {
                    doc.commitGraphEdit(before, "Update assets");
                }
                return count;
            }

            py::object unlock(const py::object& node) const {
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                jitnodes::python::EventRestriction::checkNode(node.cast<const jitnodes::python::PyNode&>().network(), ref.id, "unlock");
                jitnodes::Network& network = doc.networkOf(ref.scope);
                if (!doc.hasNode(ref) || !network.node(ref.id).isAssetInstance()) {
                    throw std::runtime_error("the node is not an asset instance");
                }
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                jitnodes::unlockAssetInstance(network, ref.id);
                doc.commitGraphEdit(before, "Unlock asset");
                return wrapNode(doc, ref);
            }

            // Publishes a subnet of the document as an input asset (a file in the user's library folder, installed), so it can be named by
            // curvy.input.process() and Object.add_stroke(). Not undoable: the document is not changed.
            std::string publishInput(const py::object& node, const std::string& name) const {
                jitnodes::python::EventRestriction::checkLibrary("publish_input");
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                if (!doc.hasNode(ref) || doc.node(ref).childNetwork() == nullptr) {
                    throw std::invalid_argument("the node is not a subnet");
                }
                const std::filesystem::path& folder = userassetlibrary::activeUserFolder();
                if (folder.empty()) {
                    throw std::runtime_error("the input asset library folder is not known (no editor window)");
                }
                const std::string type = name.empty() ? doc.node(ref).name() : name;
                const std::string problem = userassetlibrary::publish(doc.networkOf(ref.scope), ref.id, type, folder);
                if (!problem.empty()) {
                    throw std::invalid_argument(problem);
                }
                return type;
            }

            // Puts the registered definition of the input asset back into the subnet. One undo step.
            void revertInput(const py::object& node, const std::string& name) const {
                SketchDocument& doc = guard_->get();
                const NodeRef ref = refOf(doc, node);
                if (!doc.hasNode(ref) || doc.node(ref).childNetwork() == nullptr) {
                    throw std::invalid_argument("the node is not a subnet");
                }
                const jitnodes::GraphSnapshot before = doc.snapshotGraph();
                const std::string problem = userassetlibrary::revert(doc.networkOf(ref.scope), ref.id, name);
                if (!problem.empty()) {
                    throw std::invalid_argument(problem);
                }
                doc.commitGraphEdit(before, "Revert input asset");
            }

            std::string strokeAsset(const py::object& node) const {
                SketchDocument& doc = guard_->get();
                return doc.strokeAssetOf(refOf(doc, node));
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
        };

        // A layer or a group.
        class ScriptObject {
        public:
            ScriptObject(std::shared_ptr<DocumentGuard> guard, NodeRef ref)
                : guard_(std::move(guard)), ref_(ref), replaceCount_(guard_->get().replaceCount()) {}

            // Ids start again when the whole document is replaced (New, open), so an object from before may share its id with an
            // unrelated one now: it counts as gone.
            bool stale() const { return guard_->get().replaceCount() != replaceCount_; }

            SketchDocument& document() const {
                if (stale()) {
                    throw std::runtime_error("the object no longer exists");
                }
                return guard_->get();
            }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            const NodeRef& ref() const { return ref_; }
            const NodeRef& liveRef() const {
                (void)document();
                return ref_;
            }

            // The object may have been deleted or replaced (undo, move) since the script got it.
            jitnodes::Node& node() const {
                SketchDocument& doc = document();
                if (!doc.hasNode(ref_)) {
                    throw std::runtime_error("the object no longer exists");
                }
                return doc.node(ref_);
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            NodeRef ref_;
            std::uint64_t replaceCount_;
        };

        py::object wrapNode(SketchDocument& document, const NodeRef& ref) {
            return py::cast(jitnodes::python::PyNode(jitnodes::python::NetworkRef::borrowed(document.networkOf(ref.scope)), ref.id));
        }

        py::object wrapObject(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            return py::cast(ScriptObject(guard, ref));
        }

        py::list wrapObjects(const std::shared_ptr<DocumentGuard>& guard, const std::vector<NodeRef>& refs) {
            py::list list;
            for (const NodeRef& ref : refs) {
                list.append(wrapObject(guard, ref));
            }
            return list;
        }

        // A script names nodes either as a graph node handle or as a layer or group.
        NodeRef refOf(SketchDocument& document, const py::object& value) {
            if (py::isinstance<ScriptObject>(value)) {
                return value.cast<const ScriptObject&>().liveRef();
            }
            const auto& node = value.cast<const jitnodes::python::PyNode&>();
            if (const std::optional<std::uint32_t> scope = document.scopeOfNetwork(node.network().raw())) {
                return NodeRef(*scope, node.id());
            }
            throw std::invalid_argument("the node is not in this document's graph");
        }

        std::vector<NodeRef> refsOf(SketchDocument& document, const py::sequence& values) {
            std::vector<NodeRef> refs;
            for (const py::handle item : values) {
                refs.push_back(refOf(document, py::reinterpret_borrow<py::object>(item)));
            }
            return refs;
        }

        std::uint32_t scopeFor(SketchDocument& document, const py::object& parent) {
            if (parent.is_none()) {
                return 0;
            }
            return document.scopeOfSubnet(refOf(document, parent));
        }

        // ---- Keys: a script names one as (node, param, frame), frames at the document's frame rate ----

        jitnodes::KeyInterp interpFrom(const std::string& name) {
            if (name == "constant") {
                return jitnodes::KeyInterp::constant;
            }
            if (name == "linear") {
                return jitnodes::KeyInterp::linear;
            }
            if (name == "smooth") {
                return jitnodes::KeyInterp::smooth;
            }
            if (name == "bezier") {
                return jitnodes::KeyInterp::bezier;
            }
            throw std::invalid_argument("interpolation is 'constant', 'linear', 'smooth' or 'bezier', not '" + name + "'");
        }

        const char* interpName(jitnodes::KeyInterp interp) {
            switch (interp) {
                case jitnodes::KeyInterp::constant:
                    return "constant";
                case jitnodes::KeyInterp::smooth:
                    return "smooth";
                case jitnodes::KeyInterp::bezier:
                    return "bezier";
                case jitnodes::KeyInterp::linear:
                    break;
            }
            return "linear";
        }

        jitnodes::KeyTangent tangentFrom(const std::string& name) {
            if (name == "free") {
                return jitnodes::KeyTangent::free;
            }
            if (name == "auto") {
                return jitnodes::KeyTangent::automatic;
            }
            throw std::invalid_argument("tangent is 'free' or 'auto', not '" + name + "'");
        }

        // An animation layer named by its id or its name; None and "Base" are the base (0).
        std::uint32_t layerArg(SketchDocument& document, const py::handle& layer) {
            if (layer.is_none()) {
                return 0;
            }
            if (py::isinstance<py::str>(layer)) {
                const std::string name = layer.cast<std::string>();
                if (name == "Base") {
                    return 0;
                }
                const std::uint32_t id = document.network().animLayerId(name);
                if (id == 0) {
                    throw std::invalid_argument("no animation layer named '" + name + "'");
                }
                return id;
            }
            const std::uint32_t id = layer.cast<std::uint32_t>();
            if (id != 0 && document.findAnimLayer(id) == nullptr) {
                throw std::invalid_argument("no animation layer with id " + std::to_string(id));
            }
            return id;
        }

        std::vector<KeyRef> keyRefsOf(SketchDocument& document, const py::iterable& keys) {
            const double fps = document.network().fps();
            std::vector<KeyRef> refs;
            for (const py::handle item : keys) {
                const py::sequence key = py::reinterpret_borrow<py::sequence>(item);
                if (key.size() != 3 && key.size() != 4) {
                    throw std::invalid_argument("a key is (node, param, frame) or (node, param, frame, layer)");
                }
                refs.push_back(KeyRef{refOf(document, key[0]), key[1].cast<std::string>(), key[2].cast<double>() / fps,
                                      key.size() == 4 ? layerArg(document, key[3]) : 0u});
            }
            return refs;
        }

        py::list keyTuples(SketchDocument& document, const std::vector<KeyRef>& keys) {
            const double fps = document.network().fps();
            py::list out;
            for (const KeyRef& key : keys) {
                const double frame = std::round(key.time * fps * 1e6) / 1e6;
                if (key.layer != 0) {
                    out.append(py::make_tuple(wrapNode(document, key.node), key.param, frame, key.layer));
                } else {
                    out.append(py::make_tuple(wrapNode(document, key.node), key.param, frame));
                }
            }
            return out;
        }

        newui::Color colorOf(const Rgba& value) {
            return newui::Color(std::get<0>(value), std::get<1>(value), std::get<2>(value), std::get<3>(value));
        }

        Rgba rgbaOf(const newui::Color& color) {
            return Rgba(color.r, color.g, color.b, color.a);
        }

        std::string colorModeName(ColorSpace mode) {
            switch (mode) {
                case ColorSpace::CMYK:
                    return "cmyk";
                case ColorSpace::Gray:
                    return "gray";
                case ColorSpace::HSB:
                    return "hsb";
                default:
                    return "rgb";
            }
        }

        ColorSpace colorModeFrom(const std::string& name) {
            if (name == "rgb") {
                return ColorSpace::RGB;
            }
            if (name == "cmyk") {
                return ColorSpace::CMYK;
            }
            throw std::invalid_argument("color_mode is 'rgb' or 'cmyk'");
        }

        LengthUnit lengthUnitFrom(const std::string& name) {
            if (const std::optional<LengthUnit> unit = units::lengthFromName(name)) {
                return *unit;
            }
            throw std::invalid_argument("unit is 'px', 'pt', 'mm', 'cm', 'in', 'pc', 'm', 'ft' or 'dip'");
        }

        AngleUnit angleUnitFrom(const std::string& name) {
            if (const std::optional<AngleUnit> unit = units::angleFromName(name)) {
                return *unit;
            }
            throw std::invalid_argument("angle_unit is 'deg' or 'rad'");
        }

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
                .def("__repr__", [](const Swatch& s) {
                    return "Swatch(" + std::to_string(s.r) + ", " + std::to_string(s.g) + ", " + std::to_string(s.b) + ", " + std::to_string(s.a) + ", '" + s.name + "')";
                });

            py::class_<SnapOptions>(module, "SnapOptions", "Which snaps are on (a copy: assign it back to `doc.snap_options`). `enabled` is the master switch; points (corners, midpoints, centres), edges, crossings, guides, line_up and perspective switch one kind each. All default to True.")
                .def(py::init<>())
                .def_readwrite("enabled", &SnapOptions::enabled)
                .def_readwrite("points", &SnapOptions::points)
                .def_readwrite("edges", &SnapOptions::edges)
                .def_readwrite("crossings", &SnapOptions::crossings)
                .def_readwrite("guides", &SnapOptions::guides)
                .def_readwrite("line_up", &SnapOptions::lineUp)
                .def_readwrite("perspective", &SnapOptions::perspective)
                .def("__repr__", [](const SnapOptions& o) {
                    return std::string("SnapOptions(enabled=") + (o.enabled ? "True" : "False") + ", points=" + (o.points ? "True" : "False") + ", edges=" + (o.edges ? "True" : "False") +
                           ", crossings=" + (o.crossings ? "True" : "False") + ", guides=" + (o.guides ? "True" : "False") + ", line_up=" + (o.lineUp ? "True" : "False") +
                           ", perspective=" + (o.perspective ? "True" : "False") + ")";
                });

            py::class_<Guide>(module, "Guide", "A ruler guide (a copy: edit through the document). `vertical` is True for a line at x = position, False for y = position; position is in points from the page's top left.")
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

        py::object wrapAny(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            SketchDocument& doc = guard->get();
            if (dynamic_cast<ObjectNode*>(&doc.node(ref)) != nullptr) {
                return wrapObject(guard, ref);
            }
            return wrapNode(doc, ref);
        }

        py::object wrapOptional(const std::shared_ptr<DocumentGuard>& guard, const NodeRef& ref) {
            if (!ref.valid() || !guard->get().hasNode(ref)) {
                return py::none();
            }
            return wrapAny(guard, ref);
        }

        py::list nodesOfShapeKeys(const ScriptDocument& d, const std::vector<std::string>& keys) {
            py::list list;
            std::vector<NodeRef> seen;
            for (const std::string& key : keys) {
                const NodeRef ref = d.get().nodeForShapeKey(key);
                if (ref.valid() && std::find(seen.begin(), seen.end(), ref) == seen.end()) {
                    seen.push_back(ref);
                    list.append(wrapAny(d.guard(), ref));
                }
            }
            return list;
        }

        std::string criterionText(const py::handle& value, bool colour) {
            if (value.is_none()) {
                return kNoValue;
            }
            std::string text = py::str(value);
            if (colour) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::toupper(c)); });
            }
            return text;
        }

        std::vector<std::string> keysWhere(const ScriptDocument& d, const py::kwargs& criteria) {
            const jitnodes::GeometryHandle geometry = d.get().artwork();
            if (geometry == nullptr) {
                return {};
            }
            ShapeTable shapes(d.get(), *geometry);
            for (const auto& item : criteria) {
                const std::string name = py::str(item.first);
                ShapeProperty property = ShapeProperty::Tag;
                std::string wanted;
                if (name == "tag") {
                    wanted = criterionText(item.second, false);
                } else if (name == "fill" || name == "stroke") {
                    property = name == "fill" ? ShapeProperty::Fill : ShapeProperty::Stroke;
                    wanted = criterionText(item.second, true);
                } else if (name == "width") {
                    property = ShapeProperty::Width;
                    if (item.second.is_none()) {
                        wanted = kNoValue;
                    } else {
                        char text[32];
                        std::snprintf(text, sizeof(text), "%g px", std::round(py::cast<double>(item.second) * 2.0) / 2.0);
                        wanted = text;
                    }
                } else if (name == "type") {
                    property = ShapeProperty::Type;
                    wanted = criterionText(item.second, false);
                } else if (name == "layer") {
                    property = ShapeProperty::Layer;
                    wanted = criterionText(item.second, false);
                } else {
                    throw std::runtime_error("unknown criterion '" + name + "' (tag, fill, stroke, width, type, layer)");
                }
                shapes = shapes.having(property, wanted);
            }
            return shapes.keys();
        }

        // What is selected in the editor: shared with the canvas, graph view and panels, so a script's change shows there and a user's
        // pick is what the script reads. Changing it is not an undo step.
        class ScriptSelection {
        public:
            ScriptSelection(std::shared_ptr<DocumentGuard> guard, SelectionModel& model) : guard_(std::move(guard)), model_(&model) {}

            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
            SelectionModel& model() const {
                SketchDocument& doc = guard_->get();
                if (model_->document() != &doc) {
                    throw std::runtime_error("the selection no longer belongs to this document");
                }
                return *model_;
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            SelectionModel* model_;
        };

        TransformMode transformModeArg(const std::string& mode) {
            const std::optional<TransformMode> found = transformModeFromName(mode);
            if (!found) {
                throw py::value_error("mode is 'object' or 'local', not '" + mode + "'");
            }
            return *found;
        }

        py::list selectionItems(const ScriptSelection& s) {
            py::list list;
            for (const NodeRef& ref : s.model().items()) {
                list.append(wrapAny(s.guard(), ref));
            }
            return list;
        }

        void bindSelection(py::module_& module) {
            using Role = SelectionModel::Role;
            const auto role = [](Role which) {
                return [which](const ScriptSelection& s) { return wrapOptional(s.guard(), s.model().find(which)); };
            };
            py::class_<DimensionItem>(module, "Dimension", "One measurement of the selection, as the canvas labels it. Values are in points.")
                .def_property_readonly("kind", [](const DimensionItem& i) { return std::string(DimensionEditor::name(i.kind)); },
                                       "'width', 'height', 'radius' (one circle) or 'length' (one other shape).")
                .def_property_readonly("value", [](const DimensionItem& i) { return i.value; })
                .def_property_readonly("anchor", [](const DimensionItem& i) { return std::make_pair(i.anchor.x, i.anchor.y); }, "Where the label sits, in points.")
                .def_property_readonly("editable", [](const DimensionItem& i) { return i.editable; })
                .def("__repr__", [](const DimensionItem& i) { return "Dimension(" + std::string(DimensionEditor::name(i.kind)) + ", " + std::to_string(i.value) + ")"; });
            py::class_<ScriptSelection>(module, "Selection", "What is selected in the editor (layers, groups and graph nodes). Changing it is not an undo step.")
                .def("dimensions", [](const ScriptSelection& s) { return DimensionEditor(s.guard()->get(), s.model()).compute(); },
                     "The measurements of the selection: width and height of its box, a circle's radius, a curve's length (the numbers the canvas labels).")
                .def("pivots", [](const ScriptSelection& s) {
                         py::list result;
                         for (const DimensionEditor::PivotMark& mark : DimensionEditor(s.guard()->get(), s.model()).pivots()) {
                             result.append(py::make_tuple(DimensionEditor::levelName(mark.level), mark.at.x, mark.at.y));
                         }
                         return result;
                     }, "The pivots of the selection the canvas marks, as (level, x, y) tuples in points: level is 'shape' (the shape's own transform) or 'object' "
                        "(its layer or group).")
                .def_property("transform_mode", [](const ScriptSelection& s) { return std::string(transformModeName(s.model().transformMode())); },
                              [](const ScriptSelection& s, const std::string& mode) { s.model().setTransformMode(transformModeArg(mode)); },
                              "What the Select tool's drags, the Transform panel's active page, the dimensions and K change: 'local' (a shape's "
                              "local transform) or 'object' (the shape object's own transform). The editor's, shared with the canvas (` switches it).")
                .def_property_readonly("items", &selectionItems, "The selected objects and nodes, in selection order.")
                .def_property_readonly("primary", [](const ScriptSelection& s) { return wrapOptional(s.guard(), s.model().primary()); },
                                       "The one the panels show, or None.")
                .def("__len__", [](const ScriptSelection& s) { return s.model().items().size(); })
                .def("__iter__", [](const ScriptSelection& s) { return py::iter(selectionItems(s)); })
                .def("__contains__", [](const ScriptSelection& s, const py::object& node) { return s.model().contains(refOf(s.guard()->get(), node)); })
                .def("set", [](const ScriptSelection& s, const py::object& node) { return s.model().set(refOf(s.guard()->get(), node)); },
                     "Selects just this one.")
                .def("add", [](const ScriptSelection& s, const py::object& node) { return s.model().add(refOf(s.guard()->get(), node)); })
                .def("remove", [](const ScriptSelection& s, const py::object& node) { return s.model().remove(refOf(s.guard()->get(), node)); })
                .def("toggle", [](const ScriptSelection& s, const py::object& node) { return s.model().toggle(refOf(s.guard()->get(), node)); })
                .def("replace", [](const ScriptSelection& s, const py::sequence& nodes) { return s.model().replace(refsOf(s.guard()->get(), nodes)); },
                     "Selects exactly these; the last becomes the primary.")
                .def("clear", [](const ScriptSelection& s) {
                    const bool changed = !s.model().empty();
                    s.model().clear();
                    return changed;
                })
                .def("step_up", [](const ScriptSelection& s) { return s.model().stepUp(); },
                     "Selects the group or layer around the primary; False at the top level.")
                .def_property_readonly("isolation", [](const ScriptSelection& s) { return wrapOptional(s.guard(), s.model().isolation()); },
                                       "The group being edited (the canvas dims the rest), or None at the top level.")
                .def("enter_group", [](const ScriptSelection& s, const py::object& group) { return s.model().enterGroup(refOf(s.guard()->get(), group)); },
                     "Edits inside this group, as a double-click on the canvas does; False for a layer or a non-group.")
                .def("exit_group", [](const ScriptSelection& s) { return s.model().exitGroup(); },
                     "Goes up one level and selects the group that was left; False at the top level.")
                .def_property_readonly("isolation_path", [](const ScriptSelection& s) {
                    py::list path;
                    for (const NodeRef& ref : s.model().isolationPath()) {
                        path.append(wrapOptional(s.guard(), ref));
                    }
                    return path;
                }, "The layer and groups around the isolated group, outermost first, ending with it; [] at the top level.")
                .def("exit_to", [](const ScriptSelection& s, const py::object& level) {
                    return s.model().exitTo(level.is_none() ? NodeRef() : refOf(s.guard()->get(), level));
                }, py::arg("level") = py::none(),
                   "Goes up to a level of isolation_path (a layer or None: the top level) and selects the group that was left; False when "
                   "it is not above the isolated group.")
                .def("reveal", [](const ScriptSelection& s, const py::object& node) { return s.model().reveal(refOf(s.guard()->get(), node)); },
                     "Selects the node and edits inside the group around it (the top level when it sits in a layer), so it can be picked on the canvas.")
                .def_property("active_layer", [](const ScriptSelection& s) { return wrapOptional(s.guard(), s.model().activeLayer()); },
                              [](const ScriptSelection& s, const py::object& layer) {
                                  if (!s.model().setActiveLayer(refOf(s.guard()->get(), layer)) && s.model().activeLayer() != refOf(s.guard()->get(), layer)) {
                                      throw py::value_error("only a layer can be the active layer");
                                  }
                              },
                              "The layer new shapes go into (the Outline panel shows it amber), or None. Selecting something makes its layer active.")
                .def_property_readonly("object", role(Role::Object), "The layer or group the primary belongs to, or None.")
                .def_property_readonly("layer", role(Role::Layer))
                .def_property_readonly("fill", role(Role::Fill))
                .def_property_readonly("stroke", role(Role::Stroke))
                .def_property_readonly("shape", role(Role::Shape))
                .def("__repr__", [](const ScriptSelection& s) { return "Selection(" + std::to_string(s.model().items().size()) + " selected)"; });
        }

        NodeRef pathNodeFor(SketchDocument& document, const py::object& node) {
            const NodeRef ref = refOf(document, node);
            const NodeRef path = document.pathNodeOf(ref);
            if (!path.valid()) {
                const NodeRef generator = document.shapeGenerator(ref);
                if (generator.valid()) {
                    throw std::runtime_error("the shape is a live " + document.node(generator).typeName() +
                                             " generator; doc.to_path(shape) makes it a path whose points can be edited");
                }
                throw std::runtime_error("the node has no path (points node) upstream");
            }
            return path;
        }

        // The primitive of a path, or the one a generator shape makes now.
        jitnodes::Primitive outlinePrimitive(SketchDocument& document, const py::object& node) {
            const NodeRef ref = refOf(document, node);
            const NodeRef generator = document.shapeGenerator(ref);
            if (generator.valid() && !document.pathNodeOf(ref).valid()) {
                const jitnodes::GeometryHandle made = document.cook(generator);
                if (made && made->primitiveCount() > 0) {
                    return made->primitives().front();
                }
            }
            const NodeRef path = pathNodeFor(document, node);
            jitnodes::Primitive prim;
            prim.closed = document.pathClosed(path);
            prim.kind = document.pathCubic(path) ? jitnodes::PrimKind::cubic : jitnodes::PrimKind::polyline;
            return prim;
        }

        std::size_t pointIndex(std::size_t size, long index) {
            const long at = index < 0 ? index + long(size) : index;
            if (at < 0 || at >= long(size)) {
                throw std::out_of_range("point index out of range");
            }
            return std::size_t(at);
        }

        using OptionalRgba = std::optional<Rgba>;

        // Colour given: visible with those channels; None: hidden (the node stays, so a later colour needs no new node).
        std::map<std::string, float> lookValues(const OptionalRgba& color) {
            if (!color) {
                return {{"visible", 0.0f}};
            }
            return {{"visible", 1.0f}, {"r", std::get<0>(*color)}, {"g", std::get<1>(*color)}, {"b", std::get<2>(*color)}, {"alpha", std::get<3>(*color)}};
        }

        ShapePart scrubPartOf(const std::string& part) {
            if (part == "outline") {
                return ShapePart::Outline;
            }
            if (part == "fill") {
                return ShapePart::Fill;
            }
            throw py::value_error("part must be 'outline' or 'fill', not '" + part + "'");
        }

        py::object lookColor(SketchDocument& document, const py::object& node, SketchDocument::LookKind kind) {
            const auto look = document.shapeLook(refOf(document, node), kind);
            if (!look || look->at("visible") == 0.0f) {
                return py::none();
            }
            return py::cast(Rgba(look->at("r"), look->at("g"), look->at("b"), look->at("alpha")));
        }
        using PointList = std::vector<std::pair<float, float>>;

        std::vector<SketchDocument::PathPoint> pathPointsOf(const PointList& points) {
            std::vector<SketchDocument::PathPoint> result;
            result.reserve(points.size());
            for (const auto& point : points) {
                SketchDocument::PathPoint p;
                p.x = point.first;
                p.y = point.second;
                result.push_back(p);
            }
            return result;
        }

        PointList pointListOf(const std::vector<SketchDocument::PathPoint>& points) {
            PointList result;
            result.reserve(points.size());
            for (const SketchDocument::PathPoint& p : points) {
                result.emplace_back(p.x, p.y);
            }
            return result;
        }

        // curvy.input.Stroke: the samples of one pen or mouse stroke, a plain copy that touches no document. `processed` is the geometry an
        // input asset made from it (null before curvy.input.process): its attributes may differ from the samples' (an asset adds, drops
        // and reshapes them).
        struct ScriptStroke {
            StrokeData data;
            jitnodes::GeometryHandle processed;

            jitnodes::GeometryHandle geometry() const {
                return processed ? processed : InputAttributePipeline::standard().build(data);
            }
        };

        // What add_stroke draws: the raw samples with the standard attributes (an asset then processes them in the graph), or, with no asset, the
        // processed geometry when there is one.
        jitnodes::GeometryHandle strokeForDocument(const ScriptStroke& stroke, bool withAsset) {
            jitnodes::GeometryHandle geometry = !withAsset && stroke.processed ? stroke.processed : InputAttributePipeline::standard().build(stroke.data);
            if (!geometry || geometry->pointCount() < 2) {
                throw std::invalid_argument("a stroke needs at least two samples");
            }
            return geometry;
        }

        SketchDocument::PathLook lookOf(const OptionalRgba& fill, const OptionalRgba& stroke, float strokeWidth) {
            SketchDocument::PathLook look;
            look.hasFill = fill.has_value();
            if (fill) {
                look.fill = colorOf(*fill);
            }
            look.hasStroke = stroke.has_value();
            if (stroke) {
                look.stroke = colorOf(*stroke);
            }
            look.strokeWidth = strokeWidth;
            return look;
        }

        std::vector<NodeRef> itemRefs(SketchDocument& doc, const py::iterable& items) {
            std::vector<NodeRef> refs;
            for (const py::handle item : items) {
                refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
            }
            return refs;
        }

        jitnodes::Matrix2D matrixFrom(const py::sequence& values) {
            if (py::len(values) != 6) {
                throw py::value_error("a matrix is six numbers (a, b, c, d, e, f)");
            }
            return jitnodes::Matrix2D{values[0].cast<double>(), values[1].cast<double>(), values[2].cast<double>(),
                                      values[3].cast<double>(), values[4].cast<double>(), values[5].cast<double>()};
        }

        jitnodes::Matrix2D aroundPoint(const jitnodes::Matrix2D& m, const BLPoint& at) {
            return jitnodes::Matrix2D::translation(-at.x, -at.y).then(m).then(jitnodes::Matrix2D::translation(at.x, at.y));
        }

        // `about` as (x, y), or the centre of the items' box when it is None.
        BLPoint aboutPoint(const ScriptDocument& d, const py::iterable& items, const py::object& about) {
            if (!about.is_none()) {
                const py::sequence point = about.cast<py::sequence>();
                if (py::len(point) != 2) {
                    throw py::value_error("about is a point (x, y)");
                }
                return BLPoint(point[0].cast<double>(), point[1].cast<double>());
            }
            double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
            if (!d.get().itemsBox(itemRefs(d.get(), items), x0, y0, x1, y1)) {
                throw std::runtime_error("the items draw nothing, so they have no centre: give `about`");
            }
            return BLPoint((x0 + x1) / 2.0, (y0 + y1) / 2.0);
        }

        py::tuple transformItemsBy(const ScriptDocument& d, const py::iterable& items, const jitnodes::Matrix2D& m, const std::string& description,
                                   const std::string& mode) {
            SketchDocument& doc = d.get();
            const SketchDocument::TransformResult result = doc.transformItems(itemRefs(doc, items), m, description, transformModeArg(mode));
            return py::make_tuple(result.changed, result.skipped);
        }

        // A generator shape on top of `o` (SketchDocument::addShape); returns the last node of its chain.
        py::object addShapeTo(const ScriptObject& o, const std::string& type, const std::map<std::string, float>& params, const OptionalRgba& fill,
                              const OptionalRgba& stroke, float strokeWidth, const std::string& name) {
            return wrapNode(o.document(), o.document().addShape(o.ref(), type, params, lookOf(fill, stroke, strokeWidth), name));
        }

        void bindObject(py::module_& module) {
            py::class_<ScriptObject>(module, "Object", "A layer, a group or a shape object (is_shape). Edits are undo steps of the document.")
                .def_property("name", [](const ScriptObject& o) { return o.node().name(); },
                              [](const ScriptObject& o, const std::string& name) { o.document().renameGraphNode(o.ref(), name); },
                              "The node name: an identifier, unique among its siblings, what expressions use.")
                .def_property("label", [](const ScriptObject& o) { return objectLabel(o.node()); },
                              [](const ScriptObject& o, const std::string& label) {
                                  try {
                                      o.document().renameObject(o.ref(), label);
                                  } catch (const std::runtime_error& error) {
                                      throw py::value_error(error.what());
                                  }
                              },
                              "What the Outline, the graph view and the timeline show ('Rectangle 1'); the name when it has none of its own. "
                              "Setting it renames the object as the Outline does: the name becomes the label made into an identifier, made unique, "
                              "and expressions follow. One undo step.")
                .def_property_readonly("id", [](const ScriptObject& o) { return o.ref().id; })
                .def_property("opacity", [](const ScriptObject& o) { return o.node().getFloat("opacity"); },
                              [](const ScriptObject& o, float opacity) { o.document().setGraphParam(o.ref(), "opacity", std::clamp(opacity, 0.0f, 1.0f)); },
                              "0 to 1; the object's shapes fade together.")
                .def_property("blend", [](const ScriptObject& o) {
                                  const auto& names = blendmodes::names();
                                  const long index = std::lround(o.node().getFloat("blend"));
                                  return names[std::size_t(std::clamp<long>(index, 0, long(names.size()) - 1))];
                              },
                              [](const ScriptObject& o, const std::string& name) {
                                  const auto& names = blendmodes::names();
                                  const auto found = std::find_if(names.begin(), names.end(), [&](const std::string& candidate) {
                                      return candidate.size() == name.size() &&
                                             std::equal(candidate.begin(), candidate.end(), name.begin(), [](char a, char b) { return std::tolower(a) == std::tolower(b); });
                                  });
                                  if (found == names.end()) {
                                      throw py::value_error("unknown blend mode '" + name + "'; see curvy.blend_modes()");
                                  }
                                  o.document().setGraphParam(o.ref(), "blend", float(found - names.begin()));
                              },
                              "The blend mode's name, one of curvy.blend_modes() (case does not matter).")
                .def_property_readonly("is_layer", [](const ScriptObject& o) {
                    const auto& tags = o.node().tags();
                    return std::find(tags.begin(), tags.end(), std::string(layerTag)) != tags.end();
                })
                .def_property_readonly("is_shape", [](const ScriptObject& o) { return o.node().hasTag(shapeTag); },
                                       "A shape object: one shape's chain (its generator, local transform and looks) inside an object of its own.")
                .def_property_readonly("network", [](const ScriptObject& o) {
                    SketchDocument& doc = o.document();
                    (void)o.node();
                    return jitnodes::python::wrapNetwork(doc.networkOf(doc.scopeOfSubnet(o.ref())));
                }, "The graph inside the object, as a jitnodes network.")
                .def_property_readonly("node", [](const ScriptObject& o) {
                    SketchDocument& doc = o.document();
                    (void)o.node();
                    return jitnodes::python::wrapNetwork(doc.networkOf(o.ref().scope)).attr("node")(o.ref().id);
                }, "The object's own node in the graph around it, as a jitnodes node; its transform is its parameters tx ty rot sx sy skew px py.")
                .def_property_readonly("groups", [](const ScriptObject& o) {
                    return wrapObjects(o.guard(), o.document().childrenOf(o.ref()));
                }, "The groups directly inside, bottom first.")
                .def_property_readonly("items", [](const ScriptObject& o) {
                    py::list result;
                    for (const NodeRef& item : o.document().itemsOf(o.ref())) {
                        if (dynamic_cast<const ObjectNode*>(&o.document().node(item)) != nullptr) {
                            result.append(wrapObject(o.guard(), item));
                        } else {
                            result.append(wrapNode(o.document(), item));
                        }
                    }
                    return result;
                }, "Everything directly inside, bottom first, as Object: groups and shape objects (a hand-built bare chain is its last node).")
                .def_property("visible", [](const ScriptObject& o) { return o.document().objectVisible(o.ref()); },
                              [](const ScriptObject& o, bool visible) { o.document().setObjectVisible(o.ref(), visible); },
                              "False hides it (the object is bypassed, so nothing in it is drawn or picked); setting it is one undo step.")
                .def_property("locked", [](const ScriptObject& o) { return o.document().objectLocked(o.ref()); },
                              [](const ScriptObject& o, bool locked) { o.document().setObjectLocked(o.ref(), locked); },
                              "True keeps a click or a marquee on the canvas from picking its shapes; setting it is one undo step.")
                .def("add_group", [](const ScriptObject& o, const std::string& name) {
                         return wrapObject(o.guard(), o.document().addGroup(o.ref(), name));
                     }, py::arg("name") = "")
                .def("add_circle", [](const ScriptObject& o, float cx, float cy, float radius, const Rgba& fill) {
                         return wrapNode(o.document(), o.document().addCircle(o.ref(), cx, cy, radius, colorOf(fill)));
                     }, py::arg("cx"), py::arg("cy"), py::arg("radius"), py::arg("fill") = Rgba(0.0f, 0.0f, 0.0f, 1.0f),
                     "Adds a filled circle on top and returns its fill node.")
                .def("add_path", [](const ScriptObject& o, const PointList& points, bool closed, bool curve, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, const std::string& name) {
                         return wrapNode(o.document(), o.document().addPath(o.ref(), pathPointsOf(points), closed, curve, lookOf(fill, stroke, strokeWidth), name));
                     }, py::arg("points"), py::arg("closed") = false, py::arg("curve") = false, py::arg("fill") = py::none(),
                     py::arg("stroke") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a path through (x, y) points on top and returns the last node of its chain (stroke, else fill, else the points node). "
                     "With curve=True the points are Bezier control points in SVG order: anchor, out handle, in handle, anchor ... "
                     "(3n+1 points open, 3n closed). fill and stroke are (r, g, b, a) or None.")
                .def("add_stroke", [](const ScriptObject& o, const ScriptStroke& stroke, const std::string& asset, float width, const Rgba& fill, const std::string& name) {
                         if (!asset.empty() && !jitnodes::NodeRegistry::instance().has(asset)) {
                             throw std::invalid_argument("the input asset '" + asset + "' is not installed");
                         }
                         SketchDocument::PathLook look;
                         look.hasFill = true;
                         look.fill = colorOf(fill);
                         look.hasStroke = false;
                         look.calligraphy = true;
                         look.nibWidth = width;
                         look.nibAngle = 0.0f;
                         look.nibRoundness = 100.0f;
                         look.inputAsset = asset;
                         return wrapNode(o.document(), o.document().addStroke(o.ref(), strokeForDocument(stroke, !asset.empty()), look, name));
                     }, py::arg("stroke"), py::arg("asset") = "", py::arg("width") = 2.0f, py::arg("fill") = Rgba(0.0f, 0.0f, 0.0f, 1.0f), py::arg("name") = "",
                     "Adds a curvy.input.Stroke as a path drawn by a round nib whose width follows the stroke's `w` attribute, and returns the last node of its chain. "
                     "With `asset` (an input asset's node type, see curvy.input.assets()) the raw samples go through an instance of it in the graph; "
                     "with none, a stroke that went through curvy.input.process is added as it came out. ValueError for fewer than two samples or an asset that is not installed.")
                .def("add_line", [](const ScriptObject& o, float x1, float y1, float x2, float y2, const OptionalRgba& stroke, float strokeWidth,
                                    const std::string& name) {
                         return addShapeTo(o, "line", {{"x1", x1}, {"y1", y1}, {"x2", x2}, {"y2", y2}}, std::nullopt, stroke, strokeWidth, name);
                     }, py::arg("x1"), py::arg("y1"), py::arg("x2"), py::arg("y2"), py::arg("stroke") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)),
                     py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a straight line from (x1, y1) to (x2, y2) as a `line` generator (its ends stay editable values; its `count` puts more points "
                     "along it), stroked, never filled. doc.to_path makes its points editable. Returns the last node of its chain.")
                .def("add_rect", [](const ScriptObject& o, float x, float y, float width, float height, float radius, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, float rotation, const std::string& name) {
                         return addShapeTo(o, "rect", {{"x", x}, {"y", y}, {"width", width}, {"height", height}, {"radius", radius}, {"rotation", rotation}},
                                           fill, stroke, strokeWidth, name);
                     }, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("radius") = 0.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("rotation") = 0.0f, py::arg("name") = "",
                     "Adds a rectangle as a `rect` generator (its values stay editable): x, y its top-left corner, corner radius (clamped to half the "
                     "shorter side), rotation in degrees about its centre. Returns the last node of its chain.")
                .def("add_ellipse", [](const ScriptObject& o, float cx, float cy, float rx, float ry, const OptionalRgba& fill,
                                       const OptionalRgba& stroke, float strokeWidth, float rotation, const std::string& name) {
                         return addShapeTo(o, "ellipse", {{"cx", cx}, {"cy", cy}, {"rx", rx}, {"ry", ry}, {"rotation", rotation}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("rx"), py::arg("ry"),
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("rotation") = 0.0f, py::arg("name") = "", "Adds an ellipse as an `ellipse` generator (four cubic arcs). Returns the last node of its chain.")
                .def("add_polygon", [](const ScriptObject& o, float cx, float cy, float radius, int sides, float rotation, const OptionalRgba& fill,
                                       const OptionalRgba& stroke, float strokeWidth, float cornerRadius, const std::string& name) {
                         if (sides < 3 || sides > 64) {
                             throw std::invalid_argument("a polygon has 3 to 64 sides");
                         }
                         return addShapeTo(o, "polygon", {{"cx", cx}, {"cy", cy}, {"radius", radius}, {"sides", float(sides)}, {"rotation", rotation + 90.0f},
                                                          {"cornerRadius", cornerRadius}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("radius"), py::arg("sides"), py::arg("rotation") = -90.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("corner_radius") = 0.0f, py::arg("name") = "",
                     "Adds a regular polygon as a `polygon` generator; rotation is the first vertex's angle in degrees (-90 is straight up; the "
                     "generator's own `rotation` is this plus 90).")
                .def("add_star", [](const ScriptObject& o, float cx, float cy, float outer, float inner, int points, float rotation, const OptionalRgba& fill,
                                    const OptionalRgba& stroke, float strokeWidth, float cornerRadius, const std::string& name) {
                         if (points < 3 || points > 64 || inner <= 0.0f) {
                             throw std::invalid_argument("a star needs 3 to 64 points and an inner radius above 0");
                         }
                         return addShapeTo(o, "star", {{"cx", cx}, {"cy", cy}, {"outer", outer}, {"inner", inner}, {"points", float(points)},
                                                       {"rotation", rotation + 90.0f}, {"cornerRadius", cornerRadius}}, fill, stroke, strokeWidth, name);
                     }, py::arg("cx"), py::arg("cy"), py::arg("outer"), py::arg("inner"), py::arg("points") = 5, py::arg("rotation") = -90.0f,
                     py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(), py::arg("stroke_width") = 1.0f,
                     py::arg("corner_radius") = 0.0f, py::arg("name") = "",
                     "Adds a star as a `star` generator; rotation is the first tip's angle in degrees (-90 is straight up).")
                .def("add_shape", [](const ScriptObject& o, const std::string& type, const OptionalRgba& fill, const OptionalRgba& stroke, float strokeWidth,
                                     const std::string& name, const py::kwargs& values) {
                         std::map<std::string, float> params;
                         for (const auto& entry : values) {
                             params[entry.first.cast<std::string>()] = entry.second.cast<float>();
                         }
                         return addShapeTo(o, type, params, fill, stroke, strokeWidth, name);
                     }, py::arg("type"), py::arg("fill") = OptionalRgba(Rgba(0.0f, 0.0f, 0.0f, 1.0f)), py::arg("stroke") = py::none(),
                     py::arg("stroke_width") = 1.0f, py::arg("name") = "",
                     "Adds a generator shape of curvy.shape_types() with its parameters as keywords, e.g. add_shape('star', cx=50, cy=50, points=7). "
                     "One undo step; returns the last node of its chain. RuntimeError for another type or an unknown parameter.")
                .def_property_readonly("transform", [](const ScriptObject& o) { return o.document().objectTransform(o.ref()); },
                                       "The object's transform as a dict: tx ty rot sx sy skew px py (degrees; pivot in the object's space).")
                .def("set_transform", [](const ScriptObject& o, const py::kwargs& values) {
                         std::map<std::string, float> changes;
                         for (const auto& entry : values) {
                             changes[entry.first.cast<std::string>()] = entry.second.cast<float>();
                         }
                         o.document().setObjectTransform(o.ref(), changes);
                     }, "Sets the named transform parameters, e.g. set_transform(tx=10, rot=45); the others keep their values. One undo step.")
                .def("translate", [](const ScriptObject& o, float dx, float dy) {
                         auto t = o.document().objectTransform(o.ref());
                         o.document().setObjectTransform(o.ref(), {{"tx", t["tx"] + dx}, {"ty", t["ty"] + dy}});
                     }, py::arg("dx"), py::arg("dy"), "Moves the whole object by (dx, dy) on top of its current transform.")
                .def("rotate", [](const ScriptObject& o, float degrees, const std::optional<float>& pivotX, const std::optional<float>& pivotY) {
                         auto t = o.document().objectTransform(o.ref());
                         std::map<std::string, float> changes{{"rot", t["rot"] + degrees}};
                         if (pivotX) {
                             changes["px"] = *pivotX;
                         }
                         if (pivotY) {
                             changes["py"] = *pivotY;
                         }
                         o.document().setObjectTransform(o.ref(), changes);
                     }, py::arg("degrees"), py::arg("px") = py::none(), py::arg("py") = py::none(),
                     "Adds to the rotation. px, py move the pivot (object space), which also moves the result if the object already has a transform.")
                .def("scale", [](const ScriptObject& o, float sx, const std::optional<float>& sy) {
                         auto t = o.document().objectTransform(o.ref());
                         o.document().setObjectTransform(o.ref(), {{"sx", t["sx"] * sx}, {"sy", t["sy"] * sy.value_or(sx)}});
                     }, py::arg("sx"), py::arg("sy") = py::none(), "Multiplies the scale (sy defaults to sx).")
                .def("reset_transform", [](const ScriptObject& o) {
                    o.document().setObjectTransform(o.ref(), {{"tx", 0.0f}, {"ty", 0.0f}, {"rot", 0.0f}, {"sx", 1.0f}, {"sy", 1.0f}, {"skew", 0.0f}, {"px", 0.0f}, {"py", 0.0f}});
                })
                .def("reorder_groups", [](const ScriptObject& o, const py::sequence& order) {
                    o.document().reorderChildren(o.ref(), refsOf(o.document(), order));
                })
                .def("move_to", [](const ScriptObject& o, const py::object& parent, std::size_t index) {
                         return wrapObject(o.guard(), o.document().moveGroup(o.ref(), refOf(o.document(), parent), index));
                     }, py::arg("parent"), py::arg("index") = std::size_t(-1),
                     "Moves a group under another layer or group; the object gets a new id, so keep the returned one.")
                .def("group", [](const ScriptObject& o) { return wrapObject(o.guard(), o.document().groupNode(o.ref())); })
                .def("ungroup", [](const ScriptObject& o) {
                         SketchDocument& doc = o.document();
                         py::list released;
                         for (const NodeRef& item : doc.ungroup(o.ref())) {
                             if (dynamic_cast<const ObjectNode*>(&doc.node(item)) != nullptr) {
                                 released.append(wrapObject(o.guard(), item));
                             } else {
                                 released.append(wrapNode(doc, item));
                             }
                         }
                         return released;
                     },
                     "The group gives way to its items, which keep what they draw (its transform goes into their offsets, an animated one "
                     "rewrites their values). One undo step. Returns the items (an Object for a shape object or group, a bare chain's last node), bottom first. "
                     "RuntimeError with the reason when it cannot (an expression would break, an item cannot keep its place).")
                .def("remove", [](const ScriptObject& o) { o.document().removeGraphNode(o.ref()); })
                .def("__eq__", [](const ScriptObject& a, const ScriptObject& b) { return a.ref() == b.ref(); })
                .def("__repr__", [](const ScriptObject& o) {
                    SketchDocument& doc = o.guard()->get();
                    return !o.stale() && doc.hasNode(o.ref()) ? "Object('" + doc.node(o.ref()).name() + "')" : std::string("Object(<gone>)");
                });
        }

        // `with doc.transaction(name):` - an all-or-nothing block inside a script. Leaving it normally keeps its edits (as one step of the
        // script's own); leaving it with an exception takes them all back, and the exception goes on.
        class ScriptBlock {
        public:
            ScriptBlock(std::shared_ptr<DocumentGuard> guard, std::string name) : guard_(std::move(guard)), name_(std::move(name)) {}

            void enter() {
                if (entered_) {
                    throw std::runtime_error("this transaction block is already open");
                }
                mark_ = guard_->get().undoStack().depth();
                entered_ = true;
            }

            void leave(bool failed) {
                if (!entered_) {
                    return;
                }
                entered_ = false;
                // A closed document has nothing left to undo or merge.
                SketchDocument& document = guard_->get();
                if (failed) {
                    document.undoStack().rollbackTo(mark_);
                } else {
                    document.undoStack().mergeSince(mark_, name_);
                }
            }

        private:
            std::shared_ptr<DocumentGuard> guard_;
            std::string name_;
            std::size_t mark_ = 0;
            bool entered_ = false;
        };

        void bindDocument(py::module_& module) {
            py::class_<ScriptBlock>(module, "Transaction", "Returned by Document.transaction(); use it in a with statement.")
                .def("__enter__", [](py::object self) {
                    self.cast<ScriptBlock&>().enter();
                    return self;
                })
                .def("__exit__", [](ScriptBlock& block, const py::object& type, const py::object&, const py::object&) {
                    try {
                        block.leave(!type.is_none());
                    } catch (const std::runtime_error&) {
                        // The document closed inside the block: the block's own error (if any) matters more than this one.
                        if (type.is_none()) {
                            throw;
                        }
                    }
                    return false;
                });

            py::class_<ScriptAssets>(module, "Assets", "doc.assets: update_instances and unlock as undo steps of the document.")
                .def("update_instances", &ScriptAssets::updateInstances, py::arg("name") = py::none(),
                     "Rebuilds the instances built from an older version of their asset (all assets, or one); returns how many. One undo step.")
                .def("unlock", &ScriptAssets::unlock, py::arg("node"),
                     "Turns an asset instance back into an ordinary subnet with a copy of the contents; returns the node. One undo step.")
                .def("publish_input", &ScriptAssets::publishInput, py::arg("node"), py::arg("name") = "",
                     "Publishes a subnet as an input asset (the node's name when `name` is empty): writes it into the library folder and installs it, "
                     "so curvy.input.process() and Object.add_stroke() can name it. Returns the asset's name; the version goes up when it was published before. "
                     "ValueError for a node that is not a subnet, an invalid name or an asset without an input. Does not change the document.")
                .def("revert_input", &ScriptAssets::revertInput, py::arg("node"), py::arg("name"),
                     "Puts the installed input asset `name` back into the subnet, dropping what was changed. One undo step.")
                .def("stroke_asset", &ScriptAssets::strokeAsset, py::arg("node"),
                     "The input asset a stroke's chain uses (give it the last node add_stroke returned), or '' when it has none. "
                     "update_instances(name) then rebuilds the strokes made with an older version of it.");

            py::class_<ScriptDocument>(module, "Document","The open document. A whole script run is one undo step.")
                .def("transaction", [](const ScriptDocument& d, const std::string& name) { return ScriptBlock(d.guard(), name); },
                     py::arg("name") = "Script step",
                     "Use as `with doc.transaction('name'):`. If the block raises, everything it changed is undone and the error continues.")
                .def_property("name", [](const ScriptDocument& d) { return d.get().name(); },
                              [](const ScriptDocument& d, const std::string& name) { d.get().setName(name); })
                .def_property_readonly("page_width", [](const ScriptDocument& d) { return d.get().pageWidth(); })
                .def_property_readonly("page_height", [](const ScriptDocument& d) { return d.get().pageHeight(); })
                .def_property("ppi", [](const ScriptDocument& d) { return d.get().ppi(); },
                              [](const ScriptDocument& d, float ppi) { d.get().setPpi(ppi); })
                .def_property("unit", [](const ScriptDocument& d) { return std::string(units::name(d.get().units().length)); },
                              [](const ScriptDocument& d, const std::string& unit) {
                                  d.get().setUnits(DocumentUnits{lengthUnitFrom(unit), d.get().units().angle});
                              },
                              "The unit the document is worked in ('px', 'mm', 'in', ...), saved with the file. Geometry and every script number stay in points; "
                              "this only changes how the app shows numbers. Not undoable.")
                .def_property("angle_unit", [](const ScriptDocument& d) { return std::string(units::name(d.get().units().angle)); },
                              [](const ScriptDocument& d, const std::string& unit) {
                                  d.get().setUnits(DocumentUnits{d.get().units().length, angleUnitFrom(unit)});
                              }, "'deg' or 'rad'; shown angles only, stored angles stay in degrees.")
                .def_property("page_color", [](const ScriptDocument& d) { return rgbaOf(d.get().pageColor()); },
                              [](const ScriptDocument& d, const Rgba& color) { d.get().setPageColor(colorOf(color)); },
                              "(r, g, b, a) in 0..1; alpha 0 is a transparent page.")
                .def_property("color_mode", [](const ScriptDocument& d) { return colorModeName(d.get().colorMode()); },
                              [](const ScriptDocument& d, const std::string& mode) { d.get().setColorMode(colorModeFrom(mode)); })
                .def_property("proxy_renderer", [](const ScriptDocument& d) { return d.get().rendererIsProxy(); },
                              [](const ScriptDocument& d, bool proxy) { d.get().setRendererProxy(proxy); },
                              "True while the document's render node is the outline-only Proxy Renderer, False for the full Render node (also when there is no "
                              "render node). Setting it swaps the node (one undo step) and raises RuntimeError when the document has no render node.")
                .def("set_page_size", [](const ScriptDocument& d, float width, float height) { d.get().setPageSize(width, height); })
                .def("new_blank", [](const ScriptDocument& d, const std::string& name, float width, float height, float ppi) {
                         HistoryChange change(*d.guard());
                         d.get().newBlank(name, width, height, ppi);
                     }, py::arg("name"), py::arg("width"), py::arg("height"), py::arg("ppi") = 72.0f,
                     "Replaces everything with an empty document. Not undoable; objects and nodes from before are gone.")
                .def_property_readonly("path", [](const ScriptDocument& d) -> py::object {
                    return d.get().hasFilePath() ? py::cast(d.get().filePath()) : py::none();
                }, "The .curvy file the document was opened from or last saved to, or None when it has none yet.")
                .def_property_readonly("is_modified", [](const ScriptDocument& d) { return d.get().isModified(); },
                                       "True when the document changed since it was opened or saved (this script's own edits count).")
                .def("save", [](const ScriptDocument& d, const std::optional<std::string>& path) {
                         SketchDocument& doc = d.get();
                         const std::string target = path ? *path : doc.filePath();
                         if (target.empty()) {
                             throw std::runtime_error("the document has no file yet: pass a path to save()");
                         }
                         doc.setSnapshot(encodePng(renderPageSnapshot(doc)));
                         if (!doc.save(target)) {
                             throw std::runtime_error(fileFailure("save", target, doc));
                         }
                         notifyFileHook(false);
                         return target;
                     }, py::arg("path") = py::none(),
                     "Saves the document as a .curvy file and returns the path. Without a path it saves to doc.path; with one it is Save As, and the "
                     "document belongs to that file from then on. Not an undo step. Raises RuntimeError when it cannot write.")
                .def("open", [](const ScriptDocument& d, const std::string& path, bool discardChanges) {
                         SketchDocument& doc = d.get();
                         if (doc.isModified() && !discardChanges) {
                             throw std::runtime_error("the document has unsaved changes: save it first, or pass discard_changes=True");
                         }
                         {
                             HistoryChange change(*d.guard());
                             if (!doc.load(path)) {
                                 throw std::runtime_error(fileFailure("open", path, doc));
                             }
                         }
                         notifyFileHook(true);
                     }, py::arg("path"), py::arg("discard_changes") = false,
                     "Replaces the document with a .curvy file. Refuses while the document has unsaved changes unless discard_changes=True. Not "
                     "undoable; objects and nodes from before are gone, and a file that cannot be read leaves the document as it was.")

                .def_property_readonly("layers", [](const ScriptDocument& d) { return wrapObjects(d.guard(), d.get().childrenOf()); },
                                       "The layers, bottom first.")
                .def("add_layer", [](const ScriptDocument& d, const std::string& name) { return wrapObject(d.guard(), d.get().addLayer(name)); },
                     py::arg("name") = "")
                .def("reorder_layers", [](const ScriptDocument& d, const py::sequence& order) { d.get().reorderLayers(refsOf(d.get(), order)); })

                .def("add_node", [](const ScriptDocument& d, const std::string& type, const std::string& name, const py::object& parent) {
                         SketchDocument& doc = d.get();
                         return wrapNode(doc, doc.addGraphNode(type, name, scopeFor(doc, parent)));
                     }, py::arg("type"), py::arg("name") = "", py::arg("parent") = py::none(),
                     "Adds a node to the document's graph, or inside `parent` (a layer, group or shape object).")
                .def("item_of", [](const ScriptDocument& d, const py::object& node) {
                         SketchDocument& doc = d.get();
                         return wrapOptional(d.guard(), doc.itemOf(refOf(doc, node)));
                     }, py::arg("node"),
                     "The item a node stands for: its shape object (an Object) for any node of a shape's chain, the layer or group "
                     "itself, a hand-built bare chain's last node; None for anything else.")
                .def("transform_target", [](const ScriptDocument& d, const py::object& node, const std::string& mode) {
                         SketchDocument& doc = d.get();
                         const TransformTarget target = resolveTransformTarget(doc, refOf(doc, node), transformModeArg(mode));
                         static const char* const kinds[] = {"object", "local", "make_local", "refused"};
                         py::dict result;
                         result["kind"] = kinds[int(target.kind)];
                         result["node"] = wrapOptional(d.guard(), target.transform);
                         result["after"] = wrapOptional(d.guard(), target.after);
                         result["before"] = wrapOptional(d.guard(), target.before);
                         result["message"] = target.message;
                         return result;
                     }, py::arg("node"), py::arg("mode") = "local",
                     "What a move, scale or rotate of `node` changes (reads only): a dict with kind ('object': node is the subnet whose own "
                     "transform it is; 'local': node is the transform node; 'make_local': none yet, one would go on the wire from `after` to "
                     "`before`, None: after the display node; 'refused'), and message (why it was refused, or what is changed instead).")
                .def_property_readonly("assets", [](const ScriptDocument& d) { return ScriptAssets(d.guard()); },
                                       "Asset operations that rewrite nodes (update_instances, unlock) as undo steps of the document.")
                .def("remove_node", [](const ScriptDocument& d, const py::object& node) { d.get().removeGraphNode(refOf(d.get(), node)); })
                .def("remove_items", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::RemoveResult result = doc.removeItems(refs);
                         return py::make_tuple(result.removed, result.skipped);
                     }, py::arg("items"),
                     "Deletes shapes (any node of one stands for its whole chain), groups and layers as one undo step, as Delete on the canvas does. "
                     "Locked ones, and those inside a locked layer or group, are left. Returns (removed, skipped).")
                .def("duplicate_items", [](const ScriptDocument& d, const py::iterable& items, float dx, float dy) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         py::list copies;
                         for (const NodeRef& copy : doc.duplicateItems(refs, dx, dy).copies) {
                             if (dynamic_cast<const ObjectNode*>(&doc.node(copy)) != nullptr) {
                                 copies.append(wrapObject(d.guard(), copy));
                             } else {
                                 copies.append(wrapNode(doc, copy));
                             }
                         }
                         return copies;
                     }, py::arg("items"), py::arg("dx") = 0.0f, py::arg("dy") = 0.0f,
                     "Copies shapes (any node of one stands for its whole chain), groups and layers as Duplicate does: each copy directly above its "
                     "original, moved by (dx, dy), named '<name>_copy'. One undo step; locked ones are left. Returns the copies (a shape's "
                     "generator node, an Object for a layer or group).")
                .def("copy_items", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         return doc.copyItems(refs);
                     }, py::arg("items"),
                     "The clipboard text of shapes (any node of one stands for its whole chain), groups and layers, as Copy on the canvas makes it "
                     "('curvy-items 1' and the items). Changes nothing; empty when no item is given.")
                .def("cut_items", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::CutResult cut = doc.cutItems(refs);
                         return py::make_tuple(cut.text, cut.cut, cut.skipped);
                     }, py::arg("items"),
                     "copy_items of the items that are not locked, then deletes them as one undo step. Returns (text, cut, skipped).")
                .def("paste_items", [](const ScriptDocument& d, const std::string& text, const py::object& parent, float dx, float dy) {
                         SketchDocument& doc = d.get();
                         const NodeRef into = parent.is_none() ? kNoNode : refOf(doc, parent);
                         py::list pasted;
                         for (const NodeRef& item : doc.pasteItems(text, into, dx, dy)) {
                             if (dynamic_cast<const ObjectNode*>(&doc.node(item)) != nullptr) {
                                 pasted.append(wrapObject(d.guard(), item));
                             } else {
                                 pasted.append(wrapNode(doc, item));
                             }
                         }
                         return pasted;
                     }, py::arg("text"), py::arg("parent") = py::none(), py::arg("dx") = 0.0f, py::arg("dy") = 0.0f,
                     "Pastes copy_items text as one undo step: shapes and groups on top of `parent` (a layer or group), layers on top of the "
                     "layers. Their box lands where it was copied, moved by (dx, dy). Returns the items (a shape's generator node, an Object for a "
                     "layer or group); an empty list for text that is not copied items. RuntimeError for damaged text or a locked parent.")
                .def("group_items", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         return wrapObject(d.guard(), doc.groupItems(refs));
                     }, py::arg("items"),
                     "Groups shapes (any node of one stands for it) and groups as Ctrl+G does: a new group in the topmost item's layer or group, "
                     "where that item was; items from elsewhere move there and keep what they draw. One undo step; returns the group. "
                     "RuntimeError with the reason (layers, nothing to group, an expression would break, an item cannot keep its place).")
                .def("move_items_into", [](const ScriptDocument& d, const py::iterable& items, const py::object& parent) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         py::list moved;
                         for (const NodeRef& item : doc.moveItemsInto(refs, refOf(doc, parent))) {
                             if (dynamic_cast<const ObjectNode*>(&doc.node(item)) != nullptr) {
                                 moved.append(wrapObject(d.guard(), item));
                             } else {
                                 moved.append(wrapNode(doc, item));
                             }
                         }
                         return moved;
                     }, py::arg("items"), py::arg("parent"),
                     "Moves shapes and groups into the layer or group `parent`, on top of what it holds, keeping what they draw: into a group "
                     "whose transform is G each item's offset becomes G^-1 x offset (an animated G rewrites their values). One undo step; "
                     "returns the moved items (a shape's generator, an Object for a group). RuntimeError with the reason (a locked parent, one "
                     "scaled to nothing, a layer among the items, an expression would break).")
                .def("transform_items", [](const ScriptDocument& d, const py::iterable& items, const py::sequence& matrix, const std::string& mode) {
                         return transformItemsBy(d, items, matrixFrom(matrix), "Transform", mode);
                     }, py::arg("items"), py::arg("matrix"), py::arg("mode") = "local",
                     "Transforms shapes (any node of one stands for it), groups and layers by `matrix` (a, b, c, d, e, f) in document space "
                     "(x' = a x + c y + e, y' = b x + d y + f), as the Select tool's drags do: each item's transform gets new values, through "
                     "the layers and groups around it; a keyed value gets a key at the current time. One undo step; locked items are left. "
                     "Returns (changed, skipped). RuntimeError when a value to change is driven by an expression or the matrix scales to nothing. "
                     "mode: 'local' (a shape's local transform, made when it has none) or 'object' (the shape object's own transform, which "
                     "scales its stroke), as the Select tool's modes; doc.selection.transform_mode is the editor's.")
                .def("move_items", [](const ScriptDocument& d, const py::iterable& items, double dx, double dy, const std::string& mode) {
                         return transformItemsBy(d, items, jitnodes::Matrix2D::translation(dx, dy), "Move", mode);
                     }, py::arg("items"), py::arg("dx"), py::arg("dy"), py::arg("mode") = "local",
                     "Moves the items by (dx, dy) in document units, as a drag on the canvas does (transform_items). Returns (changed, skipped).")
                .def("scale_items", [](const ScriptDocument& d, const py::iterable& items, double sx, double sy, const py::object& about, const std::string& mode) {
                         const BLPoint at = aboutPoint(d, items, about);
                         return transformItemsBy(d, items, aroundPoint(jitnodes::Matrix2D::scaling(sx, sy), at), "Scale", mode);
                     }, py::arg("items"), py::arg("sx"), py::arg("sy"), py::arg("about") = py::none(), py::arg("mode") = "local",
                     "Scales the items by (sx, sy) about the point `about` (x, y), by default the centre of their box (their paths, not their "
                     "strokes). A shape keeps its stroke width; a group or layer scales its strokes. Returns (changed, skipped).")
                .def("rotate_items", [](const ScriptDocument& d, const py::iterable& items, double degrees, const py::object& about, const std::string& mode) {
                         const BLPoint at = aboutPoint(d, items, about);
                         constexpr double kRadians = 3.14159265358979323846 / 180.0;
                         return transformItemsBy(d, items, aroundPoint(jitnodes::Matrix2D::rotation(degrees * kRadians), at), "Rotate", mode);
                     }, py::arg("items"), py::arg("degrees"), py::arg("about") = py::none(), py::arg("mode") = "local",
                     "Rotates the items by `degrees` (clockwise on the page, y pointing down) about the point `about` (x, y), by default the "
                     "centre of their box. Returns (changed, skipped).")
                .def("items_box", [](const ScriptDocument& d, const py::iterable& items) -> py::object {
                         double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
                         if (!d.get().itemsBox(itemRefs(d.get(), items), x0, y0, x1, y1)) {
                             return py::none();
                         }
                         return py::make_tuple(x0, y0, x1, y1);
                     }, py::arg("items"),
                     "The box (x0, y0, x1, y1) of what the items draw, their paths without their strokes, in document units; None when they "
                     "draw nothing.")
                .def("transform_offset", [](const ScriptDocument& d, const py::object& item) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, item);
                         const jitnodes::Matrix2D m = doc.hasNode(ref) && dynamic_cast<const ObjectNode*>(&doc.node(ref)) != nullptr
                             ? doc.node(ref).transformOffset() : doc.transformOffset(ref);
                         return py::make_tuple(m.a, m.b, m.c, m.d, m.e, m.f);
                     }, py::arg("item"),
                     "The transform offset of an Object (a layer, group or shape object: its own, as Object.transform is), or of a shape's "
                     "local transform (any node of its chain): (a, b, c, d, e, f), applied after the transform's "
                     "values (x' = a x + c y + e, y' = b x + d y + f). The identity (1, 0, 0, 1, 0, 0) when it has none.")
                .def("zero_transforms", [](const ScriptDocument& d, const py::iterable& items, const std::string& part) {
                         SketchDocument& doc = d.get();
                         const auto which = SketchDocument::transformPartFromName(part);
                         if (!which) {
                             throw py::value_error("part must be 'all', 'move', 'rotate' or 'scale', not '" + part + "'");
                         }
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::OffsetResult result = doc.zeroTransforms(refs, *which);
                         return py::make_tuple(result.changed, result.refused);
                     }, py::arg("items"), py::arg("part") = "all",
                     "Zeroes part of each item's transform ('all', 'move', 'rotate' or 'scale', which is scale and skew) as it is at the "
                     "current time, keeping it as the item's offset, so nothing moves on any frame (keys are rewritten and checked). One undo "
                     "step. Returns (changed, refused): refused lists each item left as it was, with why.")
                .def("extract_offsets", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::OffsetResult result = doc.extractOffsets(refs);
                         return py::make_tuple(result.changed, result.refused);
                     }, py::arg("items"),
                     "Puts each item's offset back into its transform's values, so nothing moves. One undo step. Returns (changed, refused).")
                .def("reset_offsets", [](const ScriptDocument& d, const py::iterable& items) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::OffsetResult result = doc.resetOffsets(refs);
                         return py::make_tuple(result.changed, result.refused);
                     }, py::arg("items"),
                     "Drops each item's offset; the values stay, so the item moves. One undo step. Returns (changed, refused).")
                .def("arrange", [](const ScriptDocument& d, const py::iterable& items, const std::string& how) {
                         SketchDocument& doc = d.get();
                         SketchDocument::Arrange arrange = SketchDocument::Arrange::BringToFront;
                         if (how == "front") {
                             arrange = SketchDocument::Arrange::BringToFront;
                         } else if (how == "forward") {
                             arrange = SketchDocument::Arrange::BringForward;
                         } else if (how == "backward") {
                             arrange = SketchDocument::Arrange::SendBackward;
                         } else if (how == "back") {
                             arrange = SketchDocument::Arrange::SendToBack;
                         } else {
                             throw py::value_error("how is 'front', 'forward', 'backward' or 'back', not '" + how + "'");
                         }
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         const SketchDocument::ArrangeResult result = doc.arrangeItems(refs, arrange);
                         return py::make_tuple(result.moved, result.skipped);
                     }, py::arg("items"), py::arg("how"),
                     "Moves shapes, groups or layers within their own layer or group as the Arrange commands do: how is 'front', 'forward', "
                     "'backward' or 'back'. One undo step; locked ones are left. Returns (moved, skipped).")
                .def("reorder_items", [](const ScriptDocument& d, const py::sequence& order, const py::object& parent) {
                         SketchDocument& doc = d.get();
                         d.get().reorderItems(parent.is_none() ? kNoNode : refOf(doc, parent), refsOf(doc, order));
                     }, py::arg("order"), py::arg("parent") = py::none(),
                     "Puts the items of `parent` (as its `items` gives them; None: the document's layers) in this order, bottom first; one undo step.")
                .def("connect", [](const ScriptDocument& d, const py::object& from, const py::object& to, int input) {
                         d.get().connectGraphNodes(refOf(d.get(), from), refOf(d.get(), to), input);
                     }, py::arg("from_node"), py::arg("to_node"), py::arg("input") = 0)
                .def("insert_node", [](const ScriptDocument& d, const py::object& node, const py::object& into, int input) {
                         const NodeRef ref = refOf(d.get(), node), target = refOf(d.get(), into);
                         if (ref.scope != target.scope) {
                             throw std::runtime_error("a node can only go into a wire of its own subnet");
                         }
                         GraphWiring wire;
                         wire.into = target.id;
                         wire.input = input;
                         d.get().insertGraphNode(ref, wire);
                     }, py::arg("node"), py::arg("into"), py::arg("input") = 0,
                     "Puts `node` into the wire that feeds input `input` of `into`: that wire's source feeds node's first input and node's "
                     "output feeds the input. The node's first input and its output must be free. One undo step.")
                .def("disconnect", [](const ScriptDocument& d, const py::object& to, int input) { d.get().disconnectGraphNode(refOf(d.get(), to), input); })
                .def("set_param", [](const ScriptDocument& d, const py::object& node, const std::string& name, float value) {
                    d.get().setGraphParam(refOf(d.get(), node), name, value);
                })
                .def("set_string", [](const ScriptDocument& d, const py::object& node, const std::string& name, const std::string& value) {
                    d.get().setGraphString(refOf(d.get(), node), name, value);
                })
                .def("promote_ramp", [](const ScriptDocument& d, const py::object& node, const std::string& name) {
                    return d.get().promoteRamp(refOf(d.get(), node), name);
                }, py::arg("node"), py::arg("name"),
                     "Gives the subnet around the node a ramp with this ramp's curve and makes this one follow it (one undo step). Returns the new "
                     "ramp's name.")
                .def("rename_node", [](const ScriptDocument& d, const py::object& node, const std::string& name) {
                    d.get().renameGraphNode(refOf(d.get(), node), name);
                })
                .def("set_bypassed", [](const ScriptDocument& d, const py::object& node, bool on) { d.get().setNodeBypassed(refOf(d.get(), node), on); })
                .def("set_frozen", [](const ScriptDocument& d, const py::object& node, bool on) { d.get().setNodeFrozen(refOf(d.get(), node), on); })
                .def("set_displayed", [](const ScriptDocument& d, const py::object& node) { d.get().setNodeDisplayed(refOf(d.get(), node)); })

                .def_property_readonly("selection", [](const ScriptDocument& d) -> py::object {
                    if (d.selection() == nullptr) {
                        return py::none();
                    }
                    return py::cast(ScriptSelection(d.guard(), *d.selection()));
                }, "What is selected in the editor, or None when this run has no editor (tests).")

                .def("path_node", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         SketchDocument& doc = d.get();
                         const NodeRef found = doc.pathNodeOf(refOf(doc, node));
                         return found.valid() ? wrapNode(doc, found) : py::none();
                     }, py::arg("node"), "The points node ('geometry') that feeds this node, or None (a live generator shape has none: see shape_node).")
                .def("shape_node", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         SketchDocument& doc = d.get();
                         const NodeRef found = shapeOf(doc, refOf(doc, node));
                         return found.valid() ? wrapNode(doc, found) : py::none();
                     }, py::arg("node"),
                     "The node a shape's chain starts with: its generator (rect, ellipse ...) or its points node. None for an object, or a chain that "
                     "starts with a fill, stroke or transform.")
                .def("points", [](const ScriptDocument& d, const py::object& node) { return pointListOf(d.get().outlinePoints(refOf(d.get(), node))); },
                     py::arg("node"),
                     "The (x, y) points of a path: every anchor and handle of a curve. `node` is any node of the path's chain, or its shape object. For a live generator "
                     "shape (add_rect and the like) the points it makes now, to read only: doc.to_path makes them editable.")
                .def("to_path", [](const ScriptDocument& d, const py::object& node) { return wrapNode(d.get(), d.get().convertToPath(refOf(d.get(), node))); },
                     py::arg("node"),
                     "Turns a live generator shape (rect, ellipse, polygon, star, circle) into a path holding the outline it makes now, so its points "
                     "can be edited; its generator's expressions and keys go. One undo step. `node` is any node of the shape's chain, which stays "
                     "valid; returns the new points node. RuntimeError for another node.")
                .def("set_points", [](const ScriptDocument& d, const py::object& node, const PointList& points) {
                         d.get().setPathPoints(pathNodeFor(d.get(), node), pathPointsOf(points));
                     }, py::arg("node"), py::arg("points"),
                     "Replaces the points (one undo step). The same count moves them; another count needs a path of one piece, which keeps its kind and closed flag.")
                .def("set_point", [](const ScriptDocument& d, const py::object& node, long index, float x, float y) {
                         SketchDocument& doc = d.get();
                         const NodeRef path = pathNodeFor(doc, node);
                         std::vector<SketchDocument::PathPoint> points = doc.pathPoints(path);
                         points.at(pointIndex(points.size(), index)) = {x, y};
                         doc.setPathPoints(path, points);
                     }, py::arg("node"), py::arg("index"), py::arg("x"), py::arg("y"))
                .def("move_points", [](const ScriptDocument& d, const py::object& node, float dx, float dy, const py::object& indices) {
                         SketchDocument& doc = d.get();
                         const NodeRef path = pathNodeFor(doc, node);
                         std::vector<SketchDocument::PathPoint> points = doc.pathPoints(path);
                         const auto move = [&](SketchDocument::PathPoint& p) {
                             p.x += dx;
                             p.y += dy;
                         };
                         if (indices.is_none()) {
                             for (SketchDocument::PathPoint& p : points) {
                                 move(p);
                             }
                         } else {
                             for (const py::handle item : py::reinterpret_borrow<py::sequence>(indices)) {
                                 move(points.at(pointIndex(points.size(), item.cast<long>())));
                             }
                         }
                         doc.setPathPoints(path, points);
                     }, py::arg("node"), py::arg("dx"), py::arg("dy"), py::arg("indices") = py::none(),
                     "Moves the given point indices (all when None) by (dx, dy) as one undo step.")
                .def("insert_point", [](const ScriptDocument& d, const py::object& node, long index, float x, float y) {
                         SketchDocument& doc = d.get();
                         const NodeRef path = pathNodeFor(doc, node);
                         if (doc.pathCubic(path)) {
                             throw std::runtime_error("insert_point and remove_point work on straight paths; use set_points on a curve");
                         }
                         std::vector<SketchDocument::PathPoint> points = doc.pathPoints(path);
                         const long size = long(points.size());
                         const long at = index < 0 ? index + size : index;
                         if (at < 0 || at > size) {
                             throw std::out_of_range("point index out of range");
                         }
                         points.insert(points.begin() + at, SketchDocument::PathPoint{x, y});
                         doc.setPathPoints(path, points);
                     }, py::arg("node"), py::arg("index"), py::arg("x"), py::arg("y"), "Inserts a point before `index` (len(points) appends).")
                .def("remove_point", [](const ScriptDocument& d, const py::object& node, long index) {
                         SketchDocument& doc = d.get();
                         const NodeRef path = pathNodeFor(doc, node);
                         if (doc.pathCubic(path)) {
                             throw std::runtime_error("insert_point and remove_point work on straight paths; use set_points on a curve");
                         }
                         std::vector<SketchDocument::PathPoint> points = doc.pathPoints(path);
                         points.erase(points.begin() + long(pointIndex(points.size(), index)));
                         doc.setPathPoints(path, points);
                     }, py::arg("node"), py::arg("index"))
                .def("shape_transform", [](const ScriptDocument& d, const py::object& node) {
                         return d.get().shapeTransform(refOf(d.get(), node));
                     }, py::arg("node"),
                     "The transform of one shape as a dict (tx ty rot sx sy skew px py; identity values when it has none). `node` is any node of the shape's chain.")
                .def("set_shape_transform", [](const ScriptDocument& d, const py::object& node, const py::kwargs& values) {
                         std::map<std::string, float> changes;
                         for (const auto& entry : values) {
                             changes[entry.first.cast<std::string>()] = entry.second.cast<float>();
                         }
                         d.get().setShapeTransform(refOf(d.get(), node), changes);
                     }, py::arg("node"),
                     "Sets named transform parameters of one shape, e.g. set_shape_transform(rect, rot=15, tx=10), making its transform node first. One undo step.")
                .def("translate_shape", [](const ScriptDocument& d, const py::object& node, float dx, float dy) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         auto t = doc.shapeTransform(ref);
                         doc.setShapeTransform(ref, {{"tx", t["tx"] + dx}, {"ty", t["ty"] + dy}});
                     }, py::arg("node"), py::arg("dx"), py::arg("dy"))
                .def("rotate_shape", [](const ScriptDocument& d, const py::object& node, float degrees, const std::optional<float>& pivotX,
                                        const std::optional<float>& pivotY) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         auto t = doc.shapeTransform(ref);
                         std::map<std::string, float> changes{{"rot", t["rot"] + degrees}};
                         if (pivotX) {
                             changes["px"] = *pivotX;
                         }
                         if (pivotY) {
                             changes["py"] = *pivotY;
                         }
                         doc.setShapeTransform(ref, changes);
                     }, py::arg("node"), py::arg("degrees"), py::arg("px") = py::none(), py::arg("py") = py::none(),
                     "Adds to the rotation; px, py set the pivot in page units (it is the page, not the shape's centre, unless you pass one).")
                .def("scale_shape", [](const ScriptDocument& d, const py::object& node, float sx, const std::optional<float>& sy) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         auto t = doc.shapeTransform(ref);
                         doc.setShapeTransform(ref, {{"sx", t["sx"] * sx}, {"sy", t["sy"] * sy.value_or(sx)}});
                     }, py::arg("node"), py::arg("sx"), py::arg("sy") = py::none())
                .def("reset_shape_transform", [](const ScriptDocument& d, const py::object& node) {
                         d.get().setShapeTransform(refOf(d.get(), node), {{"tx", 0.0f}, {"ty", 0.0f}, {"rot", 0.0f}, {"sx", 1.0f}, {"sy", 1.0f}, {"skew", 0.0f}, {"px", 0.0f}, {"py", 0.0f}});
                     }, py::arg("node"))
                .def("fill", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         return lookColor(d.get(), node, SketchDocument::LookKind::Fill);
                     }, py::arg("node"), "The shape's fill as (r, g, b, a), or None when it has no visible fill. `node` is any node of the shape's chain.")
                .def("stroke", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         return lookColor(d.get(), node, SketchDocument::LookKind::Stroke);
                     }, py::arg("node"), "The shape's stroke as (r, g, b, a), or None when it has no visible stroke.")
                .def("stroke_width", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         const auto look = d.get().shapeLook(refOf(d.get(), node), SketchDocument::LookKind::Stroke);
                         return look ? py::cast(look->at("width")) : py::none();
                     }, py::arg("node"), "The width of the shape's stroke node, or None when it has none.")
                .def("set_fill", [](const ScriptDocument& d, const py::object& node, const OptionalRgba& color, const std::optional<float>& opacity,
                                    const std::optional<bool>& evenOdd) {
                         std::map<std::string, float> values = lookValues(color);
                         if (opacity) {
                             values["opacity"] = *opacity;
                         }
                         if (evenOdd) {
                             values["evenOdd"] = *evenOdd ? 1.0f : 0.0f;
                         }
                         d.get().setShapeLook(refOf(d.get(), node), SketchDocument::LookKind::Fill, values);
                     }, py::arg("node"), py::arg("color"), py::arg("opacity") = py::none(), py::arg("even_odd") = py::none(),
                     "Sets the fill as (r, g, b, a); None hides it. Makes the fill node when the shape has none. opacity is 0..1; even_odd picks the "
                     "even-odd rule for compound paths. One undo step.")
                .def("set_stroke", [](const ScriptDocument& d, const py::object& node, const OptionalRgba& color, const std::optional<float>& width,
                                      const std::optional<float>& opacity) {
                         std::map<std::string, float> values = lookValues(color);
                         if (width) {
                             values["width"] = *width;
                         }
                         if (opacity) {
                             values["opacity"] = *opacity;
                         }
                         d.get().setShapeLook(refOf(d.get(), node), SketchDocument::LookKind::Stroke, values);
                     }, py::arg("node"), py::arg("color"), py::arg("width") = py::none(), py::arg("opacity") = py::none(),
                     "Sets the stroke as (r, g, b, a); None hides it. Makes the stroke node when the shape has none. One undo step.")
                .def("scrubs", [](const ScriptDocument& d, const py::object& node, const std::string& part, const std::string& mode) {
                         py::list list;
                         for (const ScrubEntry& entry : scrubEntries(d.get(), refOf(d.get(), node), scrubPartOf(part), transformModeArg(mode))) {
                             py::dict item;
                             item["key"] = std::string(1, entry.key);
                             item["label"] = entry.label;
                             item["transform"] = entry.transform == ScrubEntry::Transform::Object  ? py::cast("object")
                                                 : entry.transform == ScrubEntry::Transform::Local ? py::cast("local")
                                                                                                    : py::object(py::none());
                             item["value"] = scrubValue(d.get(), entry);
                             item["text"] = entry.format(scrubValue(d.get(), entry));
                             item["minimum"] = entry.minimum ? py::cast(*entry.minimum) : py::none();
                             item["maximum"] = entry.maximum ? py::cast(*entry.maximum) : py::none();
                             item["expression"] = entry.expression;
                             list.append(item);
                         }
                         return list;
                     }, py::arg("node"), py::arg("part"), py::arg("mode") = "local",
                     "What the Select tool's scrub chip offers on the shape's 'outline' or 'fill': a list of dicts (key, label, value and text in "
                     "shown units, minimum, maximum, expression, transform), from the parameters tagged scrub:<key>. `mode` is the Select tool's "
                     "('object' or 'local', as doc.selection.transform_mode): in 'object' the move, rotate and scale keys write the object "
                     "transform; `transform` says which an entry writes ('object', 'local', or None for any other parameter).")
                .def("scrub", [](const ScriptDocument& d, const py::object& node, const std::string& part, const std::string& key, double value,
                                 const std::string& mode) {
                         for (const ScrubEntry& entry : scrubEntries(d.get(), refOf(d.get(), node), scrubPartOf(part), transformModeArg(mode))) {
                             if (key.size() == 1 && entry.key == char(std::toupper(static_cast<unsigned char>(key[0])))) {
                                 if (entry.expression) {
                                     throw py::value_error(entry.label + " is driven by an expression");
                                 }
                                 d.get().setScrubValue(entry, value);
                                 return;
                             }
                         }
                         throw py::value_error("the " + part + " has no scrub key '" + key + "'");
                     }, py::arg("node"), py::arg("part"), py::arg("key"), py::arg("value"), py::arg("mode") = "local",
                     "Sets what a held-key scrub of `key` on the shape's 'outline' or 'fill' sets, in shown units (percent, degrees, points), kept "
                     "in its range; `mode` as in scrubs. One undo step.")
                .def("scrub_keys", [](const ScriptDocument& d, const py::object& node, const std::string& name) {
                         const NodeRef ref = refOf(d.get(), node);
                         if (!d.get().hasNode(ref)) {
                             throw py::value_error("no such node");
                         }
                         return ownScrubKeys(d.get().node(ref), name);
                     }, py::arg("node"), py::arg("name"),
                     "The node's own scrub keys for a number parameter (one letter or digit) or a colour group (any of 'H', 'S', 'B'), what the "
                     "Node panel's key field shows; '' when it has none.")
                .def("set_scrub_keys", [](ScriptDocument& d, const py::object& node, const std::string& name, const std::string& keys) {
                         const std::string why = setOwnScrubKeys(d.get(), refOf(d.get(), node), name, keys);
                         if (!why.empty()) {
                             throw py::value_error(why);
                         }
                     }, py::arg("node"), py::arg("name"), py::arg("keys"),
                     "Gives one node its own scrub keys for a number parameter or a colour group ('' takes them away), as the Node panel's key "
                     "field does: saved with the document, one undo step. ValueError for an unknown parameter or a bad or taken key.")
                .def("is_closed", [](const ScriptDocument& d, const py::object& node) { return outlinePrimitive(d.get(), node).closed; }, py::arg("node"))
                .def("set_closed", [](const ScriptDocument& d, const py::object& node, bool closed) {
                         d.get().setPathClosed(pathNodeFor(d.get(), node), closed);
                     }, py::arg("node"), py::arg("closed") = true)
                .def("is_curve", [](const ScriptDocument& d, const py::object& node) {
                         return outlinePrimitive(d.get(), node).kind == jitnodes::PrimKind::cubic;
                     }, py::arg("node"), "True when the path's (or the generator shape's) points are Bezier control points.")

                .def("shape_at", [](const ScriptDocument& d, float x, float y, float tolerance) -> py::object {
                         SketchDocument& doc = d.get();
                         const jitnodes::GeometryHandle geometry = doc.artwork();
                         if (geometry == nullptr) {
                             return py::none();
                         }
                         const std::optional<ShapeHit> hit = ShapeGeometry(*geometry).hitAt(x, y, tolerance);
                         return hit.has_value() ? wrapOptional(d.guard(), doc.nodeForShapeKey(hit->key)) : py::none();
                     }, py::arg("x"), py::arg("y"), py::arg("tolerance") = 2.0f,
                     "The node that made the topmost shape under (x, y) in document units (inside its fill, or within `tolerance` of its stroke), or None.")
                .def("shapes_in_rect", [](const ScriptDocument& d, float x, float y, float width, float height, bool inside) {
                         const jitnodes::GeometryHandle geometry = d.get().artwork();
                         if (geometry == nullptr) {
                             return py::list();
                         }
                         const std::vector<BLPoint> region = ShapeGeometry::rectRegion(x, y, double(x) + width, double(y) + height);
                         return nodesOfShapeKeys(d, ShapeGeometry(*geometry).keysInRegion(region, inside ? RegionMode::Inside : RegionMode::Touches));
                     }, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("inside") = true,
                     "The nodes that made the shapes in a rectangle: wholly inside it, or (inside=False) touching it. Drawing order, each node once.")
                .def("shapes_where", [](const ScriptDocument& d, const py::kwargs& criteria) { return nodesOfShapeKeys(d, keysWhere(d, criteria)); },
                     "The nodes that made the shapes that match every given criterion: tag='name' (any tag of the shape), fill='#RRGGBB' or None "
                     "(not filled), stroke=..., width=2.0 (stroke width, to half a unit) or None, type='circle' (node type), layer='name'.")
                .def("select_where", [](const ScriptDocument& d, const std::string& combine, const py::kwargs& criteria) {
                         if (d.selection() == nullptr) {
                             throw std::runtime_error("this run has no editor selection");
                         }
                         SelectionModel::Combine how = SelectionModel::Combine::Replace;
                         if (combine == "add") {
                             how = SelectionModel::Combine::Add;
                         } else if (combine == "subtract") {
                             how = SelectionModel::Combine::Subtract;
                         } else if (combine != "replace") {
                             throw std::runtime_error("combine must be 'replace', 'add' or 'subtract'");
                         }
                         const std::vector<std::string> keys = keysWhere(d, criteria);
                         d.selection()->selectShapeKeys(keys, how);
                         return nodesOfShapeKeys(d, keys);
                     }, py::arg("combine") = "replace",
                     "Selects the shapes shapes_where(**criteria) finds (combine: 'replace', 'add' or 'subtract'); returns their nodes. Not an undo step.")

                .def("set_dimension", [](const ScriptDocument& d, const std::string& kind, double value, bool aboutPivot) {
                         if (d.selection() == nullptr) {
                             throw std::runtime_error("this run has no editor selection");
                         }
                         const std::optional<DimensionItem::Kind> which = DimensionEditor::kindFromName(kind);
                         if (!which.has_value()) {
                             throw std::runtime_error("kind must be 'width', 'height', 'radius' or 'length'");
                         }
                         DimensionEditor model(d.get(), *d.selection());
                         if (!model.apply(*which, value, aboutPivot)) {
                             throw std::runtime_error(model.message().empty() ? "nothing changed" : model.message());
                         }
                     }, py::arg("kind"), py::arg("value"), py::arg("about_pivot") = false,
                     "Resizes the selection so its 'width' or 'height' (scaled about the box's top left) or a lone circle's 'radius' (about its centre) is `value` "
                     "points. With about_pivot=True the pivot of the transform being edited stays where it is instead. One undo step; raises when the selection "
                     "cannot be measured that way or the value is not above zero.")
                .def("move_pivot", [](const ScriptDocument& d, double x, double y, const std::string& level) {
                         if (d.selection() == nullptr) {
                             throw std::runtime_error("this run has no editor selection");
                         }
                         const std::optional<DimensionEditor::PivotMark::Level> which = DimensionEditor::levelFromName(level);
                         if (!which.has_value()) {
                             throw std::runtime_error("level must be 'shape' or 'object'");
                         }
                         DimensionEditor model(d.get(), *d.selection());
                         if (!model.movePivot(*which, BLPoint(x, y))) {
                             throw std::runtime_error(model.message().empty() ? "nothing changed" : model.message());
                         }
                     }, py::arg("x"), py::arg("y"), py::arg("level") = "shape",
                     "Moves the selection's pivot (level 'shape': the selected shape's own; 'object': its layer's or group's) to (x, y) in points without moving "
                     "anything on screen; later rotations and scales turn about it. One undo step; raises when nothing is selected or it has no pivot of that level.")
                .def("centre_pivot", [](const ScriptDocument& d, const std::string& level) {
                         if (d.selection() == nullptr) {
                             throw std::runtime_error("this run has no editor selection");
                         }
                         const std::optional<DimensionEditor::PivotMark::Level> which = DimensionEditor::levelFromName(level);
                         if (!which.has_value()) {
                             throw std::runtime_error("level must be 'shape' or 'object'");
                         }
                         DimensionEditor model(d.get(), *d.selection());
                         if (!model.centrePivot(*which)) {
                             throw std::runtime_error(model.message().empty() ? "nothing changed" : model.message());
                         }
                     }, py::arg("level") = "shape",
                     "Puts the selection's pivot (level 'shape' or 'object', as move_pivot) back at the centre of what it belongs to, without moving anything "
                     "on screen. One undo step; raises when nothing is selected or it has no pivot of that level.")
                .def("artwork", [](const ScriptDocument& d) -> py::object {
                    jitnodes::GeometryHandle geometry = d.get().artwork();
                    return geometry ? py::cast(geometry) : py::none();
                }, "What the document draws: the cooked layers as a read-only jitnodes Geometry, or None.")

                .def_property_readonly("guides", [](const ScriptDocument& d) { return d.get().guides(); }, "Copies of the ruler guides, in the order they were added.")
                .def("add_guide", [](const ScriptDocument& d, bool vertical, double position) { return d.get().addGuide(vertical, position); },
                     py::arg("vertical"), py::arg("position"), "Adds a guide (position in points from the page's top left) and returns its index. One undo step.")
                .def("move_guide", [](const ScriptDocument& d, std::size_t index, double position) { d.get().moveGuide(index, position); },
                     "Raises when the guides are locked.")
                .def("remove_guide", [](const ScriptDocument& d, std::size_t index) { d.get().removeGuide(index); }, "Raises when the guides are locked.")
                .def("clear_guides", [](const ScriptDocument& d) { return d.get().clearGuides(); }, "Removes every guide; False when there were none. Raises when locked.")
                .def_property("guides_locked", [](const ScriptDocument& d) { return d.get().guidesLocked(); },
                              [](const ScriptDocument& d, bool locked) { d.get().setGuidesLocked(locked); }, "A locked set cannot be moved or removed. Not undoable.")
                .def_property("guides_visible", [](const ScriptDocument& d) { return d.get().guidesVisible(); },
                              [](const ScriptDocument& d, bool visible) { d.get().setGuidesVisible(visible); }, "Not undoable.")
                .def_property_readonly("trace_items", [](const ScriptDocument& d) { return d.get().trace().items(); },
                                       "Copies of the shapes on the trace layer (guide shapes for snapping; never rendered by the graph), in drawing order.")
                .def("add_trace_item", [](const ScriptDocument& d, const TraceItem& item) { return d.get().addTraceItem(item); }, py::arg("item"),
                     "Adds a shape to the trace layer and returns its index. One undo step. Raises when the shape has no size or the layer is locked.")
                .def("set_trace_item", [](const ScriptDocument& d, std::size_t index, const TraceItem& item) { d.get().setTraceItem(index, item); },
                     py::arg("index"), py::arg("item"), "Replaces a shape. One undo step. Raises when locked.")
                .def("remove_trace_item", [](const ScriptDocument& d, std::size_t index) { d.get().removeTraceItem(index); }, "Raises when locked.")
                .def("snap_point", [](const ScriptDocument& d, double x, double y, double zoom, const std::optional<SnapOptions>& options) {
                         const SnapOptions* use = options.has_value() ? &*options : d.snap();
                         const SnapResult hit = Snapper(d.get(), use).snap(BLPoint(x, y), zoom);
                         return py::make_tuple(hit.point.x, hit.point.y, std::string(SnapResult::kindName(hit.kind)));
                     },
                     py::arg("x"), py::arg("y"), py::arg("zoom") = 1.0, py::arg("options") = py::none(),
                     "Pulls a point (document points) onto the visible trace shapes and ruler guides within 8 screen pixels at `zoom`. Returns (x, y, kind); kind is 'none' "
                     "(the point comes back as it was), 'corner', 'midpoint', 'center', 'edge' or 'guide'. Follows `options` (a SnapOptions) when given, else the "
                     "editor's `snap_options`, else has every snap on.")
                .def_property("snap_options", [](const ScriptDocument& d) {
                                  if (d.snap() == nullptr) {
                                      throw std::runtime_error("snap_options: this run has no editor settings");
                                  }
                                  return *d.snap();
                              },
                              [](const ScriptDocument& d, const SnapOptions& options) {
                                  if (d.snap() == nullptr) {
                                      throw std::runtime_error("snap_options: this run has no editor settings");
                                  }
                                  *d.snap() = options;
                              },
                              "A copy of the editor's snap flags (what the Trace ring's Snap card shows); assign a SnapOptions to change them for the rest of the session "
                              "(the settings file is written the next time the editor saves its settings). Not an undo step. Raises when the run has no editor settings.")
                .def("move_trace_items", [](const ScriptDocument& d, const std::vector<std::size_t>& indices, double dx, double dy) { d.get().moveTraceItems(indices, dx, dy); },
                     py::arg("indices"), py::arg("dx"), py::arg("dy"), "Moves several trace shapes by (dx, dy) points in one undo step. Raises on a bad index, a non-finite distance or a locked layer.")
                .def("scale_trace_items", [](const ScriptDocument& d, const std::vector<std::size_t>& indices, std::pair<double, double> pivot, double sx, double sy) {
                         d.get().scaleTraceItems(indices, BLPoint(pivot.first, pivot.second), sx, sy);
                     }, py::arg("indices"), py::arg("pivot"), py::arg("sx"), py::arg("sy"),
                     "Scales several trace shapes by (sx, sy) about the point `pivot` (x, y) in one undo step. Raises on a bad index, a factor that is not above zero or a locked layer.")
                .def("rotate_trace_items", [](const ScriptDocument& d, const std::vector<std::size_t>& indices, std::pair<double, double> pivot, double degrees) {
                         d.get().rotateTraceItems(indices, BLPoint(pivot.first, pivot.second), degrees * 3.14159265358979323846 / 180.0);
                     }, py::arg("indices"), py::arg("pivot"), py::arg("degrees"),
                     "Rotates several trace shapes by `degrees` (clockwise on the page) about the point `pivot` (x, y) in one undo step. A rect becomes a closed polyline and an ellipse a closed curve. Raises on a bad index, a non-finite value or a locked layer.")
                .def("remove_trace_items", [](const ScriptDocument& d, const std::vector<std::size_t>& indices) { d.get().removeTraceItems(indices); }, py::arg("indices"),
                     "Removes several trace shapes in one undo step. Raises on a bad index or a locked layer.")
                .def("clear_trace", [](const ScriptDocument& d) { return d.get().clearTrace(); }, "Removes every trace shape; False when there were none. Raises when locked.")
                .def_property_readonly("trace_images", [](const ScriptDocument& d) { return d.get().trace().images(); },
                                       "Copies of the reference pictures on the trace layer, bottom first.")
                .def("add_trace_image", [](const ScriptDocument& d, const std::string& path) { return d.get().addTraceImage(path); }, py::arg("path"),
                     "Links an image file (PNG, JPEG, BMP, QOI), fits it inside the page and centres it, and returns its index. One undo step. Raises when the file is not an image or the layer is locked.")
                .def("set_trace_image", [](const ScriptDocument& d, std::size_t index, const TraceImage& image) { d.get().setTraceImage(index, image); },
                     py::arg("index"), py::arg("image"), "Replaces a picture's box, opacity or visibility (a different path is read again). One undo step. Raises on a bad index, an invalid box or a locked layer.")
                .def("remove_trace_image", [](const ScriptDocument& d, std::size_t index) { d.get().removeTraceImage(index); }, py::arg("index"), "One undo step. Raises when locked.")
                .def_property_readonly("vanishing_points", [](const ScriptDocument& d) {
                    std::vector<std::pair<double, double>> points;
                    for (const BLPoint& point : d.get().trace().perspective().points()) {
                        points.emplace_back(point.x, point.y);
                    }
                    return points;
                }, "The perspective rig's vanishing points as (x, y) pairs, at most three; the first two share the horizon, the third is the vertical one.")
                .def_property_readonly("horizon", [](const ScriptDocument& d) -> py::object {
                    const PerspectiveRig& rig = d.get().trace().perspective();
                    return rig.hasHorizon() ? py::object(py::float_(rig.horizon())) : py::none();
                }, "The horizon's y in points, or None while there is no vanishing point.")
                .def("add_vanishing_point", [](const ScriptDocument& d, double x, double y) { return d.get().addVanishingPoint(x, y); }, py::arg("x"), py::arg("y"),
                     "Adds a vanishing point and returns its index. One undo step. Raises for a fourth point, a non-finite position or a locked layer.")
                .def("set_vanishing_point", [](const ScriptDocument& d, std::size_t index, double x, double y) { d.get().setVanishingPoint(index, x, y); },
                     py::arg("index"), py::arg("x"), py::arg("y"), "Moves a vanishing point; for the first two the y moves the shared horizon. One undo step.")
                .def("remove_vanishing_point", [](const ScriptDocument& d, std::size_t index) { d.get().removeVanishingPoint(index); }, py::arg("index"),
                     "Removes a vanishing point (later ones move up an index). One undo step.")
                .def_property("perspective_step", [](const ScriptDocument& d) { return d.get().trace().perspective().step(); },
                              [](const ScriptDocument& d, double degrees) { d.get().setPerspectiveStep(degrees); },
                              "Degrees between the fan lines drawn from each vanishing point: 0 for none, else 1 to 90 (default 15). One undo step; raises for a non-finite number.")
                .def_property("perspective_style", [](const ScriptDocument& d) {
                                  static const char* const names[] = {"active", "faint", "cone", "fade", "rays"};
                                  return std::string(names[int(d.get().trace().perspective().guideStyle())]);
                              },
                              [](const ScriptDocument& d, const std::string& name) {
                                  static const char* const names[] = {"active", "faint", "cone", "fade", "rays"};
                                  for (int i = 0; i < int(PerspectiveRig::kGuideStyleCount); ++i) {
                                      if (name == names[i]) {
                                          d.get().setPerspectiveStyle(PerspectiveRig::GuideStyle(i));
                                          return;
                                      }
                                  }
                                  throw std::runtime_error("the perspective style is one of 'active', 'faint', 'cone', 'fade' or 'rays'");
                              },
                              "How the fan lines are shown: 'active' (the active point's fan only, the default), 'faint' (the others very faint), 'cone' (rays toward the setup box), "
                              "'fade' (fading away from the pointer) or 'rays' (one ray per point through the pointer; a script has no pointer, so none are drawn). One undo step; "
                              "raises for another name.")
                .def_property("perspective_active", [](const ScriptDocument& d) { return d.get().trace().perspective().active(); },
                              [](const ScriptDocument& d, std::size_t index) { d.get().setPerspectiveActive(index); },
                              "The vanishing point the guides come from (an index; 0 while there are none). Not undoable, not saved; raises for an index with no point.")
                .def("setup_perspective", [](const ScriptDocument& d, int kind, int variant, double x, double y, double scale) { d.get().setupPerspective(kind, variant, x, y, scale); },
                     py::arg("kind"), py::arg("variant"), py::arg("x"), py::arg("y"), py::arg("scale") = 1.0,
                     "Replaces the rig's points with a setup: kind 1, 2 or 3 points, variant 1 to 3 (how the horizon sits against the setup box; see docs/perspective-setup.md), "
                     "the box centred on (x, y), its sizes in pixels times scale (1 / zoom). One undo step; raises for a kind or variant out of range, a bad position or scale, or a locked layer.")
                .def("clear_perspective",[](const ScriptDocument& d) { return d.get().clearPerspective(); },
                     "Removes every vanishing point; False when there were none.")
                .def_property("trace_guides_visible", [](const ScriptDocument& d) { return d.get().trace().guidesVisible(); },
                              [](const ScriptDocument& d, bool visible) { d.get().setTraceGuidesVisible(visible); },
                              "Whether the perspective guides (vanishing points, horizon, fan) are shown and snapped to. Not undoable.")
                .def_property("trace_visible", [](const ScriptDocument& d) { return d.get().trace().visible(); },
                              [](const ScriptDocument& d, bool visible) { d.get().setTraceVisible(visible); }, "Not undoable.")
                .def_property("trace_opacity", [](const ScriptDocument& d) { return d.get().trace().opacity(); },
                              [](const ScriptDocument& d, double opacity) { d.get().setTraceOpacity(opacity); },
                              "How see-through the layer paints, 0.05 to 1 (default 0.6). Not undoable; raises for a non-finite number.")
                .def_property("trace_locked", [](const ScriptDocument& d) { return d.get().trace().locked(); },
                              [](const ScriptDocument& d, bool locked) { d.get().setTraceLocked(locked); }, "A locked layer refuses every edit. Not undoable.")

                .def_property("frame_range", [](const ScriptDocument& d) { return std::make_pair(d.get().frameRange().first, d.get().frameRange().last); },
                              [](const ScriptDocument& d, const std::pair<int, int>& range) { d.get().setFrameRange(FrameRange{range.first, range.second}); },
                              "The animation's (first, last) frames, both included ((0, 48) in a new document). One undo step; raises unless 0 <= first < last.")
                .def_property("work_range", [](const ScriptDocument& d) -> py::object {
                    const std::optional<FrameRange> work = d.get().workRange();
                    return work ? py::cast(std::make_pair(work->first, work->last)) : py::none();
                }, [](const ScriptDocument& d, const std::optional<std::pair<int, int>>& range) {
                    d.get().setWorkRange(range ? std::optional<FrameRange>(FrameRange{range->first, range->second}) : std::nullopt);
                }, "(first, last) of the frames playback repeats, as far as they lie inside frame_range, or None. Set None to clear it. Not undoable.")
                .def_property("fps", [](const ScriptDocument& d) { return d.get().frameRate(); },
                              [](const ScriptDocument& d, double rate) { d.get().setFrameRate(rate); },
                              "Frames per second. One undo step; keys keep their times, so their frame numbers change. Raises unless 0 < fps <= 240.")
                .def_property("auto_key", [](const ScriptDocument& d) { return d.get().autoKey(); },
                              [](const ScriptDocument& d, bool on) { d.get().setAutoKey(on); },
                              "While True, an edit of a float parameter that is not keyed keys it at the current time (one driven by an expression is "
                              "changed as before). Not saved, not undoable.")
                .def("key_transforms", [](const ScriptDocument& d, const py::sequence& nodes, const std::string& mode) {
                         return d.get().keyTransforms(refsOf(d.get(), nodes), transformModeArg(mode));
                     }, py::arg("nodes"), py::arg("mode") = "local",
                     "Keys tx, ty, rot, sx, sy and skew of each layer's or group's transform, or of each shape's local transform (made when the shape "
                     "has none), at the current time; with mode='object', of each shape object's own transform instead. Any node of a shape stands "
                     "for the shape; other nodes are skipped. Returns how many transforms gained a key.")
                .def("unkey_transforms", [](const ScriptDocument& d, const py::sequence& nodes, const std::string& mode) {
                         return d.get().unkeyTransforms(refsOf(d.get(), nodes), transformModeArg(mode));
                     }, py::arg("nodes"), py::arg("mode") = "local",
                     "Removes the keys key_transforms makes at the current time (the same mode). Returns how many transforms lost one.")
                .def_property_readonly("anim_layers", [](const ScriptDocument& d) {
                         SketchDocument& doc = d.get();
                         const double fps = doc.network().fps();
                         py::list out;
                         for (const jitnodes::AnimLayer& layer : doc.animLayers()) {
                             py::dict row;
                             row["id"] = layer.id;
                             row["name"] = layer.name;
                             row["mode"] = jitnodes::animLayerModeName(layer.mode);
                             row["weight"] = layer.weight;
                             py::list weightKeys;
                             for (const jitnodes::Keyframe& key : layer.weightKeys) {
                                 weightKeys.append(py::make_tuple(std::round(key.time * fps * 1e6) / 1e6, key.value));
                             }
                             row["weight_keys"] = weightKeys;
                             row["muted"] = layer.muted;
                             row["solo"] = layer.solo;
                             row["locked"] = layer.locked;
                             row["colour"] = doc.animLayerColour(layer.id);
                             out.append(row);
                         }
                         return out;
                     },
                     "The animation layers, bottom first (the base is not a row), each a dict: id, name, mode ('auto', 'replace', 'add', "
                     "'subtract', 'multiply', 'divide', 'min', 'max', 'screen', 'overlay'), weight, weight_keys [(frame, weight)], muted, solo, locked, "
                     "colour (0xRRGGBB).")
                .def("set_anim_layer_colour", [](const ScriptDocument& d, const py::object& layer, const py::object& colour) {
                         std::uint32_t value = 0;
                         if (py::isinstance<py::str>(colour)) {
                             std::string text = colour.cast<std::string>();
                             if (!text.empty() && text[0] == '#') {
                                 text.erase(0, 1);
                             }
                             std::size_t used = 0;
                             try {
                                 value = static_cast<std::uint32_t>(std::stoul(text, &used, 16));
                             } catch (const std::exception&) {
                                 used = 0;
                             }
                             if (text.size() != 6 || used != 6) {
                                 throw std::invalid_argument("a layer colour is '#RRGGBB' or 0xRRGGBB");
                             }
                         } else {
                             value = colour.cast<std::uint32_t>();
                             if (value > 0xFFFFFFu) {
                                 throw std::invalid_argument("a layer colour is '#RRGGBB' or 0xRRGGBB");
                             }
                         }
                         d.get().setAnimLayerColour(layerArg(d.get(), layer), value);
                     }, py::arg("layer"), py::arg("colour"),
                     "The colour the editor shows the layer in: '#RRGGBB' or 0xRRGGBB. Saved with the document; one undo step.")
                .def("duplicate_anim_layer", [](const ScriptDocument& d, const py::object& layer) {
                         return d.get().duplicateAnimLayer(layerArg(d.get(), layer));
                     }, py::arg("layer"),
                     "Copies the layer, directly above it ('Walk copy', the next colour), with every parameter's animation on it; returns the new "
                     "id. One undo step.")
                .def("anim_layer_keys", [](const ScriptDocument& d, const py::object& layer) {
                         return keyTuples(d.get(), d.get().animLayerKeys(layerArg(d.get(), layer)));
                     }, py::arg("layer"),
                     "Every key on the layer, each (node, param, frame, layer): what curvy.timeline.select_keys takes.")
                .def("add_anim_layer", [](const ScriptDocument& d, const std::string& name, const std::string& mode) {
                         const std::optional<jitnodes::AnimLayerMode> found = jitnodes::animLayerModeFromName(mode);
                         if (!found) {
                             throw std::invalid_argument("no layer mode '" + mode + "'");
                         }
                         return d.get().addAnimLayer(name, *found);
                     }, py::arg("name") = "Layer", py::arg("mode") = "auto",
                     "Adds an animation layer at the top (the name made unique) and returns its id. One undo step.")
                .def("add_anim_layer_above", [](const ScriptDocument& d, const py::object& layer, const std::string& name) {
                         return d.get().addAnimLayerAbove(layerArg(d.get(), layer), name);
                     }, py::arg("layer"), py::arg("name") = "Layer",
                     "Adds a layer directly above `layer` (id or name; None or 'Base' for the bottom) and makes it the active layer, as the Anim "
                     "Layers panel's + does; returns its id. One undo step.")
                .def("remove_anim_layer", [](const ScriptDocument& d, const py::object& layer) { d.get().removeAnimLayer(layerArg(d.get(), layer)); },
                     py::arg("layer"), "Removes the layer (id or name) and every parameter's animation on it. One undo step.")
                .def("rename_anim_layer", [](const ScriptDocument& d, const py::object& layer, const std::string& name) {
                         d.get().renameAnimLayer(layerArg(d.get(), layer), name);
                     }, py::arg("layer"), py::arg("name"), "One undo step; raises for an empty name or one another layer has.")
                .def("move_anim_layer", [](const ScriptDocument& d, const py::object& layer, int index) {
                         d.get().moveAnimLayer(layerArg(d.get(), layer), index);
                     }, py::arg("layer"), py::arg("index"), "Moves the layer to `index` in the table (0 the bottom). One undo step.")
                .def_property("active_anim_layer", [](const ScriptDocument& d) { return d.get().activeAnimLayer(); },
                              [](const ScriptDocument& d, const py::object& layer) { d.get().setActiveAnimLayer(layerArg(d.get(), layer)); },
                              "The id of the layer keys and edits go into, 0 the base; set it by id or name (None or 'Base' for the base). One undo "
                              "step. Edits the layer cannot take (locked, muted, weight 0, a mode that cannot reach the value, a layer above "
                              "animating the parameter too) raise RuntimeError with the reason and change nothing.")
                .def("set_anim_layer_mode", [](const ScriptDocument& d, const py::object& layer, const std::string& mode) {
                         const std::optional<jitnodes::AnimLayerMode> found = jitnodes::animLayerModeFromName(mode);
                         if (!found) {
                             throw std::invalid_argument("no layer mode '" + mode + "'");
                         }
                         d.get().setAnimLayerMode(layerArg(d.get(), layer), *found);
                     }, py::arg("layer"), py::arg("mode"), "One undo step.")
                .def("set_anim_layer_weight", [](const ScriptDocument& d, const py::object& layer, float weight) {
                         d.get().setAnimLayerWeight(layerArg(d.get(), layer), weight);
                     }, py::arg("layer"), py::arg("weight"),
                     "The weight (0..1) as a parameter is written: a key at the current time when the weight is keyed or auto_key is on. One undo step.")
                .def("key_anim_layer_weight", [](const ScriptDocument& d, const py::object& layer, float weight) {
                         d.get().keyAnimLayerWeight(layerArg(d.get(), layer), weight);
                     }, py::arg("layer"), py::arg("weight"), "Keys the weight at the current time. One undo step.")
                .def("set_anim_layer_weight_keys", [](const ScriptDocument& d, const py::object& layer, const py::iterable& keys) {
                         SketchDocument& doc = d.get();
                         const double fps = doc.network().fps();
                         std::vector<jitnodes::Keyframe> list;
                         for (const py::handle item : keys) {
                             const py::sequence key = py::reinterpret_borrow<py::sequence>(item);
                             if (key.size() != 2) {
                                 throw std::invalid_argument("a weight key is (frame, weight)");
                             }
                             list.push_back({key[0].cast<double>() / fps, key[1].cast<float>(), jitnodes::KeyInterp::linear});
                         }
                         jitnodes::sortKeyframes(list);
                         doc.setAnimLayerWeightKeys(layerArg(doc, layer), std::move(list));
                     }, py::arg("layer"), py::arg("keys"), "The weight's keys, (frame, weight) each; [] goes back to the plain weight. One undo step.")
                .def("set_anim_layer_muted", [](const ScriptDocument& d, const py::object& layer, bool on) {
                         d.get().setAnimLayerMuted(layerArg(d.get(), layer), on);
                     }, py::arg("layer"), py::arg("muted") = true, "One undo step.")
                .def("set_anim_layer_solo", [](const ScriptDocument& d, const py::object& layer, bool on) {
                         d.get().setAnimLayerSolo(layerArg(d.get(), layer), on);
                     }, py::arg("layer"), py::arg("solo") = true, "One undo step.")
                .def("set_anim_layer_locked", [](const ScriptDocument& d, const py::object& layer, bool on) {
                         d.get().setAnimLayerLocked(layerArg(d.get(), layer), on);
                     }, py::arg("layer"), py::arg("locked") = true, "A locked layer takes no keys. One undo step.")
                .def("merge_anim_layer", [](const ScriptDocument& d, const py::object& layer) {
                         const SketchDocument::MergeResult result = d.get().mergeAnimLayer(layerArg(d.get(), layer));
                         py::dict out;
                         out["into"] = result.into;
                         out["params"] = result.params;
                         out["every_frame"] = result.everyFrame;
                         return out;
                     }, py::arg("layer"),
                     "Folds the layer into the one below it (the base for the bottom one) and removes it, keeping every parameter's result; "
                     "returns {into, params, every_frame}. One undo step; RuntimeError with the reason when it cannot.")
                .def("bake_anim_layer", [](const ScriptDocument& d, const py::object& layer) {
                         const SketchDocument::MergeResult result = d.get().bakeAnimLayer(layerArg(d.get(), layer));
                         py::dict out;
                         out["params"] = result.params;
                         out["every_frame"] = result.everyFrame;
                         return out;
                     }, py::arg("layer"),
                     "Merges the layer down step by step until the base holds the result of it and of every layer below it; returns {params, "
                     "every_frame} over the steps. One undo step; RuntimeError with the reason when any step cannot.")
                .def_property_readonly("output_node", [](const ScriptDocument& d) -> py::object {
                         SketchDocument& doc = d.get();
                         const NodeRef output = doc.outputNode();
                         return output.valid() ? wrapNode(doc, output) : py::none();
                     },
                     "The image output node (imageOut) wired from the render node that render_output writes, or None.")
                .def("ensure_output_node", [](const ScriptDocument& d, const std::string& path) {
                         SketchDocument& doc = d.get();
                         return wrapNode(doc, doc.ensureOutputNode(path));
                     }, py::arg("path"),
                     "output_node, or a new one wired from the render node writing `path` ($F4 is the frame) over the frame range, as one undo step.")
                .def("render_output", [](const ScriptDocument& d, const py::object& node, std::optional<std::string> path,
                                         std::optional<long long> start, std::optional<long long> end, std::optional<long long> step) {
                         SketchDocument& doc = d.get();
                         const NodeRef output = node.is_none() ? doc.outputNode() : refOf(doc, node);
                         if (!output.valid()) {
                             throw std::runtime_error("the document has no output node (see ensure_output_node)");
                         }
                         if (output.scope != 0) {
                             throw std::runtime_error("an output node inside a layer or group cannot be rendered");
                         }
                         RenderOverrides overrides;
                         overrides.path = std::move(path);
                         overrides.start = start;
                         overrides.end = end;
                         overrides.step = step;
                         RenderJob job(doc, output.id, overrides);
                         std::vector<std::string> written;
                         {
                             py::gil_scoped_release released;   // the copy may hold Python nodes, which take the lock to cook
                             written = job.run();
                         }
                         return written;
                     }, py::arg("node") = py::none(), py::kw_only(), py::arg("path") = py::none(), py::arg("start") = py::none(),
                     py::arg("end") = py::none(), py::arg("step") = py::none(),
                     "Renders the output node's frames (start..end every step) to its path from a copy of the graph, so the time and the "
                     "document stay as they are; returns the paths written. path/start/end/step, when given, replace the node's own for this "
                     "render only (the node is not changed). Blocks until done. Not an undo step.")

                .def("keys", [](const ScriptDocument& d, const py::object& node, const std::string& param, const py::object& layer) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         const double fps = doc.network().fps();
                         py::list out;
                         for (const jitnodes::Keyframe& key : keysOnLayer(doc.node(ref), param, layerArg(doc, layer))) {
                             out.append(py::make_tuple(std::round(key.time * fps * 1e6) / 1e6, key.value, interpName(key.interp)));
                         }
                         return out;
                     }, py::arg("node"), py::arg("param"), py::arg("layer") = py::none(),
                     "The keys of a float parameter as (frame, value, interpolation) tuples, in time order; interpolation is 'constant', "
                     "'linear', 'smooth' or 'bezier' (how the segment after the key goes; key_handles has a bezier key's handles). `layer` "
                     "(an animation layer's id or name; None or 'Base' the base) picks the layer whose keys these are; a layer's keys hold its "
                     "own values.")
                .def("animated_layers", [](const ScriptDocument& d, const py::object& node, const std::string& param) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         return animatedLayersOf(doc.networkOf(ref.scope), doc.node(ref), param);
                     }, py::arg("node"), py::arg("param"),
                     "The ids of the animation layers the parameter has keys or an expression on, in the table's order; 0 (the base) first when "
                     "the base is animated.")
                .def("set_key", [](const ScriptDocument& d, const py::object& node, const std::string& param, float value) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         doc.setGraphKey(ref, param, value);
                     }, py::arg("node"), py::arg("param"), py::arg("value"),
                     "Keys the parameter at the current time so it shows `value`, always on the active animation layer (set_param keys a layer "
                     "only when auto_key is on or the parameter is already animated there). One undo step; RuntimeError when the layer "
                     "cannot take it.")
                .def("set_expression", [](const ScriptDocument& d, const py::object& node, const std::string& param, const std::string& text) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         const std::string error = doc.setGraphExpression(ref, param, text);
                         if (!error.empty()) {
                             throw std::runtime_error(error);
                         }
                     }, py::arg("node"), py::arg("param"), py::arg("text"),
                     "Drives the parameter by the expression `text` (the wrangle language's functions, time, frame, ch(\"path\")...); '' "
                     "removes it. One undo step; RuntimeError with the parser's message when it does not parse. On a colour row tied to a "
                     "swatch it unties the row in the same step.")
                .def("reference", [](const ScriptDocument& d, const py::object& node, const std::string& param, const py::object& relativeTo) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         const std::string reference = doc.parameterReference(ref, param);
                         if (relativeTo.is_none()) {
                             return reference;
                         }
                         return doc.referenceFrom(refOf(doc, relativeTo), reference, false);
                     }, py::arg("node"), py::arg("param"), py::arg("relative_to") = py::none(),
                     "The expression that reads the parameter (AN-22, Copy reference): ch(\"/A/G/circle1/circle1_xform/tx\"), from the "
                     "document's root; with relative_to, the shortest relative path from that node instead. Give it to set_expression.")
                .def("tie_swatch", [](const ScriptDocument& d, const py::object& node, const std::string& group, std::size_t palette,
                                      std::size_t index, bool clearAnimation) {
                         SketchDocument& doc = d.get();
                         if (palette >= doc.palettes().size() || index >= doc.palettes()[palette].swatches.size()) {
                             throw py::index_error("no swatch " + std::to_string(index) + " in palette " + std::to_string(palette));
                         }
                         const std::uint32_t link = doc.palettes()[palette].swatches[index].link;
                         if (link == 0) {
                             throw std::runtime_error("the swatch is not linked: only a linked swatch can be tied to");
                         }
                         doc.tieSwatch(refOf(doc, node), group, link, clearAnimation);
                     }, py::arg("node"), py::arg("group"), py::arg("palette"), py::arg("index"), py::arg("clear_animation") = false,
                     "Ties the colour row `group` (such as 'color') of the node to the linked swatch `index` of palette `palette`: the row "
                     "takes its colour as plain values, and later changes of the swatch recolour it. One undo step. A row with keys or an "
                     "expression on a channel raises RuntimeError with the reason unless clear_animation=True, which clears that animation "
                     "in the same step.")
                .def("retime_keys", [](const ScriptDocument& d, const py::iterable& keys, double offset, double factor, double pivot) {
                         SketchDocument& doc = d.get();
                         const double fps = doc.network().fps();
                         return keyTuples(doc, doc.retimeGraphKeys(keyRefsOf(doc, keys), offset / fps, factor, pivot / fps, "Retime Keys"));
                     }, py::arg("keys"), py::arg("offset") = 0.0, py::arg("factor") = 1.0, py::arg("pivot") = 0.0,
                     "Moves and scales keys, each (node, param, frame): a key's new frame is pivot + (frame - pivot) * factor + offset, on the "
                     "nearest whole frame. A key landing on one that does not move replaces it. One undo step; returns the keys where they are now.")
                .def("delete_keys", [](const ScriptDocument& d, const py::iterable& keys) {
                         SketchDocument& doc = d.get();
                         return doc.deleteGraphKeys(keyRefsOf(doc, keys), "Delete Keys");
                     }, py::arg("keys"),
                     "Removes keys, each (node, param, frame), as one undo step; a parameter's last key leaves it a plain number. Returns how many went.")
                .def("set_exposure", [](const ScriptDocument& d, const py::object& node, const std::string& param, int first, int last, float value,
                                        bool held, const py::object& layer) {
                         SketchDocument& doc = d.get();
                         return doc.setGraphExposure(refOf(doc, node), param, first, last, value, held, held ? "Expose" : "Key Frames",
                                                     layerArg(doc, layer));
                     }, py::arg("node"), py::arg("param"), py::arg("first"), py::arg("last"), py::arg("value"), py::arg("held") = true,
                     py::arg("layer") = py::none(),
                     "Gives a parameter `value` over frames first..last, as typing over Xsheet cells does. held: one held key at `first`, the keys "
                     "inside go, and a key at last + 1 keeps what followed. Not held: a key on every frame of the run. One undo step; returns whether "
                     "anything changed. Raises ValueError for last < first or an unknown parameter. `layer` (id or name) writes that animation "
                     "layer's own values; a locked layer raises RuntimeError.")
                .def("set_key_interp", [](const ScriptDocument& d, const py::iterable& keys, const std::string& interp) {
                         SketchDocument& doc = d.get();
                         return doc.setGraphKeyInterp(keyRefsOf(doc, keys), interpFrom(interp), "Key Interpolation");
                     }, py::arg("keys"), py::arg("interp"),
                     "Sets how the segment after each key goes ('constant' holds, 'linear', 'smooth', 'bezier') as one undo step; returns how many "
                     "changed. 'bezier' keeps the segment's shape and gives it handles (see key_handles).")
                .def("ease_keys", [](const ScriptDocument& d, const py::iterable& keys, bool easeIn, bool easeOut, float influence) {
                         SketchDocument& doc = d.get();
                         return doc.easeGraphKeys(keyRefsOf(doc, keys), easeIn, easeOut, influence, "Ease Keys");
                     }, py::arg("keys"), py::arg("ease_in") = true, py::arg("ease_out") = true, py::arg("influence") = 0.5f,
                     "Eases into (ease_in) and / or out of (ease_out) each key, (node, param, frame): the segments on that side become bezier "
                     "and the key's handle there goes flat, reaching `influence` (0..1) of the segment. One undo step; returns how many changed.")
                .def("key_handles", [](const ScriptDocument& d, const py::object& node, const std::string& param, const py::object& layer) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.node(ref).hasFloat(param)) {
                             throw std::invalid_argument("the node has no float parameter '" + param + "'");
                         }
                         const double fps = doc.network().fps();
                         const std::vector<jitnodes::Keyframe>& list = keysOnLayer(doc.node(ref), param, layerArg(doc, layer));
                         py::list out;
                         for (std::size_t i = 0; i < list.size(); ++i) {
                             const jitnodes::KeySlopes slopes = jitnodes::keySlopes(list, i);
                             py::dict handles;
                             handles["frame"] = std::round(list[i].time * fps * 1e6) / 1e6;
                             handles["tangent"] = list[i].tangent == jitnodes::KeyTangent::automatic ? "auto" : "free";
                             handles["in_slope"] = slopes.inSlope / fps;
                             handles["in_influence"] = list[i].inInfluence;
                             handles["out_slope"] = slopes.outSlope / fps;
                             handles["out_influence"] = list[i].outInfluence;
                             out.append(handles);
                         }
                         return out;
                     }, py::arg("node"), py::arg("param"), py::arg("layer") = py::none(),
                     "Each key's bezier handles as a dict: frame, tangent ('free' or 'auto'), in_slope / out_slope (value per frame; an "
                     "'auto' key's worked-out slopes) and in_influence / out_influence (how far the handle reaches, 0..1 of the segment). "
                     "Handles shape a segment only when the key that starts it is 'bezier'. `layer` as in keys.")
                .def("set_key_handles", [](const ScriptDocument& d, const py::iterable& keys, std::optional<float> inSlope, std::optional<float> inInfluence,
                                           std::optional<float> outSlope, std::optional<float> outInfluence, std::optional<std::string> tangent) {
                         SketchDocument& doc = d.get();
                         const float fps = float(doc.network().fps());
                         KeyHandleEdit edit;
                         if (inSlope) {
                             edit.inSlope = *inSlope * fps;
                         }
                         if (outSlope) {
                             edit.outSlope = *outSlope * fps;
                         }
                         edit.inInfluence = inInfluence;
                         edit.outInfluence = outInfluence;
                         if (tangent) {
                             edit.tangent = tangentFrom(*tangent);
                         }
                         return doc.setGraphKeyHandles(keyRefsOf(doc, keys), edit, "Key Handles");
                     }, py::arg("keys"), py::kw_only(), py::arg("in_slope") = py::none(), py::arg("in_influence") = py::none(),
                     py::arg("out_slope") = py::none(), py::arg("out_influence") = py::none(), py::arg("tangent") = py::none(),
                     "Sets the bezier handles of keys, each (node, param, frame); what is left out stays. Slopes in value per frame, "
                     "influences 0..1 (clamped). tangent='auto' works the slopes out from the neighbouring keys and makes the segments on "
                     "both sides bezier; 'free' keeps the stored slopes. One undo step; returns how many changed.")

                .def_property("ruler_origin",[](const ScriptDocument& d) { return std::make_pair(d.get().rulerOrigin().x, d.get().rulerOrigin().y); },
                              [](const ScriptDocument& d, const std::pair<double, double>& origin) { d.get().setRulerOrigin(RulerOrigin{origin.first, origin.second}); },
                              "Where the rulers read zero, an (x, y) pair in points from the page's top left (0, 0 by default). Not undoable; raises for a non-finite number.")

                .def_property_readonly("palettes", [](const ScriptDocument& d) { return d.get().palettes(); }, "Copies of the palettes.")
                .def_property("active_palette", [](const ScriptDocument& d) { return d.get().activePalette(); },
                              [](const ScriptDocument& d, std::size_t index) {
                                  if (index >= d.get().palettes().size()) {
                                      throw std::out_of_range("no such palette");
                                  }
                                  d.get().setActivePalette(index);
                              })
                .def("add_palette", [](const ScriptDocument& d, const std::string& name) { return d.get().addPalette(name); })
                .def("rename_palette", [](const ScriptDocument& d, std::size_t index, const std::string& name) { d.get().renamePalette(index, name); })
                .def("delete_palette", [](const ScriptDocument& d, std::size_t index) { d.get().deletePalette(index); })
                .def("add_swatch", [](const ScriptDocument& d, std::size_t palette, const Swatch& swatch) { return d.get().addSwatch(palette, swatch); })
                .def("replace_swatch", [](const ScriptDocument& d, std::size_t palette, std::size_t index, const Swatch& swatch) {
                    d.get().replaceSwatch(palette, index, swatch);
                })
                .def("delete_swatch", [](const ScriptDocument& d, std::size_t palette, std::size_t index) { d.get().deleteSwatch(palette, index); })

                .def("can_undo", [](const ScriptDocument& d) { return d.get().undoStack().canUndo(); })
                .def("can_redo", [](const ScriptDocument& d) { return d.get().undoStack().canRedo(); })
                .def_property_readonly("undo_description", [](const ScriptDocument& d) { return d.get().undoStack().undoDescription(); },
                                       "The name of the step Ctrl+Z would undo (\"Move\", \"Nudge\", ...); empty when there is none.")
                .def("undo", [](const ScriptDocument& d) {
                    HistoryChange change(*d.guard());
                    d.get().undoStack().undo();
                })
                .def("redo", [](const ScriptDocument& d) {
                    HistoryChange change(*d.guard());
                    d.get().undoStack().redo();
                });
        }

    }

    namespace {

        struct Dispatch {
            std::mutex mutex;
            MainThreadPoster poster;
            std::thread::id mainThread;
            std::atomic<bool> aborting{false};
            ScriptProgress progress;
        };

        Dispatch& dispatch() {
            static Dispatch instance;
            return instance;
        }

        // One call a script thread hands to the main thread. The pointers belong to the waiting thread, which stays blocked until the
        // call finished or was abandoned before it started, so the main thread never sees them after that.
        struct MainCall {
            std::mutex mutex;
            std::condition_variable finishedCondition;
            bool started = false;
            bool finished = false;
            bool abandoned = false;
            bool failed = false;
            PyObject* function = nullptr;
            PyObject* args = nullptr;
            PyObject* kwargs = nullptr;
            // Only touched with the GIL held.
            py::object result;
            py::object error;
        };

        void runMainCall(MainCall& call) {
            {
                std::lock_guard<std::mutex> lock(call.mutex);
                if (call.abandoned) {
                    return;
                }
                call.started = true;
            }
            {
                py::gil_scoped_acquire gil;
                try {
                    const py::object function = py::reinterpret_borrow<py::object>(call.function);
                    const py::args args = py::reinterpret_borrow<py::args>(call.args);
                    const py::kwargs kwargs = py::reinterpret_borrow<py::kwargs>(call.kwargs);
                    call.result = function(*args, **kwargs);
                } catch (py::error_already_set& e) {
                    call.failed = true;
                    call.error = e.value();
                }
            }
            {
                std::lock_guard<std::mutex> lock(call.mutex);
                call.finished = true;
            }
            call.finishedCondition.notify_all();
        }

        py::object callOnMain(const py::object& function, const py::args& args, const py::kwargs& kwargs) {
            Dispatch& state = dispatch();
            MainThreadPoster poster;
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                poster = state.poster;
            }
            if (!poster || std::this_thread::get_id() == state.mainThread) {
                return function(*args, **kwargs);
            }

            auto call = std::make_shared<MainCall>();
            call->function = function.ptr();
            call->args = args.ptr();
            call->kwargs = kwargs.ptr();
            {
                py::gil_scoped_release release;
                poster([call]() { runMainCall(*call); });
                std::unique_lock<std::mutex> lock(call->mutex);
                while (!call->finished) {
                    call->finishedCondition.wait_for(lock, std::chrono::milliseconds(20));
                    if (!call->finished && !call->started && state.aborting.load()) {
                        call->abandoned = true;
                        break;
                    }
                }
            }
            if (call->abandoned) {
                PyErr_SetString(py::module_::import("curvy").attr("Cancelled").ptr(), "the window is closing");
                throw py::error_already_set();
            }
            if (call->failed) {
                py::object error = std::move(call->error);
                PyErr_SetObject(reinterpret_cast<PyObject*>(Py_TYPE(error.ptr())), error.ptr());
                throw py::error_already_set();
            }
            return std::move(call->result);
        }

        py::object guarded(const py::object& original) {
            if (original.is_none()) {
                return original;
            }
            return py::cpp_function([original](const py::args& args, const py::kwargs& kwargs) { return callOnMain(original, args, kwargs); });
        }

        // Replaces every method and property of a class with one that runs on the main thread (see setScriptMainThreadPoster). The
        // constructor and the other construction and pickling hooks stay: they touch nothing shared.
        void guardClass(const py::object& cls) {
            py::module_ builtins = py::module_::import("builtins");
            const py::object propertyType = builtins.attr("property");
            const py::list members = builtins.attr("list")(cls.attr("__dict__").attr("items")());
            for (const py::handle item : members) {
                const py::tuple pair = py::reinterpret_borrow<py::tuple>(item);
                const std::string name = pair[0].cast<std::string>();
                const py::object value = py::reinterpret_borrow<py::object>(pair[1]);
                if (name == "__init__" || name == "__new__" || name == "__del__" || name == "__getstate__" || name == "__setstate__") {
                    continue;
                }
                if (py::isinstance(value, propertyType)) {
                    cls.attr(name.c_str()) = propertyType(guarded(value.attr("fget")), guarded(value.attr("fset")), guarded(value.attr("fdel")),
                                                          value.attr("__doc__"));
                } else if (std::string(py::str(py::type::of(value).attr("__name__"))) == "instancemethod") {
                    const std::string doc = value.attr("__doc__").is_none() ? std::string() : value.attr("__doc__").cast<std::string>();
                    cls.attr(name.c_str()) = py::cpp_function(
                        [value](const py::args& args, const py::kwargs& kwargs) { return callOnMain(value, args, kwargs); },
                        py::name(name.c_str()), py::is_method(cls), py::doc(doc.c_str()));
                }
            }
        }

    }

    void setScriptMainThreadPoster(MainThreadPoster poster) {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.poster = std::move(poster);
    }

    bool hasScriptMainThreadPoster() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        return static_cast<bool>(state.poster);
    }

    namespace {

        std::mutex& fileHookMutex() {
            static std::mutex instance;
            return instance;
        }

        ScriptDocumentFileHook& fileHook() {
            static ScriptDocumentFileHook instance;
            return instance;
        }

        void notifyFileHook(bool contentReplaced) {
            ScriptDocumentFileHook hook;
            {
                std::lock_guard<std::mutex> lock(fileHookMutex());
                hook = fileHook();
            }
            if (hook) {
                hook(contentReplaced);
            }
        }

    }

    void setScriptDocumentFileHook(ScriptDocumentFileHook hook) {
        std::lock_guard<std::mutex> lock(fileHookMutex());
        fileHook() = std::move(hook);
    }

    void setScriptDispatchAborting(bool aborting) {
        dispatch().aborting = aborting;
    }

    ScriptProgress scriptProgress() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        return state.progress;
    }

    void resetScriptProgress() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.progress = ScriptProgress();
    }

    namespace {

        ScriptCommandHost*& commandHost() {
            static ScriptCommandHost* host = nullptr;
            return host;
        }

        ScriptCommandHost& requireCommandHost() {
            ScriptCommandHost* host = commandHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's commands are not available here");
            }
            return *host;
        }

        const CommandRegistry::Entry& requireCommand(ScriptCommandHost& host, const std::string& id) {
            const CommandRegistry::Entry* entry = host.commandRegistry().find(id);
            if (entry == nullptr) {
                throw std::invalid_argument("no command '" + id + "'");
            }
            return *entry;
        }

        // The context a call without one means: where the command's first key is bound, "global" for a command with no key.
        std::string defaultContext(ScriptCommandHost& host, const std::string& id) {
            const std::vector<KeyMap::Binding> bindings = host.keyMap().bindingsFor(id);
            return bindings.empty() ? std::string("global") : bindings.front().context;
        }

        void requireContext(const std::string& context) {
            const std::vector<std::string>& known = KeyMap::contexts();
            if (std::find(known.begin(), known.end(), context) == known.end()) {
                std::string list;
                for (const std::string& name : known) {
                    list += (list.empty() ? "" : ", ") + name;
                }
                throw std::invalid_argument("unknown context '" + context + "' (one of " + list + ")");
            }
        }

        std::vector<std::string> keyNames(const std::vector<KeyMap::Key>& keys) {
            std::vector<std::string> names;
            for (const KeyMap::Key& key : keys) {
                names.push_back(KeyMap::formatKey(key));
            }
            return names;
        }

        // One command as a script sees it: a plain value, a snapshot taken by list() / get().
        struct ScriptCommand {
            std::string id, title, category, label;
            bool enabled = true;
            std::optional<bool> checked;   // None: not a switch
            std::map<std::string, std::vector<std::string>> shortcuts;   // context -> keys
        };

        ScriptCommand describeCommand(ScriptCommandHost& host, const CommandRegistry::Entry& entry) {
            ScriptCommand command;
            command.id = entry.id;
            command.title = entry.title;
            command.category = entry.category;
            command.label = entry.label ? entry.label() : std::string();
            if (entry.checked) {
                command.checked = entry.checked();
            }
            command.enabled = host.commandRegistry().enabled(entry.id);
            for (const KeyMap::Binding& binding : host.keyMap().bindingsFor(entry.id)) {
                command.shortcuts[binding.context].push_back(KeyMap::formatKey(binding.key));
            }
            return command;
        }

        // Looked up when needed: a module object captured by a function that outlives the interpreter would be released too late.
        py::object scriptCommandModule() {
            return py::module_::import("sys").attr("modules")["curvy.commands"];
        }

        // One entry of curvy.input.assets().
        struct ScriptInputAsset {
            std::string name;
            std::string label;
            int version = 0;
            std::string source;
        };

        py::dict strokeAttributes(const ScriptStroke& stroke) {
            const jitnodes::GeometryHandle geometry = stroke.geometry();
            py::dict result;
            for (const auto& entry : geometry->attribs(jitnodes::AttribClass::point)) {
                if (entry.second.type() != jitnodes::AttribType::float32) {
                    continue;
                }
                py::array_t<float> column(static_cast<py::ssize_t>(geometry->pointCount()));
                float* out = column.mutable_data();
                for (std::size_t i = 0; i < geometry->pointCount(); ++i) {
                    out[i] = entry.second.floats()[i];
                }
                result[py::str(entry.first)] = column;
            }
            return result;
        }

        void bindInput(py::module_& curvy) {
            py::module_ input = py::module_::import("types").attr("ModuleType")("curvy.input");
            input.attr("__doc__") = "Pen and mouse strokes with their input attributes, and the input assets that turn them into the points a shape is made from.";
            py::module_::import("sys").attr("modules")["curvy.input"] = input;
            curvy.attr("input") = input;

            py::class_<ScriptInputAsset>(input, "InputAsset", "One installed input asset (a copy). `name` is its node type; pass it to process() or Object.add_stroke().")
                .def_readonly("name", &ScriptInputAsset::name)
                .def_readonly("label", &ScriptInputAsset::label)
                .def_readonly("version", &ScriptInputAsset::version)
                .def_readonly("source", &ScriptInputAsset::source)
                .def("__repr__", [](const ScriptInputAsset& a) { return "InputAsset('" + a.name + "')"; });

            py::class_<ScriptStroke>(input, "Stroke",
                                     "The samples of one stroke (a copy that touches no document), and, after process(), what an input asset made of it. "
                                     "attributes() gives every point attribute as a NumPy float32 array: x, y, t (seconds from the start), s (arc length), "
                                     "pressure, w (width profile), tiltX, tiltY, twist, vx, vy, speed, ax, ay, accel, heading, and whatever an asset added.")
                .def(py::init([]() { return ScriptStroke(); }))
                .def_static("from_arrays", [](const std::vector<double>& x, const std::vector<double>& y, const std::optional<std::vector<double>>& t,
                                              const std::optional<std::vector<double>>& pressure, const std::optional<std::vector<double>>& tiltX,
                                              const std::optional<std::vector<double>>& tiltY, const std::optional<std::vector<double>>& twist) {
                                if (x.size() != y.size()) {
                                    throw std::invalid_argument("x and y must be the same length");
                                }
                                for (const auto* column : {&t, &pressure, &tiltX, &tiltY, &twist}) {
                                    if (column->has_value() && (*column)->size() != x.size()) {
                                        throw std::invalid_argument("every array must be as long as x");
                                    }
                                }
                                ScriptStroke stroke;
                                for (std::size_t i = 0; i < x.size(); ++i) {
                                    InputSample s;
                                    s.x = x[i];
                                    s.y = y[i];
                                    s.time = t ? (*t)[i] : double(i) / 120.0;
                                    if (pressure) {
                                        s.pressure = float((*pressure)[i]);
                                        s.hasPressure = true;
                                        s.pen = true;
                                    }
                                    if (tiltX || tiltY) {
                                        s.tiltX = tiltX ? float((*tiltX)[i]) : 0.0f;
                                        s.tiltY = tiltY ? float((*tiltY)[i]) : 0.0f;
                                        s.hasTilt = true;
                                        s.pen = true;
                                    }
                                    if (twist) {
                                        s.twist = float((*twist)[i]);
                                        s.pen = true;
                                    }
                                    stroke.data.samples.push_back(s);
                                }
                                return stroke;
                            }, py::arg("x"), py::arg("y"), py::arg("t") = py::none(), py::arg("pressure") = py::none(), py::arg("tilt_x") = py::none(),
                            py::arg("tilt_y") = py::none(), py::arg("twist") = py::none(),
                            "A stroke from arrays of document coordinates (lists or NumPy arrays). `t` is seconds (default 120 samples a second); giving pressure, "
                            "tilt or twist makes it a pen stroke. ValueError when the arrays differ in length.")
                .def("__len__", [](const ScriptStroke& s) { return s.data.size(); })
                .def_property_readonly("duration", [](const ScriptStroke& s) { return s.data.duration(); }, "Seconds from the first sample to the last.")
                .def_property_readonly("length", [](const ScriptStroke& s) { return s.data.length(); }, "Length of the polyline through the samples, in points.")
                .def_property_readonly("pen", [](const ScriptStroke& s) { return s.data.pen(); }, "True when any sample came from a pen.")
                .def_property_readonly("processed", [](const ScriptStroke& s) { return bool(s.processed); },
                                       "True after process(): attributes() then describes the asset's output instead of the raw samples.")
                .def("attributes", [](const ScriptStroke& s) { return strokeAttributes(s); },
                     "Every point attribute as {name: float32 array}. Needs NumPy.")
                .def("__repr__", [](const ScriptStroke& s) {
                    return "Stroke(" + std::to_string(s.data.size()) + " samples" + (s.processed ? ", processed" : "") + ")";
                });

            input.def("attributes", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> all;
                for (const AttributeSpec& spec : InputAttributePipeline::standard().outputs()) {
                    all.emplace_back(spec.name, spec.unit, spec.description);
                }
                return all;
            }, "The attributes a recorded stroke carries, as (name, unit, description).");
            input.def("assets", []() {
                std::vector<ScriptInputAsset> found;
                for (const jitnodes::AssetEntry& entry : userassetlibrary::list()) {
                    found.push_back({entry.name, entry.label, entry.version, entry.source});
                }
                return found;
            }, "The installed input assets (category Input, first input is the stroke) as InputAsset objects.");
            py::module_ library = py::module_::import("types").attr("ModuleType")("curvy.input.library");
            library.attr("__doc__") = "The user's input asset library folder: copy and restore assets. Publishing a subnet and reverting one are doc.assets.publish_input and revert_input.";
            py::module_::import("sys").attr("modules")["curvy.input.library"] = library;
            input.attr("library") = library;
            library.def("folder", []() { return userassetlibrary::activeUserFolder().u8string(); },
                        "The folder the input assets are kept in ('' when there is no editor window).");
            library.def("duplicate", [](const std::string& asset, const std::string& newName) {
                const std::filesystem::path& folder = userassetlibrary::activeUserFolder();
                if (folder.empty()) {
                    throw std::runtime_error("the input asset library folder is not known (no editor window)");
                }
                const std::string problem = userassetlibrary::duplicate(asset, newName, folder);
                if (!problem.empty()) {
                    throw std::invalid_argument(problem);
                }
            }, py::arg("asset"), py::arg("new_name"),
               "Copies the installed input asset as a new one (its own file in the library folder, version 1) and installs it. ValueError when the asset is not installed or the new name is taken or invalid.");
            library.def("restore_default", [](const std::string& asset) {
                if (userassetlibrary::activeUserFolder().empty() ||
                    !userassetlibrary::restoreDefault(userassetlibrary::activeShippedFolder(), userassetlibrary::activeUserFolder(), asset)) {
                    throw std::invalid_argument("there is no shipped input asset called '" + asset + "'");
                }
            }, py::arg("asset"), "Puts the shipped version of a built-in input asset back over the user's copy and installs it. ValueError when no shipped one has that name.");

            input.def("test_strokes", []() { return teststrokes::names(); },
                      "The names of the made-up strokes the library's test strip uses ('Slow curve', 'Quick flick', 'Circle, mouse', 'Synthetic ramp').");
            input.def("test_stroke", [](const std::string& name) {
                ScriptStroke result;
                result.data = teststrokes::make(name);
                if (result.data.empty()) {
                    throw std::invalid_argument("there is no test stroke called '" + name + "'");
                }
                return result;
            }, py::arg("name"), "One of the made-up test strokes as a Stroke (with time, and pressure except the mouse one). ValueError for an unknown name.");

            input.def("process", [](const ScriptStroke& stroke, const std::string& asset) {
                if (stroke.data.size() < 2) {
                    throw std::invalid_argument("a stroke needs at least two samples");
                }
                ScriptStroke result;
                result.data = stroke.data;
                jitnodes::GeometryHandle raw = InputAttributePipeline::standard().build(stroke.data);
                if (asset.empty()) {
                    result.processed = raw;
                    return result;
                }
                if (!jitnodes::NodeRegistry::instance().has(asset)) {
                    throw std::invalid_argument("the input asset '" + asset + "' is not installed");
                }
                jitnodes::Network net(1);
                const jitnodes::NodeId source = net.addNode("geometry", "stroke");
                net.node(source).setGeometryParam("geometry", raw);
                const jitnodes::NodeId instance = net.addNode(asset, "input");
                net.connect(source, instance);
                result.processed = net.cook(instance);
                return result;
            }, py::arg("stroke"), py::arg("asset") = "",
               "Runs the stroke through an input asset (by node type) on a scratch graph and returns a new Stroke whose attributes() are the asset's output; "
               "the document is not touched. With no asset it just computes the standard attributes. ValueError for an asset that is not installed.");
        }

        void bindCommands(py::module_& curvy) {
            py::module_ commands = py::module_::import("types").attr("ModuleType")("curvy.commands");
            commands.attr("__doc__") = "The editor's commands (the things its rings, menus and keys run) and their keyboard shortcuts.";
            py::module_::import("sys").attr("modules")["curvy.commands"] = commands;
            curvy.attr("commands") = commands;

            py::class_<ScriptCommand>(commands, "Command", "One editor command (a snapshot). `id` is its stable name ('tool.traceArc'), `shortcuts` maps a context to its key names.")
                .def_readonly("id", &ScriptCommand::id)
                .def_readonly("title", &ScriptCommand::title)
                .def_readonly("category", &ScriptCommand::category)
                .def_readonly("label", &ScriptCommand::label,
                              "What a ring slot running this command shows now, when the command reports it (the timeline's Curves / Keys); '' when it does not.")
                .def_readonly("enabled", &ScriptCommand::enabled)
                .def_readonly("checked", &ScriptCommand::checked,
                              "For a switch (Snapping on / off), whether it is on now: a ring shows it green with a tick. None for a command that is not a switch.")
                .def_readonly("shortcuts", &ScriptCommand::shortcuts)
                .def("__repr__", [](const ScriptCommand& c) { return "Command('" + c.id + "')"; });

            commands.def("list", [](const std::optional<std::string>& search) {
                ScriptCommandHost& host = requireCommandHost();
                std::vector<ScriptCommand> result;
                for (const CommandRegistry::Entry* entry : host.commandRegistry().search(search.value_or(std::string()))) {
                    result.push_back(describeCommand(host, *entry));
                }
                return result;
            }, py::arg("search") = py::none(),
               "Every command, in registration order, as Command objects. `search` keeps those whose id, title or category contains every word (case-insensitive).");
            commands.def("get", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                return describeCommand(host, requireCommand(host, id));
            }, py::arg("id"), "The Command with this id; ValueError if there is none.");
            commands.def("run", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                if (id == "edit.undo" || id == "edit.redo") {
                    throw std::invalid_argument("use doc.undo() / doc.redo() from a script: the run's undo step is kept as one");
                }
                if (!host.runCommand(id)) {
                    throw std::runtime_error("the command '" + id + "' is not available right now");
                }
            }, py::arg("id"),
               "Runs a command as if its key had been pressed. ValueError for an unknown id; RuntimeError when the command is disabled (no document, for example).");
            commands.def("contexts", []() { return KeyMap::contexts(); },
                         "The contexts a shortcut can belong to: 'global', 'canvas', 'trace', 'graph', 'textInput', 'ring'. A key counts in its context and the ones below it.");
            commands.def("shortcut", [](const std::string& id, const std::optional<std::string>& context) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                const std::string where = context.value_or(defaultContext(host, id));
                requireContext(where);
                return keyNames(host.keyMap().keysFor(id, where));
            }, py::arg("id"), py::arg("context") = py::none(),
               "The key names of a command in one context, e.g. ['Ctrl+Y', 'Ctrl+Shift+Z']. Without a context, the one the command's first key is bound in ('global' when it has none).");
            commands.def("set_shortcut", [](const std::string& id, const py::object& keys, const std::optional<std::string>& context) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                const std::string where = context.value_or(defaultContext(host, id));
                requireContext(where);
                std::vector<std::string> names;
                if (py::isinstance<py::str>(keys)) {
                    if (!keys.cast<std::string>().empty()) {
                        names.push_back(keys.cast<std::string>());
                    }
                } else if (!keys.is_none()) {
                    names = keys.cast<std::vector<std::string>>();
                }
                std::vector<KeyMap::Key> parsed;
                for (const std::string& name : names) {
                    KeyMap::Key key;
                    if (!KeyMap::parseKey(name, key)) {
                        throw std::invalid_argument("'" + name + "' is not a key that can be assigned (Esc, Space and a modifier alone cannot)");
                    }
                    parsed.push_back(key);
                }
                if (!host.keyMap().setKeys(id, where, parsed)) {
                    throw std::invalid_argument("could not set the shortcut of '" + id + "'");
                }
                host.keyMapChanged();
            }, py::arg("id"), py::arg("keys"), py::arg("context") = py::none(),
               "Replaces the keys of a command in one context with `keys` (one name or a list, e.g. 'Ctrl+K'); '' or [] unbinds it there. The change is saved in keymap.json5. ValueError for an unknown command or context, or a key that cannot be assigned.");
            commands.def("reset", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                host.keyMap().reset(id);
                host.keyMapChanged();
            }, py::arg("id"), "Puts the command's shortcuts back to the defaults, in every context.");
            commands.attr("_callbacks") = py::dict();
            commands.def("register", [](const std::string& id, const std::string& title, const py::object& callback, const std::string& category,
                                                const std::string& shortcut, const std::string& context) {
                ScriptCommandHost& host = requireCommandHost();
                if (id.empty() || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '.' || c == '_' || c == '-'; })) {
                    throw std::invalid_argument("a command id is letters, digits, '.', '_' and '-' (like 'my.sortLayers')");
                }
                if (!PyCallable_Check(callback.ptr())) {
                    throw std::invalid_argument("the callback must be callable");
                }
                requireContext(context);
                if (!shortcut.empty()) {
                    KeyMap::Key key;
                    if (!KeyMap::parseKey(shortcut, key)) {
                        throw std::invalid_argument("'" + shortcut + "' is not a key that can be assigned (Esc, Space and a modifier alone cannot)");
                    }
                    if (!KeyMap::allowedIn(context, key)) {
                        throw std::invalid_argument("'" + shortcut + "' needs Ctrl or Alt in the '" + context + "' context: a bare key would fire while typing");
                    }
                }
                const std::string error = host.addScriptCommand(id, title, category, context, shortcut);
                if (!error.empty()) {
                    throw std::invalid_argument(error);
                }
                scriptCommandModule().attr("_callbacks")[py::str(id)] = callback;
                host.keyMapChanged();
            }, py::arg("id"), py::arg("title"), py::arg("callback"), py::arg("category") = "Script", py::arg("shortcut") = "", py::arg("context") = "canvas",
               "Adds your own command to the editor: `callback(doc)` runs, as a script run (one undo step), when the command is chosen from the palette (Ctrl+Shift+P), the Keyboard settings or its shortcut. `shortcut` ('Ctrl+K') is the default key in `context` (default 'canvas'; 'global' and 'textInput' keys need Ctrl or Alt); the user can change it on the Keyboard page. Registering the same id again replaces the command; an id that belongs to a built-in command raises ValueError. The command lasts until the editor closes: run the script again to bring it back.");
            commands.def("unregister", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                const std::string error = host.removeScriptCommand(id);
                if (!error.empty()) {
                    throw std::invalid_argument(error);
                }
                py::dict callbacks = scriptCommandModule().attr("_callbacks");
                if (callbacks.contains(py::str(id))) {
                    PyDict_DelItemString(callbacks.ptr(), id.c_str());
                }
                host.keyMapChanged();
            }, py::arg("id"),
               "Removes a command a script added with register(), with its shortcut. Keys the user set for it on the Keyboard page are kept and come back if it is registered again. ValueError for an unknown id or a built-in command.");
            commands.def("_invoke", [](const std::string& id, const py::object& doc) {
                const py::dict callbacks = scriptCommandModule().attr("_callbacks");
                if (!callbacks.contains(py::str(id))) {
                    throw std::invalid_argument("no script command '" + id + "'");
                }
                callbacks[py::str(id)](doc);
            }, py::arg("id"), py::arg("doc"), "Used by the editor to run a registered command's callback.");
            for (const char* name : {"list", "get", "run", "contexts", "shortcut", "set_shortcut", "reset", "register", "unregister"}) {
                commands.attr(name) = guarded(commands.attr(name));
            }
        }

        ScriptRings*& ringsHost() {
            static ScriptRings* host = nullptr;
            return host;
        }

        ScriptRings& requireRings() {
            ScriptRings* host = ringsHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's ring menus are not available here");
            }
            return *host;
        }

        // One ring as a script sees it: a snapshot. A gap is None in slots.
        struct ScriptRingSlot {
            std::string label, key, command, options;
        };

        struct ScriptRing {
            std::string id, title, caption, hub, openAt, dynamic;
            int bottomSlot = -1;
            bool overridden = false;
            bool user = false;
            py::list slots;
        };

        ScriptRing describeRing(const RingSet& set, const RadialRing& ring) {
            ScriptRing result;
            result.id = ring.id;
            result.title = ring.title;
            result.caption = ring.caption;
            result.hub = ring.hubCommand;
            result.openAt = ring.openAtParent ? "parent" : "pointer";
            result.dynamic = ring.dynamic;
            result.bottomSlot = ring.bottomSlot;
            result.overridden = set.isOverridden(ring.id);
            result.user = set.isUserRing(ring.id);
            for (const RadialSlot& slot : ring.slots) {
                if (slot.isGap()) {
                    result.slots.append(py::none());
                } else {
                    result.slots.append(py::cast(ScriptRingSlot{slot.label, slot.key, slot.command, slot.optionsCommand}));
                }
            }
            return result;
        }

        void requireDone(const std::string& error) {
            if (!error.empty()) {
                throw std::invalid_argument(error);
            }
        }

        void bindRings(py::module_& curvy) {
            py::module_ rings = py::module_::import("types").attr("ModuleType")("curvy.rings");
            rings.attr("__doc__") = "The editor's ring menus: the shipped rings with your changes on top. Changes are saved in rings.json5 next to the settings.";
            py::module_::import("sys").attr("modules")["curvy.rings"] = rings;
            curvy.attr("rings") = rings;

            py::class_<ScriptRingSlot>(rings, "Slot", "One slot of a ring (a snapshot): its label, key (one capital letter or digit, '' for none), command and option-box command.")
                .def_readonly("label", &ScriptRingSlot::label)
                .def_readonly("key", &ScriptRingSlot::key)
                .def_readonly("command", &ScriptRingSlot::command)
                .def_readonly("options", &ScriptRingSlot::options)
                .def("__repr__", [](const ScriptRingSlot& s) { return "Slot('" + s.label + "', '" + s.command + "')"; });
            py::class_<ScriptRing>(rings, "Ring",
                                   "One ring menu (a snapshot). `id` is also the command that opens it ('ring.create'); `slots` lists its slots clockwise from the top, "
                                   "a gap as None; `overridden` is True when you changed it.")
                .def_readonly("id", &ScriptRing::id)
                .def_readonly("title", &ScriptRing::title, "The hub's name; '{node}' and '{timeline}' are filled in when the ring opens.")
                .def_readonly("caption", &ScriptRing::caption, "What the hub's '...' says it opens.")
                .def_readonly("hub", &ScriptRing::hub, "The command tapping the hub runs.")
                .def_readonly("open_at", &ScriptRing::openAt, "'pointer', or 'parent': where the ring that opened it opened.")
                .def_readonly("dynamic", &ScriptRing::dynamic,
                              "'assets' for a ring whose slots the editor adds each time it opens (the installed assets, recent first), else ''.")
                .def_readonly("bottom_slot", &ScriptRing::bottomSlot, "The slot turned to the bottom; -1 leaves slot 0 at the top.")
                .def_readonly("overridden", &ScriptRing::overridden)
                .def_readonly("user", &ScriptRing::user, "True for a ring of your own (add_ring), False for one the editor ships.")
                .def_readonly("slots", &ScriptRing::slots)
                .def("__repr__", [](const ScriptRing& r) { return "Ring('" + r.id + "')"; });

            rings.def("list", []() {
                const RingSet& set = requireRings().ringSet();
                std::vector<ScriptRing> result;
                for (const RadialRing& ring : set.rings()) {
                    result.push_back(describeRing(set, ring));
                }
                return result;
            }, "Every ring, as Ring objects, your changes applied.");
            rings.def("get", [](const std::string& id, bool shipped) {
                const RingSet& set = requireRings().ringSet();
                const RadialRing* ring = shipped ? set.findDefault(id) : set.find(id);
                if (ring == nullptr) {
                    throw std::invalid_argument("there is no ring '" + id + "'");
                }
                return describeRing(set, *ring);
            }, py::arg("id"), py::arg("shipped") = false,
               "The Ring with this id, your changes applied; with shipped=True as the editor ships it. ValueError if there is none.");
            rings.def("set_slot", [](const std::string& ring, int index, const std::optional<std::string>& command, const std::string& label,
                                     const std::string& key, const std::string& options) {
                ScriptRings& host = requireRings();
                RadialSlot slot;
                if (command && !command->empty()) {
                    slot = RadialSlot{label, key, *command, options};
                }
                requireDone(host.ringSet().setSlot(ring, index, slot));
                host.ringsChanged();
            }, py::arg("ring"), py::arg("index"), py::arg("command") = py::none(), py::arg("label") = "", py::arg("key") = "", py::arg("options") = "",
               "Replaces slot `index` (0 is the top, then clockwise) of a ring. No command makes the slot a gap, so the other slots keep their directions; "
               "an index past the last slot adds slots. `key` is one capital letter or digit not used by another slot of the ring. "
               "Setting what the shipped ring has drops your change. ValueError for an unknown ring, an index outside 0 to 11, or a bad or taken key.");
            rings.def("set_ring", [](const std::string& ring, const std::optional<std::string>& title, const std::optional<std::string>& caption,
                                     const std::optional<std::string>& hub) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().setRing(ring, title, caption, hub));
                host.ringsChanged();
            }, py::arg("ring"), py::arg("title") = py::none(), py::arg("caption") = py::none(), py::arg("hub") = py::none(),
               "Changes a ring's hub: its title, caption and the command tapping it runs. Arguments left None are left as they are. ValueError for an unknown ring.");
            rings.def("add_ring", [](const std::string& id, const std::optional<std::string>& title, const std::string& caption, const std::string& hub,
                                     const std::optional<std::string>& copyOf) {
                ScriptRings& host = requireRings();
                RadialRing ring;
                if (copyOf) {
                    const RadialRing* original = host.ringSet().find(*copyOf);
                    if (original == nullptr) {
                        throw std::invalid_argument("there is no ring '" + *copyOf + "'");
                    }
                    ring = *original;
                    ring.openAtParent = false;
                    ring.bottomSlot = -1;
                }
                ring.id = id;
                ring.title = title.value_or(copyOf ? ring.title : id.substr(std::min<std::size_t>(5, id.size())));
                if (!copyOf || !caption.empty()) {
                    ring.caption = caption;
                }
                if (!copyOf || !hub.empty()) {
                    ring.hubCommand = hub;
                }
                requireDone(host.ringSet().addRing(ring));
                host.ringsChanged();
            }, py::arg("id"), py::arg("title") = py::none(), py::arg("caption") = "", py::arg("hub") = "", py::arg("copy_of") = py::none(),
               "Adds a ring of your own, with no slots, or with copy_of a copy of that ring's slots and hub. Its id ('ring.mine') is also the command "
               "that opens it; put that command in a slot or a context to reach it. ValueError for an id that is not ring.* or is taken.");
            rings.def("remove_ring", [](const std::string& id) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().removeRing(id));
                host.ringsChanged();
            }, py::arg("id"),
               "Removes a ring of your own; slots that opened it become gaps and a context that opened it opens its shipped ring again. "
               "ValueError for a shipped ring (use reset) or an unknown one.");
            rings.def("contexts", []() { return requireRings().ringSet().contextRings(); },
                      "Which ring each place opens: {context: ring id}. The contexts, in the order the editor checks them: 'timeline', 'node', "
                      "'noDocument', 'tracing', 'overShape', 'page', 'workspace'.");
            rings.def("set_context", [](const std::string& context, const std::string& ring) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().setContext(context, ring));
                host.ringsChanged();
            }, py::arg("context"), py::arg("ring"), "Makes `context` open another ring. ValueError for an unknown context or ring.");
            rings.def("reset", [](const std::string& ring) {
                ScriptRings& host = requireRings();
                if (host.ringSet().findDefault(ring) == nullptr && !host.ringSet().isOverridden(ring)) {
                    throw std::invalid_argument("there is no ring '" + ring + "'");
                }
                host.ringSet().reset(ring);
                host.ringsChanged();
            }, py::arg("ring"), "Puts one ring back as the editor ships it. ValueError for an unknown ring.");
            rings.def("reset_context", [](const std::string& context) {
                ScriptRings& host = requireRings();
                const std::vector<std::string>& known = RingSet::contexts();
                if (std::find(known.begin(), known.end(), context) == known.end()) {
                    throw std::invalid_argument("unknown context '" + context + "'");
                }
                host.ringSet().resetContext(context);
                host.ringsChanged();
            }, py::arg("context"), "Makes a context open the ring the editor ships for it.");
            rings.def("reset_all", []() {
                ScriptRings& host = requireRings();
                host.ringSet().resetAll();
                host.ringsChanged();
            }, "Puts every ring and context back as the editor ships them (what the rings.resetAll command does).");
            rings.def("problems", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const RingSet::Problem& problem : requireRings().ringSet().problems()) {
                    result.emplace_back(problem.ring, problem.message, problem.warning ? "warning" : "error");
                }
                return result;
            }, "What reading the ring files found, as (ring id or '', message, 'error' or 'warning').");
            rings.def("import_file", [](const std::string& path) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().importOverrides(path));
                host.ringsChanged();
            }, py::arg("path"),
               "Replaces your ring changes and your own rings with a ring file's (what rings.import and Settings > Rings do); what it skipped is in "
               "problems(). ValueError for a file that cannot be read or is not a json5 object.");
            rings.def("export_file", [](const std::string& path) {
                requireDone(requireRings().ringSet().exportOverrides(path));
            }, py::arg("path"), "Writes your ring changes and your own rings to a ring file (what rings.export does). ValueError when it cannot be written.");
            rings.def("differences", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const RingSet::Difference& difference : requireRings().ringSet().differences()) {
                    const char* kind = difference.kind == RingSet::Difference::Kind::Ring       ? "ring"
                                       : difference.kind == RingSet::Difference::Kind::UserRing ? "yours"
                                                                                                : "context";
                    result.emplace_back(kind, difference.id, difference.detail);
                }
                return result;
            }, "What differs from the shipped rings, as (kind, id, what changed): kind 'ring' (a ring changed), 'yours' (a ring of your own) or "
               "'context' (a context opening another ring), id the ring's id or the context's name.");
            for (const char* name : {"list", "get", "set_slot", "set_ring", "add_ring", "remove_ring", "contexts", "set_context", "reset", "reset_context", "reset_all", "problems",
                                     "import_file", "export_file", "differences"}) {
                rings.attr(name) = guarded(rings.attr(name));
            }
        }

        ScriptScrubs*& scrubsHost() {
            static ScriptScrubs* host = nullptr;
            return host;
        }

        ScriptScrubs& requireScrubs() {
            ScriptScrubs* host = scrubsHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's scrub keys are not available here");
            }
            return *host;
        }

        // One scrub entry as a script sees it: a snapshot. A field the entry leaves to the parameter's tags is None.
        struct ScriptScrubEntry {
            std::string id, key, param, channel, part;
            std::optional<std::string> name, unit;
            std::optional<double> low, high, rate, scale;
            std::optional<int> digits;
            std::optional<std::vector<double>> snaps;
            bool overridden = false;
        };

        const char* scrubChannelName(ScrubEntry::Channel channel) {
            switch (channel) {
                case ScrubEntry::Channel::Hue:
                    return "hue";
                case ScrubEntry::Channel::Saturation:
                    return "saturation";
                case ScrubEntry::Channel::Brightness:
                    return "brightness";
                default:
                    return "";
            }
        }

        ScriptScrubEntry describeScrub(const ScrubSet& set, const std::string& type, const ScrubTemplate& t) {
            ScriptScrubEntry result;
            result.id = t.id();
            result.key = t.key == 0 ? std::string() : std::string(1, t.key);
            result.param = t.param;
            result.channel = scrubChannelName(t.channel);
            result.part = t.part == ScrubParts::Outline ? "outline" : t.part == ScrubParts::Fill ? "fill" : t.part == ScrubParts::Both ? "both" : "";
            result.name = t.name;
            result.unit = t.unit;
            if (t.hasRange) {
                result.low = t.low;
                result.high = t.high;
            }
            result.rate = t.rate;
            result.scale = t.scale;
            result.digits = t.digits;
            result.snaps = t.snaps;
            result.overridden = set.isOverridden(type, result.id);
            return result;
        }

        void requireScrubType(const ScrubSet& set, const std::string& type) {
            if (set.entries(type) == nullptr && set.defaultEntries(type) == nullptr && !jitnodes::NodeRegistry::instance().has(type)) {
                throw std::invalid_argument("there is no node type '" + type + "'");
            }
        }

        void bindScrubs(py::module_& curvy) {
            py::module_ scrubs = py::module_::import("types").attr("ModuleType")("curvy.scrubs");
            scrubs.attr("__doc__") =
                "The scrub keys per node type: the letters a shape's chip shows and the keys held to scrub a value. The shipped entries with your "
                "changes on top; changes are saved in scrubs.json5 next to the settings. A shape's own scrub: tags come first and are not listed here.";
            py::module_::import("sys").attr("modules")["curvy.scrubs"] = scrubs;
            curvy.attr("scrubs") = scrubs;

            py::class_<ScriptScrubEntry>(scrubs, "Entry",
                                         "One scrub entry of a node type (a snapshot). `id` names it in set_entry: the parameter, or '<group>_<channel>' for a "
                                         "colour channel. A field that is None is left to the parameter's tags.")
                .def_readonly("id", &ScriptScrubEntry::id)
                .def_readonly("key", &ScriptScrubEntry::key, "One capital letter or digit; '' when the entry offers no key.")
                .def_readonly("param", &ScriptScrubEntry::param, "The parameter, or the colour group.")
                .def_readonly("channel", &ScriptScrubEntry::channel, "'hue', 'saturation' or 'brightness' on a colour group; '' on a parameter.")
                .def_readonly("name", &ScriptScrubEntry::name)
                .def_readonly("low", &ScriptScrubEntry::low)
                .def_readonly("high", &ScriptScrubEntry::high)
                .def_readonly("rate", &ScriptScrubEntry::rate, "Stored value per pixel of travel.")
                .def_readonly("scale", &ScriptScrubEntry::scale, "What the shown value is the stored one times (100 shows 0..1 as %).")
                .def_readonly("unit", &ScriptScrubEntry::unit)
                .def_readonly("digits", &ScriptScrubEntry::digits)
                .def_readonly("snaps", &ScriptScrubEntry::snaps, "The values Shift snaps to, stored values.")
                .def_readonly("part", &ScriptScrubEntry::part, "'outline', 'fill' or 'both'; '' leaves it to the node (a stroke the outline, a fill the fill).")
                .def_readonly("overridden", &ScriptScrubEntry::overridden, "True when you changed this entry.")
                .def("__repr__", [](const ScriptScrubEntry& e) { return "Entry('" + e.id + "', '" + e.key + "')"; });

            scrubs.def("types", []() {
                std::vector<std::string> result;
                for (const auto& [type, entries] : requireScrubs().scrubSet().types()) {
                    result.push_back(type);
                }
                return result;
            }, "The node types that have scrub entries, by name.");
            scrubs.def("entries", [](const std::string& type, bool shipped) {
                const ScrubSet& set = requireScrubs().scrubSet();
                requireScrubType(set, type);
                std::vector<ScriptScrubEntry> result;
                const std::vector<ScrubTemplate>* entries = shipped ? set.defaultEntries(type) : set.entries(type);
                if (entries != nullptr) {
                    for (const ScrubTemplate& t : *entries) {
                        result.push_back(describeScrub(set, type, t));
                    }
                }
                return result;
            }, py::arg("type"), py::arg("shipped") = false,
               "A node type's entries in chip order; with shipped=True, as the editor ships them. ValueError for an unknown node type.");
            scrubs.def("set_entry", [](const std::string& type, const std::string& id, const py::kwargs& fields) {
                ScrubTemplate t;
                std::set<std::string> given;
                for (const auto& [nameHandle, value] : fields) {
                    const std::string name = py::cast<std::string>(nameHandle);
                    if (value.is_none()) {
                        throw std::invalid_argument(name + "=None: leave the field out, or reset_entry to go back to the shipped entry");
                    }
                    if (name == "key") {
                        const std::string key = py::cast<std::string>(value);
                        if (key.size() > 1 || (key.size() == 1 && !std::isalnum(static_cast<unsigned char>(key[0])))) {
                            throw std::invalid_argument("the key '" + key + "' is not one letter or digit");
                        }
                        t.key = key.empty() ? char(0) : char(std::toupper(static_cast<unsigned char>(key[0])));
                    } else if (name == "name") {
                        t.name = py::cast<std::string>(value);
                    } else if (name == "unit") {
                        t.unit = py::cast<std::string>(value);
                    } else if (name == "low") {
                        t.hasRange = true;
                        t.low = py::cast<double>(value);
                    } else if (name == "high") {
                        t.hasRange = true;
                        t.high = py::cast<double>(value);
                    } else if (name == "rate") {
                        t.rate = py::cast<double>(value);
                    } else if (name == "scale") {
                        t.scale = py::cast<double>(value);
                    } else if (name == "digits") {
                        const int digits = py::cast<int>(value);
                        if (digits < 0) {
                            throw std::invalid_argument("digits must be 0 or more");
                        }
                        t.digits = digits;
                    } else if (name == "snaps") {
                        t.snaps = py::cast<std::vector<double>>(value);
                    } else if (name == "part") {
                        const std::string part = py::cast<std::string>(value);
                        if (part == "outline") {
                            t.part = ScrubParts::Outline;
                        } else if (part == "fill") {
                            t.part = ScrubParts::Fill;
                        } else if (part == "both") {
                            t.part = ScrubParts::Both;
                        } else {
                            throw std::invalid_argument("the part '" + part + "' is not 'outline', 'fill' or 'both'");
                        }
                    } else {
                        throw std::invalid_argument("unknown field '" + name + "': key, name, low, high, rate, scale, unit, digits, snaps or part");
                    }
                    given.insert(name);
                }
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().setEntry(type, id, t, given));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"),
               "Changes the fields given (key, name, low, high, rate, scale, unit, digits, snaps, part) of one entry, adding it when the type has "
               "none with that id; the fields left out stay as shipped. ValueError (and nothing changes) for an unknown type or field, a bad id, or "
               "a change the type's entries cannot take (a key another entry has, low above high, a rate of zero or less, a snap outside the range).");
            scrubs.def("remove_entry", [](const std::string& type, const std::string& id) {
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().removeEntry(type, id));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"), "Takes an entry away from a node type. ValueError when the type has no entry with that id.");
            scrubs.def("move_entry", [](const std::string& type, const std::string& id, int index) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                const std::vector<ScrubTemplate>* current = host.scrubSet().entries(type);
                std::vector<ScrubTemplate> entries = current != nullptr ? *current : std::vector<ScrubTemplate>();
                const auto found = std::find_if(entries.begin(), entries.end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
                if (found == entries.end()) {
                    throw py::value_error(type + " has no entry '" + id + "'");
                }
                if (index < 0 || index >= int(entries.size())) {
                    throw py::value_error("index " + std::to_string(index) + " is outside the type's " + std::to_string(entries.size()) + " entries");
                }
                const ScrubTemplate moved = *found;
                entries.erase(found);
                entries.insert(entries.begin() + index, moved);
                requireDone(host.scrubSet().setTypeEntries(type, entries));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"), py::arg("index"),
               "Moves an entry to `index` in the type's list (the chip's order). ValueError for an id the type lacks or an index outside the list.");
            scrubs.def("available", [](const std::string& type) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                return host.scrubSet().availableIds(type);
            }, py::arg("type"),
               "The ids set_entry could still add to the type: its float parameters and each colour's '<group>_hue' / '_saturation' / "
               "'_brightness', without those it has.");
            scrubs.def("reset", [](const std::string& type, const std::optional<std::string>& id) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                if (id) {
                    host.scrubSet().resetEntry(type, *id);
                } else {
                    host.scrubSet().resetType(type);
                }
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id") = py::none(),
               "Puts a node type's entries back as shipped, or with an id only that entry (one you added goes away). ValueError for an unknown type.");
            scrubs.def("reset_all", []() {
                ScriptScrubs& host = requireScrubs();
                host.scrubSet().resetAll();
                host.scrubsChanged();
            }, "Puts every node type's entries back as shipped.");
            scrubs.def("problems", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const ScrubSet::Problem& problem : requireScrubs().scrubSet().problems()) {
                    result.emplace_back(problem.type, problem.message, problem.warning ? "warning" : "error");
                }
                return result;
            }, "What reading the scrub files and checking the entries found, as (node type or '', message, 'error' or 'warning').");
            scrubs.def("import_file", [](const std::string& path) {
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().importOverrides(path));
                host.scrubsChanged();
            }, py::arg("path"),
               "Replaces your scrub changes with a scrub file's (what Settings > Scrubbing's Import does); what it skipped is in problems(). "
               "ValueError for a file that cannot be read or is not a json5 object.");
            scrubs.def("export_file", [](const std::string& path) {
                requireDone(requireScrubs().scrubSet().exportOverrides(path));
            }, py::arg("path"), "Writes your scrub changes to a scrub file. ValueError when it cannot be written.");
            scrubs.def("differences", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const ScrubSet::Difference& difference : requireScrubs().scrubSet().differences()) {
                    result.emplace_back(difference.type, difference.summary, difference.detail);
                }
                return result;
            }, "What differs from the shipped keys, as (node type, summary, detail), one per node type you changed.");
            for (const char* name : {"types", "entries", "set_entry", "remove_entry", "move_entry", "available", "reset", "reset_all", "problems",
                                     "import_file", "export_file", "differences"}) {
                scrubs.attr(name) = guarded(scrubs.attr(name));
            }
        }

        const ScriptActivityHost*& activityHost() {
            static const ScriptActivityHost* host = nullptr;
            return host;
        }

        MessageLog& requireLog() {
            const ScriptActivityHost* host = activityHost();
            if (host == nullptr || host->log == nullptr) {
                throw std::runtime_error("the editor's message log is not available here");
            }
            return *host->log;
        }

        TaskCenter& requireTasks() {
            const ScriptActivityHost* host = activityHost();
            if (host == nullptr || host->tasks == nullptr) {
                throw std::runtime_error("the editor's background tasks are not available here");
            }
            return *host->tasks;
        }

        // One log message as a script sees it: a snapshot.
        struct ScriptMessage {
            std::uint64_t serial = 0;
            double time = 0.0;   // seconds since the Unix epoch, as time.time()
            std::string severity, source, text;
        };

        struct ScriptTask {
            int id = 0;
            std::string kind, label, state, message;
            float fraction = -1.0f;
        };

        void bindActivity(py::module_& curvy) {
            py::class_<ScriptMessage>(curvy, "Message", "One entry of the editor's message log (a snapshot).")
                .def_readonly("serial", &ScriptMessage::serial)
                .def_readonly("time", &ScriptMessage::time)
                .def_readonly("severity", &ScriptMessage::severity)
                .def_readonly("source", &ScriptMessage::source)
                .def_readonly("text", &ScriptMessage::text)
                .def("__repr__", [](const ScriptMessage& m) { return "Message(" + m.severity + ", '" + m.text + "')"; });
            py::class_<ScriptTask>(curvy, "Task", "One background task of the editor, such as a render to disk (a snapshot).")
                .def_readonly("id", &ScriptTask::id)
                .def_readonly("kind", &ScriptTask::kind)
                .def_readonly("label", &ScriptTask::label)
                .def_readonly("state", &ScriptTask::state)
                .def_readonly("fraction", &ScriptTask::fraction)
                .def_readonly("message", &ScriptTask::message)
                .def("__repr__", [](const ScriptTask& t) { return "Task(" + std::to_string(t.id) + ", '" + t.label + "', " + t.state + ")"; });

            curvy.def("log", [](const std::string& text, const std::string& severity, const std::string& source) {
                Severity parsed = Severity::info;
                if (!parseSeverity(severity, parsed)) {
                    throw std::invalid_argument("severity is 'info', 'warning' or 'error', not '" + severity + "'");
                }
                requireLog().add(parsed, source, text);
            }, py::arg("text"), py::arg("severity") = "info", py::arg("source") = "script",
               "Adds a line to the editor's message log (the Activity panel), which keeps it to be read later. ValueError for another severity.");
            curvy.def("messages", []() {
                std::vector<ScriptMessage> result;
                for (const LogMessage& message : requireLog().messages()) {
                    ScriptMessage entry;
                    entry.serial = message.serial;
                    entry.time = std::chrono::duration<double>(message.time.time_since_epoch()).count();
                    entry.severity = severityName(message.severity);
                    entry.source = message.source;
                    entry.text = message.text;
                    result.push_back(std::move(entry));
                }
                return result;
            }, "The message log, oldest first, as Message objects.");
            curvy.def("tasks", []() {
                std::vector<ScriptTask> result;
                for (const TaskInfo& info : requireTasks().tasks()) {
                    ScriptTask task;
                    task.id = info.id;
                    task.kind = info.kind;
                    task.label = info.label;
                    task.state = taskStateName(info.state);
                    task.fraction = info.fraction;
                    task.message = info.message;
                    result.push_back(std::move(task));
                }
                return result;
            }, "The editor's background tasks as Task objects: the finished ones still kept, the running one, then the queued ones. "
               "state is 'queued', 'running', 'done', 'failed' or 'cancelled'.");
        }

        const ScriptTimelineHost*& timelineHost() {
            static const ScriptTimelineHost* host = nullptr;
            return host;
        }

        const ScriptTimelineHost& requireTimeline() {
            const ScriptTimelineHost* host = timelineHost();
            if (host == nullptr || host->timeline == nullptr || host->document == nullptr) {
                throw std::runtime_error("the editor's timeline is not available here");
            }
            return *host;
        }

        // One row of the timeline as a script sees it: a snapshot.
        struct ScriptTimelineRow {
            std::string kind, label, param, expression;
            int depth = 0;
            std::uint32_t layer = 0;
            std::uint32_t layerColour = 0;
            bool open = true, stepped = false, muted = false;
            py::object object, node;
            std::vector<double> frames;
        };

        const char* rowKindName(TimelineRowKind kind) {
            switch (kind) {
                case TimelineRowKind::Document:
                    return "document";
                case TimelineRowKind::Layer:
                    return "layer";
                case TimelineRowKind::Group:
                    return "group";
                case TimelineRowKind::Weights:
                    return "weights";
                case TimelineRowKind::Weight:
                    return "weight";
                case TimelineRowKind::Param:
                    break;
            }
            return "param";
        }

        void bindTimeline(py::module_& curvy) {
            py::module_ timeline = curvy.def_submodule("timeline", "The editor's timeline: its rows and the keys picked in it.");
            py::class_<ScriptTimelineRow>(timeline, "Row", "One row of the timeline (a snapshot).")
                .def_readonly("kind", &ScriptTimelineRow::kind, "'document', 'layer', 'group', 'param', 'weights' (the Layer weights group) or 'weight' (a layer's keyed weight; `layer` says which).")
                .def_readonly("depth", &ScriptTimelineRow::depth)
                .def_readonly("label", &ScriptTimelineRow::label)
                .def_readonly("object", &ScriptTimelineRow::object, "The layer or group (a node handle); None for the document.")
                .def_readonly("node", &ScriptTimelineRow::node, "A parameter row's node (a node handle), else None.")
                .def_readonly("param", &ScriptTimelineRow::param)
                .def_readonly("layer", &ScriptTimelineRow::layer, "The animation layer whose keys a parameter row shows (its id; 0 the base).")
                .def_readonly("open", &ScriptTimelineRow::open)
                .def_readonly("layer_colour", &ScriptTimelineRow::layerColour,
                              "The animation layer's colour (0xRRGGBB) its keys and tag are drawn in; 0 on the base.")
                .def_readonly("muted", &ScriptTimelineRow::muted, "The row's animation layer is muted (the row is drawn dimmed).")
                .def_readonly("frames", &ScriptTimelineRow::frames, "The frames that hold a key (summary rows: every key under the row).")
                .def_readonly("expression", &ScriptTimelineRow::expression)
                .def_readonly("stepped", &ScriptTimelineRow::stepped, "Every key holds its value: the row is drawn as exposure cells.")
                .def("__repr__", [](const ScriptTimelineRow& r) { return "Row(" + r.kind + ", '" + r.label + "')"; });

            timeline.def("rows", []() {
                const ScriptTimelineHost& host = requireTimeline();
                std::vector<ScriptTimelineRow> rows;
                for (const TimelineRow& row : host.timeline->rows().rows()) {
                    ScriptTimelineRow out;
                    out.kind = rowKindName(row.kind);
                    out.label = row.label;
                    out.depth = row.depth;
                    out.param = row.param;
                    out.layer = row.layer;
                    out.layerColour = row.layerColour;
                    out.muted = row.muted;
                    out.expression = row.expression;
                    out.open = row.open;
                    out.stepped = row.stepped;
                    out.frames = row.keyFrames;
                    out.object = row.object.valid() ? wrapNode(*host.document, row.object) : py::none();
                    out.node = row.node.valid() ? wrapNode(*host.document, row.node) : py::none();
                    rows.push_back(std::move(out));
                }
                return rows;
            }, "The timeline's rows, top first, as Row objects.");
            timeline.def("scope", []() {
                return requireTimeline().timeline->rows().scope() == TimelineScope::All ? "all" : "selected";
            }, "'selected' (the objects of the selection, every one when nothing is selected) or 'all'.");
            timeline.def("set_scope", [](const std::string& scope) {
                if (scope != "selected" && scope != "all") {
                    throw std::invalid_argument("scope is 'selected' or 'all', not '" + scope + "'");
                }
                requireTimeline().timeline->rows().setScope(scope == "all" ? TimelineScope::All : TimelineScope::Selected);
            }, py::arg("scope"));
            timeline.def("set_open", [](const py::object& object, bool open) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->rows().setOpen(refOf(*host.document, object), open);
            }, py::arg("object"), py::arg("open"), "Opens or closes a layer's or group's rows.");
            timeline.def("selected_keys", []() {
                const ScriptTimelineHost& host = requireTimeline();
                return keyTuples(*host.document, host.timeline->selectedKeys());
            }, "The keys picked in the timeline, each (node, param, frame).");
            timeline.def("select_keys", [](const py::iterable& keys) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->setSelectedKeys(keyRefsOf(*host.document, keys));
            }, py::arg("keys"), "Picks these keys (each (node, param, frame)) in the timeline; keys that do not exist are left out.");
            timeline.def("pinned", []() { return requireTimeline().timeline->rows().isPinned(); },
                         "True while the rows keep the objects that were selected when they were pinned.");
            timeline.def("set_pinned", [](bool pinned) {
                TimelineRowModel& rows = requireTimeline().timeline->rows();
                rows.setPinned(pinned);
            }, py::arg("pinned"), "Pins the rows to the objects selected now, or lets them follow the selection again.");
            timeline.def("copy_keys", []() {
                ScriptTimeline& controller = *requireTimeline().timeline;
                controller.copySelectedKeys();
                return controller.copiedKeys().size();
            }, "Copies the picked keys (as the ring's Copy does); returns how many.");
            timeline.def("paste_keys", [](std::optional<int> frame) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->pasteKeys(frame);
                return keyTuples(*host.document, host.timeline->selectedKeys());
            }, py::arg("frame") = py::none(),
               "Pastes the copied keys on the parameters they came from, the earliest at `frame` (the playhead when None); one undo step. "
               "Returns the pasted keys, each (node, param, frame), which are now the picked ones.");
            timeline.def("mode", []() { return requireTimeline().timeline->isCurves() ? "curves" : "keys"; },
                         "'keys' (rows of keys) or 'curves' (one graph of value against time).");
            timeline.def("set_mode", [](const std::string& mode) {
                if (mode != "keys" && mode != "curves") {
                    throw py::value_error("mode is 'keys' or 'curves', not '" + mode + "'");
                }
                requireTimeline().timeline->setCurves(mode == "curves");
            }, py::arg("mode"));
            timeline.def("normalised", []() { return requireTimeline().timeline->isNormalised(); },
                         "Curves mode: True when each curve spans the height, False for one shared value scale.");
            timeline.def("set_normalised", [](bool on) { requireTimeline().timeline->setNormalised(on); }, py::arg("on"));
            timeline.def("fit_curves", []() { requireTimeline().timeline->fitCurves(); }, "Frames the shown curves again (the Fit button).");
            timeline.def("full_view", []() { return requireTimeline().timeline->isFullView(); },
                         "True while the timeline has the canvas area (the 'Canvas > Dope sheet' crumb).");
            timeline.def("set_full_view", [](bool on) {
                ScriptTimeline& controller = *requireTimeline().timeline;
                controller.setFullView(on);
                if (on && !controller.isFullView()) {
                    throw std::runtime_error("the full view needs an open document");
                }
            }, py::arg("on"));
            timeline.def("curve_shown", [](const py::object& node, const std::string& param) {
                const ScriptTimelineHost& host = requireTimeline();
                return host.timeline->isCurveShown(CurveId(refOf(*host.document, node), param));
            }, py::arg("node"), py::arg("param"), "Whether a parameter's curve shows in Curves mode (its row's chip).");
            timeline.def("set_curve_shown", [](const py::object& node, const std::string& param, bool shown) {
                const ScriptTimelineHost& host = requireTimeline();
                host.timeline->setCurveShown(CurveId(refOf(*host.document, node), param), shown);
            }, py::arg("node"), py::arg("param"), py::arg("shown"));
            timeline.def("edited_curve", []() -> py::object {
                const ScriptTimelineHost& host = requireTimeline();
                const std::optional<CurveId> curve = host.timeline->editedCurve();
                if (!curve || !host.document->hasNode(curve->first)) {
                    return py::none();
                }
                return py::make_tuple(wrapNode(*host.document, curve->first), curve->second);
            }, "The (node, param) only Curves mode edits (the others are thin guides), or None when every shown curve takes edits.");
            timeline.def("set_edited_curve", [](const py::object& node, const std::optional<std::string>& param) {
                const ScriptTimelineHost& host = requireTimeline();
                if (node.is_none()) {
                    host.timeline->setEditedCurve(std::nullopt);
                    return;
                }
                if (!param) {
                    throw py::value_error("set_edited_curve needs the parameter's name with a node");
                }
                host.timeline->setEditedCurve(CurveId(refOf(*host.document, node), *param));
            }, py::arg("node"), py::arg("param") = py::none(), "Edits only this curve; set_edited_curve(None) edits every shown curve again.");
            for (const char* name : {"rows", "scope", "set_scope", "set_open", "selected_keys", "select_keys", "pinned", "set_pinned", "copy_keys",
                                     "paste_keys", "mode", "set_mode", "normalised", "set_normalised", "fit_curves", "full_view", "set_full_view",
                                     "curve_shown", "set_curve_shown", "edited_curve", "set_edited_curve"}) {
                timeline.attr(name) = guarded(timeline.attr(name));
            }
        }

    }

    void setScriptTimelineHost(const ScriptTimelineHost* host) {
        timelineHost() = host;
    }

    void clearScriptTimelineHost(const ScriptTimelineHost* host) {
        if (timelineHost() == host) {
            timelineHost() = nullptr;
        }
    }

    void setScriptActivityHost(const ScriptActivityHost* host) {
        activityHost() = host;
    }

    void clearScriptActivityHost(const ScriptActivityHost* host) {
        if (activityHost() == host) {
            activityHost() = nullptr;
        }
    }

    void setScriptRingsHost(ScriptRings* host) {
        ringsHost() = host;
    }

    void clearScriptRingsHost(const ScriptRings* host) {
        if (ringsHost() == host) {
            ringsHost() = nullptr;
        }
    }

    void setScriptScrubsHost(ScriptScrubs* host) {
        scrubsHost() = host;
    }

    void clearScriptScrubsHost(const ScriptScrubs* host) {
        if (scrubsHost() == host) {
            scrubsHost() = nullptr;
        }
    }

    void setScriptCommandHost(ScriptCommandHost* host) {
        commandHost() = host;
    }

    void clearScriptCommandHost(const ScriptCommandHost* host) {
        if (commandHost() == host) {
            commandHost() = nullptr;
        }
    }

    void registerCurvyModule() {
        dispatch().mainThread = std::this_thread::get_id();
        py::module_ module = py::module_::import("types").attr("ModuleType")("curvy");
        py::module_::import("sys").attr("modules")["curvy"] = module;
        // A BaseException, like KeyboardInterrupt, so a script's `except Exception` does not swallow a cancel.
        module.attr("Cancelled") = py::module_::import("builtins").attr("type")(
            "Cancelled", py::make_tuple(py::handle(PyExc_BaseException)), py::dict());
        bindSwatches(module);
        bindSelection(module);
        bindObject(module);
        bindDocument(module);
        bindCommands(module);
        bindRings(module);
        bindScrubs(module);
        bindActivity(module);
        bindTimeline(module);
        bindInput(module);
        module.def("progress", [](float fraction, const std::string& message) {
            Dispatch& state = dispatch();
            std::lock_guard<std::mutex> lock(state.mutex);
            state.progress.fraction = fraction;
            state.progress.message = message;
        }, py::arg("fraction"), py::arg("message") = "",
           "Reports how far the script is (0..1, or negative for unknown) and what it is doing; the console panel shows it while the script runs.");
        module.def("check_wrangle", [](const std::string& code) -> py::object {
            const std::optional<SyntaxProblem> problem = checkWrangle(code);
            if (!problem) {
                return py::none();
            }
            return py::make_tuple(problem->line, problem->column, problem->message);
        }, py::arg("code"),
           "Compiles wrangle code without running it: None when it parses, else (line, column, message), 1-based. What the Node panel's Code editor shows.");
        module.def("to_points", [](double value, const std::string& unit, double ppi) { return units::toPoints(value, lengthUnitFrom(unit), ppi); },
                   py::arg("value"), py::arg("unit"), py::arg("ppi") = 72.0,
                   "A length in 'px', 'pt', 'mm', 'cm', 'in', 'pc', 'm', 'ft' or 'dip' as points (1/72 in), the unit geometry is stored in. 'px' needs the ppi.");
        module.def("from_points", [](double points, const std::string& unit, double ppi) { return units::fromPoints(points, lengthUnitFrom(unit), ppi); },
                   py::arg("points"), py::arg("unit"), py::arg("ppi") = 72.0, "The inverse of to_points.");
        module.def("blend_modes", []() { return blendmodes::names(); }, "The blend modes an object offers, as names (Normal first).");
        module.def("shape_types", []() { return shapeTypes(); }, "The generator types Object.add_shape makes: rect, ellipse, polygon, star, circle, line.");
        module.def("node_types", []() {
                       const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
                       const std::vector<std::string> assets = registry.assetNames();
                       py::list result;
                       for (const std::string& type : registry.typeNames()) {
                           py::dict entry;
                           entry["type"] = type;
                           entry["description"] = registry.description(type);
                           entry["asset"] = std::find(assets.begin(), assets.end(), type) != assets.end();
                           result.append(entry);
                       }
                       return result;
                   },
                   "Every node type doc.add_node takes, assets included, by name: dicts with type, description (one line) and asset (True for an "
                   "installed asset). The editor's Add node commands are node.add.<type>.");
        module.def("node_description", [](const std::string& type) {
                       if (!jitnodes::NodeRegistry::instance().has(type)) {
                           throw py::value_error("there is no node type '" + type + "'");
                       }
                       return jitnodes::NodeRegistry::instance().description(type);
                   }, py::arg("type"), "The node type's one-line description, as the node browser shows it ('' when it has none).");
        module.def("node_info", [](const std::string& type) {
                       const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
                       if (!registry.has(type)) {
                           throw py::value_error("there is no node type '" + type + "'");
                       }
                       const jitnodes::NodeTypeInfo info = registry.info(type);
                       py::dict result;
                       result["type"] = type;
                       result["description"] = info.description;
                       result["icon"] = info.icon;
                       result["author"] = info.author;
                       result["version"] = info.version;
                       result["created"] = info.created;
                       result["modified"] = info.modified;
                       result["tags"] = info.tags;
                       result["help"] = info.help;
                       return result;
                   }, py::arg("type"),
                   "What the node browser shows about a type, as a dict: type, description, icon (an icon name, SVG text or ''), author, version, "
                   "created and modified ('YYYY-MM-DD' or ''), tags (a list) and help. An asset's come from its definition.");
        module.def("wrangle_functions", []() {
            std::vector<std::tuple<std::string, int>> functions;
            for (const WrangleFunction& function : wrangleFunctions()) {
                functions.emplace_back(function.name, function.arity);
            }
            return functions;
        }, "The functions the wrangle language has, as (name, number of arguments).");
        module.def("ui_text_size", []() {
            const Settings::UiTextSize sizes[] = {Settings::UiTextSize::Small, Settings::UiTextSize::Medium, Settings::UiTextSize::Large};
            Settings::UiTextSize nearest = Settings::UiTextSize::Medium;
            for (Settings::UiTextSize size : sizes) {
                if (std::abs(Settings::uiScale(size) - newui::FontManager::uiScale()) < std::abs(Settings::uiScale(nearest) - newui::FontManager::uiScale())) {
                    nearest = size;
                }
            }
            return std::string(Settings::uiTextSizeName(nearest));
        }, "The editor's UI text size (Settings > Appearance): 'small', 'medium' or 'large'.");
        module.def("set_ui_text_size", [](const std::string& name) {
            Settings::UiTextSize size = Settings::UiTextSize::Medium;
            if (!Settings::parseUiTextSize(name, size)) {
                throw py::value_error("set_ui_text_size: '" + name + "' is not 'small', 'medium' or 'large'");
            }
            newui::FontManager::setUiScale(Settings::uiScale(size));
        }, py::arg("size"),
           "Sets the editor's UI text size, as the Settings dialog does: the open panels and bars resize at once and the choice is saved with the "
           "settings. Not an undo step. Raises ValueError for any other name.");

        for (const char* name : {"Selection", "Object", "Transaction", "Document", "Assets"}) {
            guardClass(module.attr(name));
        }
        for (const char* name : {"log", "messages", "tasks", "ui_text_size", "set_ui_text_size"}) {
            module.attr(name) = guarded(module.attr(name));
        }
        // Input assets come from the process-global asset library, so these run on the main thread as the jitnodes.assets calls do.
        py::module_ input = module.attr("input");
        for (const char* name : {"assets", "process", "test_strokes", "test_stroke"}) {
            input.attr(name) = guarded(input.attr(name));
        }
        py::module_ inputLibrary = input.attr("library");
        for (const char* name : {"folder", "duplicate", "restore_default"}) {
            inputLibrary.attr(name) = guarded(inputLibrary.attr(name));
        }
        py::module_ jitnodes = py::module_::import("jitnodes");
        for (const char* name : {"Network", "Node", "History"}) {
            guardClass(jitnodes.attr(name));
        }
        // The asset library is process-global and not thread safe, so a script on a worker thread reaches it through the main thread too.
        py::module_ assets = jitnodes.attr("assets");
        guardClass(assets.attr("AssetDef"));
        guardClass(assets.attr("_Restricted"));
        for (const char* name : {"list", "has", "get", "install", "install_directory", "reload", "uninstall", "update_instances", "create", "unlock",
                                 "rename_parameter", "check_scripts", "restricted"}) {
            assets.attr(name) = guarded(assets.attr(name));
        }
    }

    void ScriptDocumentRef::reset(SketchDocument* document) {
        if (document == document_) {
            return;
        }
        if (document_ != nullptr) {
            document_->onFreeing().remove(going_);
            going_ = newui::Connection();
        }
        document_ = document;
        if (document_ != nullptr) {
            going_ = document_->onFreeing().add([this](newui::Component&) {
                document_ = nullptr;
                going_ = newui::Connection();
                return newui::SyncReturn(newui::SyncReturn::Ignored);
            });
        }
    }

    void ScriptTransaction::begin(SketchDocument& document) {
        document_.reset(&document);
        mark_ = document.undoStack().depth();
    }

    void ScriptTransaction::end() {
        if (SketchDocument* document = document_.get()) {
            document->undoStack().mergeSince(mark_, "Script");
        }
        document_.reset(nullptr);
    }

    bool ScriptTransaction::covers(const SketchDocument& document) const {
        return document_.get() == &document;
    }

    py::object makeScriptDocument(SketchDocument& document, ScriptTransaction& transaction, SelectionModel* selection, SnapOptions* snap) {
        return py::cast(ScriptDocument(document, transaction, selection, snap));
    }

}
