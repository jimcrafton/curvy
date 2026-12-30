#include "scriptmoduleinternal.h"

#include "curvy/document/objectnode.h"

#include <cmath>

namespace curvy {

    namespace scripting::detail {

        namespace {

            const SketchDocument::InstanceParam paramOf(const ScriptInstance& instance, const std::string& name) {
                for (const SketchDocument::InstanceParam& param : instance.document().instanceParams(instance.liveRef())) {
                    if (param.name == name) {
                        return param;
                    }
                }
                throw py::key_error("the symbol exposes no '" + name + "'");
            }

            py::object valueOf(const ScriptInstance& instance, const SketchDocument::InstanceParam& param) {
                SketchDocument& doc = instance.document();
                if (param.text) {
                    return py::cast(doc.node(param.node).getString(param.params.front()));
                }
                const auto value = [&](std::size_t i) { return doc.networkOf(param.node.scope).paramValueQuiet(param.node.id, param.params.at(i)); };
                if (param.colour) {
                    return py::cast(Rgba(value(0), value(1), value(2), param.params.size() > 3 ? value(3) : 1.0f));
                }
                return py::cast(value(0));
            }

            void setValue(const ScriptInstance& instance, const std::string& name, const py::object& value) {
                const SketchDocument::InstanceParam param = paramOf(instance, name);
                SketchDocument& doc = instance.document();
                if (param.text) {
                    doc.setGraphString(param.node, param.params.front(), value.cast<std::string>());
                    return;
                }
                std::map<std::string, float> values;
                if (param.colour) {
                    const Rgba colour = value.cast<Rgba>();
                    const float channels[] = {std::get<0>(colour), std::get<1>(colour), std::get<2>(colour), std::get<3>(colour)};
                    for (std::size_t i = 0; i < param.params.size(); ++i) {
                        values[param.params[i]] = channels[i];
                    }
                } else {
                    values[param.params.front()] = value.cast<float>();
                }
                for (const auto& [param_, number] : values) {
                    if (!std::isfinite(number)) {
                        throw std::invalid_argument("the value is not a finite number");
                    }
                }
                doc.setGraphFloats(param.node, values, "Set " + name);
            }

        }

        void bindSymbols(py::module_& module) {
            py::class_<ScriptSymbol, ScriptObject>(module, "Symbol",
                                                   "A symbol's definition: it holds items as a group does, about its origin, and is drawn only by its instances.")
                .def_property_readonly("instances", [](const ScriptSymbol& s) { return wrapObjects(s.guard(), s.document().instancesOf(s.liveRef())); },
                                       "Its instances, those inside other symbols included.")
                .def_property_readonly("exposed", [](const ScriptSymbol& s) {
                                           py::list names;
                                           for (const SketchDocument::ExposedParam& param : s.document().exposedParams(s.liveRef())) {
                                               names.append(param.name);
                                           }
                                           return names;
                                       },
                                       "The names of the parameters its instances show.")
                .def("expose", [](const ScriptSymbol& s, const py::object& node, const std::string& param, const std::string& name) {
                         SketchDocument& doc = s.document();
                         const NodeRef ref = refOf(doc, node);
                         if (!doc.canExpose(ref, param)) {
                             const std::string caption = param == "fill" ? "Fill colour" : param == "stroke" ? "Stroke colour" : std::string();
                             for (const SketchDocument::ExposableParam& each : doc.exposableParams(ref)) {
                                 if (each.param == param || (!caption.empty() && each.caption == caption)) {
                                     return doc.setExposed(each.node, each.param, true, name);
                                 }
                             }
                         }
                         return doc.setExposed(ref, param, true, name);
                     }, py::arg("shape"), py::arg("param"), py::arg("name") = "",
                     "Shows a value of a shape in the symbol (or of one of its nodes) on every instance: 'fill' or 'stroke' for the colour, a size "
                     "such as 'radius' or 'w', or a text's 'text'. Returns the name it got. One undo step; RuntimeError for another parameter.")
                .def("unexpose", [](const ScriptSymbol& s, const std::string& name) {
                         SketchDocument& doc = s.document();
                         for (const SketchDocument::ExposedParam& param : doc.exposedParams(s.liveRef())) {
                             if (param.name == name) {
                                 doc.setExposed(param.node, param.params.front().second, false);
                                 return;
                             }
                         }
                         throw py::key_error("the symbol exposes no '" + name + "'");
                     }, py::arg("name"), "Takes the parameter off the instances again; values of their own go. One undo step.")
                .def("delete", [](const ScriptSymbol& s) { s.document().deleteSymbol(s.liveRef()); },
                     "Detaches every instance and deletes the symbol, as one undo step.")
                .def("__repr__", [](const ScriptSymbol& s) {
                    SketchDocument& doc = s.guard()->get();
                    return !s.stale() && doc.hasNode(s.ref()) ? "Symbol('" + objectLabel(doc.node(s.ref())) + "')" : std::string("Symbol(<gone>)");
                });

            py::class_<ScriptInstance, ScriptObject>(module, "Instance", "An instance of a symbol: an object drawn from the symbol's definition.")
                .def_property_readonly("symbol", [](const ScriptInstance& i) { return wrapOptional(i.guard(), i.document().definitionOf(i.liveRef())); },
                                       "Its Symbol.")
                .def_property_readonly("params", [](const ScriptInstance& i) {
                                           py::dict values;
                                           for (const SketchDocument::InstanceParam& param : i.document().instanceParams(i.liveRef())) {
                                               values[py::cast(param.name)] = valueOf(i, param);
                                           }
                                           return values;
                                       },
                                       "What the symbol exposes, by name, with the value it has here: (r, g, b, a), a number or a string.")
                .def_property_readonly("overrides", [](const ScriptInstance& i) {
                                           py::dict values;
                                           for (const SketchDocument::InstanceParam& param : i.document().instanceParams(i.liveRef())) {
                                               if (param.own) {
                                                   values[py::cast(param.name)] = valueOf(i, param);
                                               }
                                           }
                                           return values;
                                       },
                                       "Those of params that have a value of their own here.")
                .def("set", &setValue, py::arg("name"), py::arg("value"), "Gives an exposed parameter a value of its own. One undo step; KeyError for another name.")
                .def("reset", [](const ScriptInstance& i, const std::string& name) {
                         paramOf(i, name);
                         i.document().resetInstanceParam(i.liveRef(), name);
                     }, py::arg("name"), "Back to the symbol's value. One undo step.")
                .def("detach", [](const ScriptInstance& i) { return wrapObjects(i.guard(), i.document().detachInstance(i.liveRef())); },
                     "The instance becomes copies of the symbol's objects in its place; returns them (one group when it is faded or they cannot keep "
                     "their place alone). One undo step.")
                .def("__repr__", [](const ScriptInstance& i) {
                    SketchDocument& doc = i.guard()->get();
                    return !i.stale() && doc.hasNode(i.ref()) ? "Instance('" + objectLabel(doc.node(i.ref())) + "')" : std::string("Instance(<gone>)");
                });
        }

    }

}
