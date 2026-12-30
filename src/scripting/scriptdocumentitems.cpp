#include "scriptmoduleinternal.h"

#include "curvy/document/objectnode.h"

namespace curvy {

    namespace scripting::detail {

        void bindDocumentItems(py::module_& module) {
            documentClass(module)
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
                .def_property_readonly("symbols", [](const ScriptDocument& d) { return wrapObjects(d.guard(), d.get().symbols()); },
                     "The document's symbols (Symbol objects), in the order they were made.")
                .def("make_symbol", [](const ScriptDocument& d, const py::iterable& items, const std::string& name) {
                         SketchDocument& doc = d.get();
                         std::vector<NodeRef> refs;
                         for (const py::handle item : items) {
                             refs.push_back(refOf(doc, py::reinterpret_borrow<py::object>(item)));
                         }
                         return wrapObject(d.guard(), doc.makeSymbol(refs, name));
                     }, py::arg("items"), py::arg("name") = "",
                     "Makes a symbol of shapes and groups of one layer: they become its definition, the middle of their box its origin, and an instance "
                     "takes their place. One undo step; returns the Instance. RuntimeError with the reason (two layers, a layer, a text without its curve).")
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
                .def("set_displayed", [](const ScriptDocument& d, const py::object& node) { d.get().setNodeDisplayed(refOf(d.get(), node)); });
        }

    }

}
