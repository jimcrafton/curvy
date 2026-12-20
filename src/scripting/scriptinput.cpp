#include "scriptmoduleinternal.h"

#include "curvy/document/inputattributes.h"
#include "curvy/document/teststrokes.h"

#include <pybind11/numpy.h>

namespace curvy {

    namespace scripting::detail {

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

    }

}
