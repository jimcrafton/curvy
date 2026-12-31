#include "scriptmoduleinternal.h"

#include "curvy/document/pathediting.h"
#include "curvy/document/renderjob.h"

#include <cmath>

namespace curvy {

    namespace scripting::detail {

        void bindDocumentAnimation(py::module_& module) {
            documentClass(module)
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
                .def_property("image_display", [](const ScriptDocument& d) -> py::object {
                         SketchDocument& doc = d.get();
                         const NodeRef shown = doc.imageDisplay();
                         return shown.valid() ? wrapNode(doc, shown) : py::none();
                     }, [](const ScriptDocument& d, const py::object& node) {
                         SketchDocument& doc = d.get();
                         doc.setImageDisplay(node.is_none() ? NodeRef() : refOf(doc, node));
                     },
                     "The node whose picture Camera view, the Preview panel and new outputs take: the end of the chain of image nodes after the "
                     "render node, or the render node itself. Set it to one of those, or None for the render node; one undo step.")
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
                                         std::optional<long long> start, std::optional<long long> end, std::optional<long long> step,
                                         std::optional<std::string> artboard, std::optional<std::string> camera,
                                         std::optional<bool> motionBlur, std::optional<int> samples, const std::optional<std::string>& renderer) {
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
                         overrides.artboard = std::move(artboard);
                         overrides.camera = std::move(camera);
                         overrides.motionBlur = motionBlur;
                         overrides.samples = samples;
                         if (renderer) {
                             if (*renderer != "8bit" && *renderer != "float") {
                                 throw py::value_error("the renderer is '8bit' or 'float'");
                             }
                             overrides.renderer = *renderer == "float" ? RenderPixels::Float : RenderPixels::Bits8;
                         }
                         RenderJob job(doc, output.id, overrides);
                         std::vector<std::string> written;
                         {
                             py::gil_scoped_release released;   // the copy may hold Python nodes, which take the lock to cook
                             written = job.run();
                         }
                         return written;
                     }, py::arg("node") = py::none(), py::kw_only(), py::arg("path") = py::none(), py::arg("start") = py::none(),
                     py::arg("end") = py::none(), py::arg("step") = py::none(), py::arg("artboard") = py::none(),
                     py::arg("camera") = py::none(), py::arg("motion_blur") = py::none(), py::arg("samples") = py::none(),
                     py::arg("renderer") = py::none(),
                     "Renders the output node's frames (start..end every step) to its path from a copy of the graph, so the time and the "
                     "document stay as they are; returns the paths written. path/start/end/step, when given, replace the node's own for this "
                     "render only (the node is not changed); artboard or camera is the name of the one to render instead of render_source; "
                     "motion_blur (True or False) and samples (2 to 64) replace what the camera says; renderer ('8bit' or 'float') replaces the render node's. Blocks until done. Not an undo step.")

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
                .def("poses", [](const ScriptDocument& d, const py::object& node) {
                         SketchDocument& doc = d.get();
                         const NodeRef ref = refOf(doc, node);
                         const auto* edit = dynamic_cast<const jitnodes::EditNode*>(&doc.node(ref));
                         if (edit == nullptr) {
                             const NodeRef found = editNodeOf(doc, ref);
                             edit = found.valid() ? dynamic_cast<const jitnodes::EditNode*>(&doc.node(found)) : nullptr;
                         }
                         py::list out;
                         if (edit == nullptr) {
                             return out;
                         }
                         const double fps = doc.network().fps();
                         const bool keyed = edit->isAnimated(jitnodes::EditNode::poseParam);
                         for (const jitnodes::EditNode::Pose& pose : edit->poses()) {
                             py::dict offsets;
                             for (const jitnodes::PointOffset& one : jitnodes::EditNode::readOffsets(pose.offsets)) {
                                 offsets[py::int_(one.point)] = py::make_tuple(one.dx, one.dy);
                             }
                             out.append(py::make_tuple(keyed ? py::object(py::float_(std::round(pose.key.time * fps * 1e6) / 1e6)) : py::object(py::none()), offsets));
                         }
                         return out;
                     }, py::arg("node"),
                     "The point edits of an edit node, or of the shape it is in, as (frame, offsets) tuples in time order: offsets maps the number of "
                     "a point (as in jitnodes geometry, handles counted) to its (dx, dy). The frame is None for edits without keys. [] without edits. "
                     "The keys are those of its parameter 'pose', for keys, retime_keys, delete_keys, set_key_interp and ease_keys.")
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
                     "both sides bezier; 'free' keeps the stored slopes. One undo step; returns how many changed.");
        }

    }

}
