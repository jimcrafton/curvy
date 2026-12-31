#include "scriptmoduleinternal.h"

#include "curvy/document/snapper.h"
#include "curvy/document/tracedimensions.h"

namespace curvy {

    namespace scripting::detail {

        void bindDocumentTrace(py::module_& module) {
            documentClass(module)
                .def("artwork", [](const ScriptDocument& d) -> py::object {
                    jitnodes::GeometryHandle geometry = d.get().artwork();
                    return geometry ? py::cast(geometry) : py::none();
                }, "What the document draws: the cooked layers as a read-only jitnodes Geometry, or None.")

                .def_property_readonly("guides", [](const ScriptDocument& d) { return d.get().guides(); }, "Copies of the ruler guides, in the order they were added.")
                .def("add_guide", [](const ScriptDocument& d, bool vertical, double position) { return d.get().addGuide(vertical, position); },
                     py::arg("vertical"), py::arg("position"), "Adds a guide (position in document points, whichever artboard is active) and returns its index. One undo step.")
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
                     "Pulls a point (document points) onto the visible trace shapes, the artboards and ruler guides within 8 screen pixels at `zoom`. Returns (x, y, kind); kind is 'none' "
                     "(the point comes back as it was), 'corner', 'midpoint', 'center', 'edge', 'guide' or 'grid'. Follows `options` (a SnapOptions) when given, else the "
                     "editor's `snap_options`, else has every snap on but the grid's.")
                .def("snap", [](const ScriptDocument& d, double x, double y, const std::optional<std::vector<std::string>>& kinds, double zoom,
                                const std::optional<SnapOptions>& options) {
                         const SnapOptions* use = options.has_value() ? &*options : d.snap();
                         ArtworkSnaps artwork(d.get());
                         artwork.look(d.get().artwork(), std::nullopt, use != nullptr && use->lockedArtwork);
                         Snapper snapper(d.get(), use, &artwork);
                         if (kinds.has_value()) {
                             unsigned mask = 0;
                             for (const std::string& name : *kinds) {
                                 const std::optional<SnapResult::Kind> kind = SnapResult::kindFromName(name);
                                 if (!kind) {
                                     throw std::invalid_argument("snap: there is no kind '" + name + "'");
                                 }
                                 mask |= SnapResult::bit(*kind);
                             }
                             snapper.setKinds(mask);
                         }
                         const SnapResult hit = snapper.snapAligned(BLPoint(x, y), zoom);
                         std::vector<std::pair<double, double>> lines;
                         if (hit.references > 0) {
                             lines.emplace_back(hit.reference.x, hit.reference.y);
                         }
                         if (hit.references > 1) {
                             lines.emplace_back(hit.reference2.x, hit.reference2.y);
                         }
                         return py::make_tuple(hit.point.x, hit.point.y, std::string(SnapResult::kindName(hit.kind)), lines);
                     },
                     py::arg("x"), py::arg("y"), py::arg("kinds") = py::none(), py::arg("zoom") = 1.0, py::arg("options") = py::none(),
                     "What the pointer of a drawing tool would snap to at (x, y), in document points, within 8 screen pixels at `zoom`: the guides, the artwork, the "
                     "artboards and the trace shapes, then what it lines up with. Returns (x, y, kind, lines): kind is 'none', 'corner', 'midpoint', 'center', "
                     "'intersection', 'edge', 'guide', 'align', 'anchor', 'path', 'baseline' or 'grid'; lines holds the one or two (x, y) points it lines up with. "
                     "`kinds` is a list of these names to look for; None looks for all. Raises for another name. Follows `options` (a SnapOptions) when given, "
                     "else the editor's `snap_options`, else has every snap on but the grid's.")
                .def_property("snap_options",[](const ScriptDocument& d) {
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
                .def("trace_image_to_image", [](const ScriptDocument& d, std::size_t index, const ScriptObject& parent) {
                         return wrapObject(d.guard(), d.get().imageFromTrace(index, parent.liveRef()));
                     }, py::arg("index"), py::arg("parent"),
                     "Makes a reference picture an Image on top of a layer or group, in the same place and opaque, takes it off the trace layer and "
                     "returns it. The file's bytes are embedded. One undo step. Raises on a bad index, a missing file or a locked layer.")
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
                              [](const ScriptDocument& d, bool locked) { d.get().setTraceLocked(locked); }, "A locked layer refuses every edit. Not undoable.");
        }

    }

}
