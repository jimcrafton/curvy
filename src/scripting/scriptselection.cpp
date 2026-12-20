#include "scriptmoduleinternal.h"

#include "curvy/document/dimensions.h"

namespace curvy {

    namespace scripting::detail {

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

    }

}
