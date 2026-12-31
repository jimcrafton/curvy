#include "scriptmoduleinternal.h"

#include "curvy/document/dimensions.h"
#include "curvy/document/scrubtags.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/services/scrubset.h"

#include <cctype>

namespace curvy {

    namespace scripting::detail {

        namespace {

            // A text's scrub entries are those of its Text node's chain.
            NodeRef scrubNodeOf(SketchDocument& document, const py::object& node) {
                const NodeRef ref = refOf(document, node);
                return document.isText(ref) ? document.textNodeOf(ref) : ref;
            }

            void addIntensity(std::map<std::string, float>& values, const std::optional<float>& intensity) {
                if (!intensity) {
                    return;
                }
                if (!std::isfinite(*intensity)) {
                    throw py::value_error("an intensity is a finite number of stops");
                }
                values["intensity"] = std::clamp(*intensity, -10.0f, 10.0f);
            }

        }

        void bindDocumentShapes(py::module_& module) {
            documentClass(module)
                .def_property_readonly("selection", [](const ScriptDocument& d) -> py::object {
                    if (d.selection() == nullptr) {
                        return py::none();
                    }
                    return py::cast(ScriptSelection(d.guard(), *d.selection()));
                }, "What is selected in the editor, or None when this run has no editor (tests).")
                .def_property("point_selection", &pointSelectionOf, &setPointSelection,
                              "The points Direct Select has selected: a list of (object, [indices]), the indices into Path.points. Setting it selects those "
                              "shapes as well; [] selects no point. It is not an undo step.")

                .def_property_readonly("images", [](const ScriptDocument& d) { return wrapObjects(d.guard(), d.get().images()); },
                     "Every image in the document (Image objects), bottom first.")
                .def("missing_pictures", [](const ScriptDocument& d) { return d.get().missingPictures(); },
                     "The linked picture files that are gone, sorted. Their images are drawn as crossed boxes until then.")
                .def("relink_picture", [](const ScriptDocument& d, const std::string& missing, const std::string& path) {
                         return d.get().relinkImages(missing, pictureFrom(path, true));
                     }, py::arg("missing"), py::arg("path"),
                     "Every image linked to the file `missing` is linked to `path` from now on, as one undo step. Returns how many there were.")
                .def_property("pictures_in_folder",
                     [](const ScriptDocument& d) { return d.get().pictureStorage() == SketchDocument::PictureStorage::Folder; },
                     [](const ScriptDocument& d, bool on) {
                         d.get().setPictureStorage(on ? SketchDocument::PictureStorage::Folder : SketchDocument::PictureStorage::Package);
                     },
                     "Where save() puts embedded pictures: False in the .curvy file (a zip package then), True in a folder beside it "
                     "(drawing.assets for drawing.curvy), the file staying plain text.")
                .def("missing_fonts", [](const ScriptDocument& d) { return d.get().missingFonts(); },
                     "The names of the fonts its texts ask for that are not installed, sorted. Such a text is drawn in a substitute until then.")
                .def("fonts", [](const ScriptDocument& d) {
                         py::list fonts;
                         for (const SketchDocument::UsedFont& font : d.get().usedFonts()) {
                             py::dict entry;
                             entry["name"] = font.name;
                             entry["installed"] = font.installed;
                             entry["texts"] = font.texts;
                             entry["in_assets"] = font.inAssets;
                             fonts.append(entry);
                         }
                         return fonts;
                     }, "The fonts its texts ask for, sorted by name: a list of dicts (name, installed, texts: how many ask for it, in_assets: those in asset instances).")
                .def("replace_font", [](const ScriptDocument& d, const std::string& font, const std::string& by) { return d.get().replaceFont(font, by); },
                     py::arg("font"), py::arg("by"),
                     "Gives every text in the font `font` the font `by` as one undo step, and returns how many there were. Texts in asset instances stay as they are.")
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
                .def("join", &joinPaths, py::arg("path_a"), py::arg("index_a"), py::arg("path_b"), py::arg("index_b"),
                     "Joins two end points and returns the Path. Two ends of one piece close it; two paths become one, with the look and the place of "
                     "path_a, and path_b goes. Ends within a point of each other become one anchor, others get a straight segment between them. One undo "
                     "step. ValueError for a point that is not an end.")
                .def("to_path", [](const ScriptDocument& d, const py::object& node) { return wrapNode(d.get(), d.get().convertToPath(refOf(d.get(), node))); },
                     py::arg("node"),
                     "Turns a live generator shape (rect, ellipse, polygon, star, circle) or a text into a path holding the outline it makes now, so its points "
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
                                    const std::optional<bool>& evenOdd, const std::optional<float>& intensity) {
                         std::map<std::string, float> values = lookValues(color);
                         if (opacity) {
                             values["opacity"] = *opacity;
                         }
                         if (evenOdd) {
                             values["evenOdd"] = *evenOdd ? 1.0f : 0.0f;
                         }
                         addIntensity(values, intensity);
                         d.get().setShapeLook(refOf(d.get(), node), SketchDocument::LookKind::Fill, values);
                     }, py::arg("node"), py::arg("color"), py::arg("opacity") = py::none(), py::arg("even_odd") = py::none(),
                     py::arg("intensity") = py::none(),
                     "Sets the fill as (r, g, b, a); None hides it. Makes the fill node when the shape has none. opacity is 0..1; even_odd picks the "
                     "even-odd rule for compound paths; intensity is in stops (-10 to 10): each doubles the light, and what goes above white is kept by "
                     "the float renderer. One undo step.")
                .def("set_stroke", [](const ScriptDocument& d, const py::object& node, const OptionalRgba& color, const std::optional<float>& width,
                                      const std::optional<float>& opacity, const std::optional<float>& intensity) {
                         std::map<std::string, float> values = lookValues(color);
                         if (width) {
                             values["width"] = *width;
                         }
                         if (opacity) {
                             values["opacity"] = *opacity;
                         }
                         addIntensity(values, intensity);
                         d.get().setShapeLook(refOf(d.get(), node), SketchDocument::LookKind::Stroke, values);
                     }, py::arg("node"), py::arg("color"), py::arg("width") = py::none(), py::arg("opacity") = py::none(),
                     py::arg("intensity") = py::none(),
                     "Sets the stroke as (r, g, b, a); None hides it. Makes the stroke node when the shape has none. intensity as in set_fill. One undo "
                     "step.")
                .def("fill_intensity", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         const auto look = d.get().shapeLook(refOf(d.get(), node), SketchDocument::LookKind::Fill);
                         return look ? py::cast(look->at("intensity")) : py::none();
                     }, py::arg("node"), "The intensity of the shape's fill node in stops, or None when it has none.")
                .def("stroke_intensity", [](const ScriptDocument& d, const py::object& node) -> py::object {
                         const auto look = d.get().shapeLook(refOf(d.get(), node), SketchDocument::LookKind::Stroke);
                         return look ? py::cast(look->at("intensity")) : py::none();
                     }, py::arg("node"), "The same of its stroke node.")
                .def("scrubs", [](const ScriptDocument& d, const py::object& node, const std::string& part, const std::string& mode,
                                  const std::optional<std::size_t>& character) {
                         py::list list;
                         for (ScrubEntry& entry : scrubEntries(d.get(), scrubNodeOf(d.get(), node), scrubPartOf(part), transformModeArg(mode))) {
                             if (entry.channel == ScrubEntry::Channel::Kerning) {
                                 entry.character = character;
                             }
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
                     }, py::arg("node"), py::arg("part"), py::arg("mode") = "local", py::arg("character") = py::none(),
                     "What the Select tool's scrub chip offers on the shape's 'outline' or 'fill', or on a text's 'glyph' (a letter) or 'gap' (between two; "
                     "`character` is the one after it, as in Text.kerning, and says which pair the kerning is of): a list of dicts (key, label, value and text in "
                     "shown units, minimum, maximum, expression, transform), from the parameters tagged scrub:<key>. `mode` is the Select tool's "
                     "('object' or 'local', as doc.selection.transform_mode): in 'object' the move, rotate and scale keys write the object "
                     "transform; `transform` says which an entry writes ('object', 'local', or None for any other parameter).")
                .def("scrub", [](const ScriptDocument& d, const py::object& node, const std::string& part, const std::string& key, double value,
                                 const std::string& mode, const std::optional<std::size_t>& character) {
                         for (ScrubEntry& entry : scrubEntries(d.get(), scrubNodeOf(d.get(), node), scrubPartOf(part), transformModeArg(mode))) {
                             if (key.size() == 1 && entry.key == char(std::toupper(static_cast<unsigned char>(key[0])))) {
                                 if (entry.expression) {
                                     throw py::value_error(entry.label + " is driven by an expression");
                                 }
                                 if (!entry.refusal.empty()) {
                                     throw py::value_error(entry.refusal);
                                 }
                                 if (entry.channel == ScrubEntry::Channel::Kerning) {
                                     if (!character) {
                                         throw py::value_error("kerning a pair needs `character`, the one after the gap");
                                     }
                                     entry.character = character;
                                 }
                                 d.get().setScrubValue(entry, value);
                                 return;
                             }
                         }
                         throw py::value_error("the " + part + " has no scrub key '" + key + "'");
                     }, py::arg("node"), py::arg("part"), py::arg("key"), py::arg("value"), py::arg("mode") = "local", py::arg("character") = py::none(),
                     "Sets what a held-key scrub of `key` on the shape's 'outline' or 'fill', or a text's 'glyph' or 'gap', sets, in shown units (percent, degrees, points), kept "
                     "in its range; `mode` and `character` as in scrubs. One undo step.")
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
                     "on screen. One undo step; raises when nothing is selected or it has no pivot of that level.");
        }

    }

}
