#include "scriptmoduleinternal.h"

#include "curvy/document/objectnode.h"

#include <utility>

namespace curvy {

    namespace scripting::detail {

        namespace {

            using Point = std::pair<double, double>;

            // `curvy.Camera`: a camera of a document, by its node.
            class ScriptCamera {
            public:
                ScriptCamera(std::shared_ptr<DocumentGuard> guard, NodeRef ref)
                    : guard_(std::move(guard)), ref_(ref), replaceCount_(guard_->get().replaceCount()) {}

                // Raises when the camera was deleted, or the whole document replaced (ids start again then).
                SketchDocument& document() const {
                    SketchDocument& doc = guard_->get();
                    if (doc.replaceCount() != replaceCount_ || !doc.isCamera(ref_)) {
                        throw std::runtime_error("the camera no longer exists");
                    }
                    return doc;
                }
                const NodeRef& ref() const { return ref_; }
                const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }
                Camera values() const { return document().camera(ref_); }
                bool same(const ScriptCamera& other) const {
                    return &guard_->get() == &other.guard_->get() && ref_ == other.ref_ && replaceCount_ == other.replaceCount_;
                }
                void lens(const std::optional<double>& distance, const std::optional<double>& focal) const {
                    const Camera now = values();
                    try {
                        document().setCameraLens(ref_, distance.value_or(now.distance), focal.value_or(now.focal));
                    } catch (const std::runtime_error& error) {
                        throw py::value_error(error.what());
                    }
                }
                // Its haze as `change` leaves it, as one undo step.
                template <typename Change>
                void haze(Change change) const {
                    CameraHaze haze = values().haze;
                    change(haze);
                    try {
                        document().setCameraHaze(ref_, haze);
                    } catch (const std::runtime_error& error) {
                        throw py::value_error(error.what());
                    }
                }
                // Its focus as `change` leaves it, as one undo step.
                template <typename Change>
                void focus(Change change) const {
                    CameraFocus focus = values().focus;
                    change(focus);
                    try {
                        document().setCameraFocus(ref_, focus);
                    } catch (const std::runtime_error& error) {
                        throw py::value_error(error.what());
                    }
                }
                // Its shutter as `change` leaves it, as one undo step.
                template <typename Change>
                void shutter(Change change) const {
                    CameraShutter shutter = values().shutter;
                    change(shutter);
                    try {
                        document().setCameraShutter(ref_, shutter);
                    } catch (const std::runtime_error& error) {
                        throw py::value_error(error.what());
                    }
                }
                // Gives it these values as one undo step; the ones left out stay.
                void frame(const std::optional<Point>& centre, const std::optional<double>& zoom, const std::optional<double>& rotation) const {
                    const Camera now = values();
                    const BLPoint at = centre ? BLPoint(centre->first, centre->second) : now.centre;
                    try {
                        document().setCameraFraming(ref_, at, zoom.value_or(now.zoom), rotation.value_or(now.rotation));
                    } catch (const std::runtime_error& error) {
                        throw py::value_error(error.what());
                    }
                }

            private:
                std::shared_ptr<DocumentGuard> guard_;
                NodeRef ref_;
                std::uint64_t replaceCount_;
            };

            NodeRef cameraRef(const ScriptDocument& d, const ScriptCamera& camera) {
                if (&camera.document() != &d.get()) {
                    throw std::invalid_argument("the camera belongs to another document");
                }
                return camera.ref();
            }

            const std::vector<std::string>& outsideNames() {
                static const std::vector<std::string> names = {"background", "pasteboard", "transparent"};
                return names;
            }

            CameraOutside outsideNamed(const std::string& name) {
                const std::vector<std::string>& names = outsideNames();
                const auto found = std::find(names.begin(), names.end(), name);
                if (found == names.end()) {
                    throw py::value_error("outside is 'background', 'pasteboard' or 'transparent', not '" + name + "'");
                }
                return CameraOutside(found - names.begin());
            }

        }

        void bindCameras(py::module_& module) {
            py::class_<ScriptCamera>(module, "Camera", "Frames part of one artboard for a render. Edits are undo steps of the document.")
                .def_property("name", [](const ScriptCamera& c) { return objectLabel(c.document().node(c.ref())); },
                              [](const ScriptCamera& c, const std::string& name) {
                                  SketchDocument& doc = c.document();
                                  try {
                                      doc.renameCamera(c.ref(), name);
                                  } catch (const std::runtime_error& error) {
                                      throw py::value_error(error.what());
                                  }
                              },
                              "What people see ('Camera 1'). Its node is named after it, made into an identifier.")
                .def_property("artboard", [](const ScriptCamera& c) { return ScriptArtboard(c.guard(), NodeRef(c.values().artboard.node)); },
                              [](const ScriptCamera& c, const ScriptArtboard& artboard) {
                                  if (&artboard.document() != &c.document()) {
                                      throw std::invalid_argument("the artboard belongs to another document");
                                  }
                                  c.document().setCameraArtboard(c.ref(), artboard.ref());
                              },
                              "The Artboard it looks at.")
                .def_property("center", [](const ScriptCamera& c) {
                                  const BLPoint at = c.values().centre;
                                  return Point(at.x, at.y);
                              },
                              [](const ScriptCamera& c, const Point& center) { c.frame(center, std::nullopt, std::nullopt); },
                              "(x, y): the middle of the picture, in points from the artboard's top left.")
                .def_property("zoom", [](const ScriptCamera& c) { return c.values().zoom; },
                              [](const ScriptCamera& c, double zoom) { c.frame(std::nullopt, zoom, std::nullopt); },
                              "1 fits the whole artboard into the picture, 2 shows half as much; above 0.")
                .def_property("rotation", [](const ScriptCamera& c) { return c.values().rotation; },
                              [](const ScriptCamera& c, double rotation) { c.frame(std::nullopt, std::nullopt, rotation); },
                              "The camera's turn in degrees, clockwise; the picture turns the other way.")
                .def_property("outside", [](const ScriptCamera& c) { return outsideNames()[std::size_t(c.values().outside)]; },
                              [](const ScriptCamera& c, const std::string& outside) {
                                  c.document().setCameraOutside(c.ref(), outsideNamed(outside));
                              },
                              "What fills the picture off the artboard: 'background' (the artboard's colour), 'pasteboard' or 'transparent'.")
                .def_property("distance", [](const ScriptCamera& c) { return c.values().distance; },
                              [](const ScriptCamera& c, double distance) { c.lens(distance, std::nullopt); },
                              "How far it is from the artboard's plane, in points (1000; at least 1). Less pushes in: near layers grow faster than far ones.")
                .def_property("focal_length", [](const ScriptCamera& c) { return c.values().focal; },
                              [](const ScriptCamera& c, double focal) { c.lens(std::nullopt, focal); },
                              "In points (1000; at least 1): a layer that far from the camera is seen at the camera's zoom.")
                .def_property("haze", [](const ScriptCamera& c) { return c.values().haze.on; },
                              [](const ScriptCamera& c, bool on) { c.haze([&](CameraHaze& haze) { haze.on = on; }); },
                              "Whether layers far from the camera fade toward haze_colour in what it shows; False at first.")
                .def_property("haze_colour", [](const ScriptCamera& c) { return rgbaOf(c.values().haze.colour); },
                              [](const ScriptCamera& c, const Rgba& colour) { c.haze([&](CameraHaze& haze) { haze.colour = colorOf(colour); }); },
                              "(r, g, b, a), each 0 to 1; the alpha is always 1.")
                .def_property("haze_density", [](const ScriptCamera& c) { return c.values().haze.density; },
                              [](const ScriptCamera& c, double density) { c.haze([&](CameraHaze& haze) { haze.density = density; }); },
                              "How fast it thickens, per point (0.0005; at least 0): a layer is 1 - exp(-haze_density * (its distance - haze_start)) haze.")
                .def_property("haze_start", [](const ScriptCamera& c) { return c.values().haze.start; },
                              [](const ScriptCamera& c, double start) { c.haze([&](CameraHaze& haze) { haze.start = start; }); },
                              "How far from the camera it begins, in points (1000; at least 0).")
                .def_property("haze_fill", [](const ScriptCamera& c) { return c.values().haze.fill; },
                              [](const ScriptCamera& c, bool fill) { c.haze([&](CameraHaze& haze) { haze.fill = fill; }); },
                              "Whether it also covers the background, as much as the farthest layer; False at first.")
                .def_property("focus", [](const ScriptCamera& c) { return c.values().focus.distance; },
                              [](const ScriptCamera& c, double distance) { c.focus([&](CameraFocus& focus) { focus.distance = distance; }); },
                              "How far from the camera is sharp, in points (1000; at least 0): a layer's is camera.distance + its depth.")
                .def_property("aperture", [](const ScriptCamera& c) { return c.values().focus.aperture; },
                              [](const ScriptCamera& c, double aperture) { c.focus([&](CameraFocus& focus) { focus.aperture = aperture; }); },
                              "How wide the lens is open, in points (0: everything is sharp): a layer D away is blurred over a radius of "
                              "aperture / 2 * abs(D - focus) / D points.")
                .def_property("blades", [](const ScriptCamera& c) { return c.values().focus.blades; },
                              [](const ScriptCamera& c, int blades) { c.focus([&](CameraFocus& focus) { focus.blades = blades; }); },
                              "The corners of the lens opening, which bright points out of focus take the shape of: 0 (round) or 3 to 12.")
                .def_property("blade_rotation", [](const ScriptCamera& c) { return c.values().focus.bladeRotation; },
                              [](const ScriptCamera& c, double degrees) { c.focus([&](CameraFocus& focus) { focus.bladeRotation = degrees; }); },
                              "The turn of that shape in degrees, clockwise; at 0 a corner points up.")
                .def_property("blur_level", [](const ScriptCamera& c) { return c.values().focus.level; },
                              [](const ScriptCamera& c, double level) { c.focus([&](CameraFocus& focus) { focus.level = level; }); },
                              "Percent of the blur (100; at least 0).")
                .def_property("motion_blur", [](const ScriptCamera& c) { return c.values().shutter.on; },
                              [](const ScriptCamera& c, bool on) { c.shutter([&](CameraShutter& shutter) { shutter.on = on; }); },
                              "Whether renders smear what moves while the shutter is open; False at first.")
                .def_property("shutter", [](const ScriptCamera& c) { return c.values().shutter.angle; },
                              [](const ScriptCamera& c, double degrees) { c.shutter([&](CameraShutter& shutter) { shutter.angle = degrees; }); },
                              "How long the shutter is open, as an angle in degrees (180; 0 to 360, the whole frame): what moves is smeared over "
                              "shutter / 360 of what it moves in a frame.")
                .def_property("samples", [](const ScriptCamera& c) { return c.values().shutter.samples; },
                              [](const ScriptCamera& c, int samples) { c.shutter([&](CameraShutter& shutter) { shutter.samples = samples; }); },
                              "How many moments a frame with motion blur is averaged from (8; 2 to 64). Each is a drawing of its own.")
                .def_property("phase", [](const ScriptCamera& c) { return c.values().shutter.phase; },
                              [](const ScriptCamera& c, double phase) { c.shutter([&](CameraShutter& shutter) { shutter.phase = phase; }); },
                              "Where the shutter opens, -0.5 to 0.5 of the time it is open: 0 centres that on the frame, 0.5 opens at the frame.")
                .def_property_readonly("frame", [](const ScriptCamera& c) {
                                           std::vector<Point> corners;
                                           for (const BLPoint& at : c.document().cameraFrame(c.ref())) {
                                               corners.emplace_back(at.x, at.y);
                                           }
                                           return corners;
                                       },
                                       "The document points it sees at the picture's top left, top right, bottom right and bottom left.")
                .def_property_readonly("output_size", [](const ScriptCamera& c) {
                                           const BLSizeI size = c.document().outputSize(c.ref());
                                           return std::pair<int, int>(size.w, size.h);
                                       },
                                       "(width, height) of the rendered picture in pixels: the render node's outputWidth and outputHeight.")
                .def_property_readonly("id", [](const ScriptCamera& c) { return c.ref().id; })
                .def_property_readonly("node", [](const ScriptCamera& c) { return wrapNode(c.document(), c.ref()); },
                                       "Its node in the root graph, as a jitnodes node: key its x, y, zoom, rotation, distance and focal to animate it, "
                                       "haze, hazeR, hazeG, hazeB, hazeDensity, hazeStart and hazeFill, or focus, aperture, blades, bladeRotation and blurLevel, or "
                                       "motionBlur, shutter, samples and phase.")
                .def("set_framing", [](const ScriptCamera& c, const std::optional<Point>& center, const std::optional<double>& zoom,
                                       const std::optional<double>& rotation) { c.frame(center, zoom, rotation); },
                     py::arg("center") = py::none(), py::arg("zoom") = py::none(), py::arg("rotation") = py::none(),
                     "Sets what is given as one undo step.")
                .def("__eq__", [](const ScriptCamera& c, const py::object& other) {
                    return py::isinstance<ScriptCamera>(other) && c.same(other.cast<const ScriptCamera&>());
                }, py::arg("other"))
                .def("__hash__", [](const ScriptCamera& c) { return std::size_t(c.ref().id); })
                .def("__repr__", [](const ScriptCamera& c) { return "<curvy.Camera '" + objectLabel(c.document().node(c.ref())) + "'>"; });

            documentClass(module)
                .def_property_readonly("cameras", [](const ScriptDocument& d) {
                                           std::vector<ScriptCamera> result;
                                           for (const NodeRef& ref : d.get().cameras()) {
                                               result.emplace_back(d.guard(), ref);
                                           }
                                           return result;
                                       },
                                       "The document's cameras, in the order they were added; a new document has none.")
                .def_property("active_camera", [](const ScriptDocument& d) -> std::optional<ScriptCamera> {
                                  const NodeRef active = d.get().activeCamera();
                                  return active.valid() ? std::optional<ScriptCamera>(ScriptCamera(d.guard(), active)) : std::nullopt;
                              },
                              [](const ScriptDocument& d, const ScriptCamera& camera) { d.get().setActiveCamera(cameraRef(d, camera)); },
                              "The camera a render shows when render_source is None; None without cameras. Not undoable.")
                .def_property("render_source", [](const ScriptDocument& d) -> py::object {
                                  const NodeRef source = d.get().renderSource();
                                  if (d.get().isCamera(source)) {
                                      return py::cast(ScriptCamera(d.guard(), source));
                                  }
                                  return source.valid() ? py::cast(ScriptArtboard(d.guard(), source)) : py::none();
                              },
                              [](const ScriptDocument& d, const py::object& source) {
                                  if (source.is_none()) {
                                      d.get().setRenderSource(NodeRef());
                                  } else if (py::isinstance<ScriptCamera>(source)) {
                                      d.get().setRenderSource(cameraRef(d, source.cast<const ScriptCamera&>()));
                                  } else if (py::isinstance<ScriptArtboard>(source)) {
                                      d.get().setRenderSource(artboardRef(d, source.cast<const ScriptArtboard&>()));
                                  } else {
                                      throw py::type_error("render_source is a Camera, an Artboard or None");
                                  }
                              },
                              "What the document's render node draws to disk: a Camera, an Artboard, or None for the active camera, else the active artboard.")
                .def("add_camera", [](const ScriptDocument& d, const std::optional<ScriptArtboard>& artboard, const std::string& name) {
                         const NodeRef target = artboard ? artboardRef(d, *artboard) : d.get().activeArtboard();
                         return ScriptCamera(d.guard(), d.get().addCamera(target, name));
                     }, py::arg("artboard") = py::none(), py::arg("name") = "",
                     "Adds a camera that frames the artboard (None: the active one) exactly and returns it; without a name it is 'Camera <n>'.")
                .def("remove_camera", [](const ScriptDocument& d, const ScriptCamera& camera) { d.get().removeCamera(cameraRef(d, camera)); },
                     py::arg("camera"), "Deletes the camera.");
        }

    }

}
