#include "scriptmoduleinternal.h"

#include "curvy/document/objectnode.h"

namespace curvy {

    namespace scripting::detail {

        namespace {

            using RectTuple = std::tuple<double, double, double, double>;

            std::vector<ScriptArtboard> artboardsOf(const ScriptDocument& d) {
                std::vector<ScriptArtboard> result;
                for (const NodeRef& ref : d.get().artboards()) {
                    result.emplace_back(d.guard(), ref);
                }
                return result;
            }

        }

        void bindArtboards(py::module_& module) {
            py::class_<ScriptArtboard>(module, "Artboard", "A named rectangle of the document that a render or an export shows. Edits are undo steps of the document.")
                .def_property("name", [](const ScriptArtboard& a) { return objectLabel(a.document().node(a.ref())); },
                              [](const ScriptArtboard& a, const std::string& name) {
                                  SketchDocument& doc = a.document();
                                  try {
                                      doc.renameArtboard(a.ref(), name);
                                  } catch (const std::runtime_error& error) {
                                      throw py::value_error(error.what());
                                  }
                              },
                              "What people see ('Artboard 1'). Its node is named after it, made into an identifier.")
                .def_property("rect", [](const ScriptArtboard& a) {
                                  const BLRect rect = a.values().rect;
                                  return RectTuple(rect.x, rect.y, rect.w, rect.h);
                              },
                              [](const ScriptArtboard& a, const RectTuple& rect) {
                                  a.document().setArtboardRect(a.ref(), BLRect(std::get<0>(rect), std::get<1>(rect), std::get<2>(rect), std::get<3>(rect)));
                              },
                              "(x, y, width, height) in document points at the current time; the size is made at least 1 by 1.")
                .def_property("background", [](const ScriptArtboard& a) { return rgbaOf(a.values().background); },
                              [](const ScriptArtboard& a, const Rgba& color) { a.document().setArtboardBackground(a.ref(), colorOf(color)); },
                              "(r, g, b, a) in 0..1; alpha 0 is transparent.")
                .def_property("bleed", [](const ScriptArtboard& a) { return a.values().bleed; },
                              [](const ScriptArtboard& a, double bleed) { a.document().setArtboardBleed(a.ref(), bleed); },
                              "The bleed around it in points, 0 or more.")
                .def_property_readonly("id", [](const ScriptArtboard& a) { return a.ref().id; })
                .def_property_readonly("node", [](const ScriptArtboard& a) { return wrapNode(a.document(), a.ref()); },
                                       "Its node in the root graph, as a jitnodes node: key its x, y, width, height, bgR, bgG, bgB, bgAlpha and bleed to animate it.")
                .def_property_readonly("artwork", [](const ScriptArtboard& a) {
                                           SketchDocument& doc = a.document();
                                           py::list items;
                                           for (const NodeRef& item : doc.artworkOn(a.ref())) {
                                               if (dynamic_cast<const ObjectNode*>(&doc.node(item)) != nullptr) {
                                                   items.append(wrapObject(a.guard(), item));
                                               } else {
                                                   items.append(wrapNode(doc, item));
                                               }
                                           }
                                           return items;
                                       },
                                       "The items (whole groups and shapes, an Object or a node each) whose middle lies on it at the current time.")
                .def("move", [](const ScriptArtboard& a, double dx, double dy, bool withArtwork) {
                         a.document().moveArtboard(a.ref(), dx, dy, withArtwork);
                     }, py::arg("dx"), py::arg("dy"), py::arg("with_artwork") = true,
                     "Moves it by (dx, dy) points, with the artwork on it (locked items stay) unless with_artwork is False. One undo step.")
                .def("duplicate", [](const ScriptArtboard& a, double dx, double dy, bool withArtwork) {
                         return ScriptArtboard(a.guard(), a.document().duplicateArtboard(a.ref(), dx, dy, withArtwork).artboard);
                     }, py::arg("dx"), py::arg("dy"), py::arg("with_artwork") = true,
                     "Copies it, and the artwork on it unless with_artwork is False, (dx, dy) points away and returns the copy. One undo step.")
                .def("fit_to_art", [](const ScriptArtboard& a) { a.document().fitArtboardToArt(a.ref()); },
                     "Makes it the box of the artwork on it, out to whole points. Raises when there is none.")
                .def("turn", [](const ScriptArtboard& a) { a.document().turnArtboard(a.ref()); }, "Swaps its width and height; its top left stays.")
                .def("__eq__", [](const ScriptArtboard& a, const py::object& other) {
                    return py::isinstance<ScriptArtboard>(other) && a.same(other.cast<const ScriptArtboard&>());
                }, py::arg("other"))
                .def("__hash__", [](const ScriptArtboard& a) { return std::size_t(a.ref().id); })
                .def("__repr__", [](const ScriptArtboard& a) { return "<curvy.Artboard '" + objectLabel(a.document().node(a.ref())) + "'>"; });

            documentClass(module)
                .def_property_readonly("artboards", &artboardsOf, "The document's artboards, in page order; there is always at least one.")
                .def_property("active_artboard", [](const ScriptDocument& d) -> std::optional<ScriptArtboard> {
                                  const NodeRef active = d.get().activeArtboard();
                                  return active.valid() ? std::optional<ScriptArtboard>(ScriptArtboard(d.guard(), active)) : std::nullopt;
                              },
                              [](const ScriptDocument& d, const ScriptArtboard& artboard) { d.get().setActiveArtboard(artboardRef(d, artboard)); },
                              "The artboard that page_width, page_height, page_color and set_page_size mean, and that is rendered. Not undoable.")
                .def("add_artboard", [](const ScriptDocument& d, double x, double y, double width, double height, const std::string& name) {
                         return ScriptArtboard(d.guard(), d.get().addArtboard(BLRect(x, y, width, height), name));
                     }, py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"), py::arg("name") = "",
                     "Adds a white artboard after the others and returns it; without a name it is 'Artboard <n>'. The active one stays.")
                .def("remove_artboard", [](const ScriptDocument& d, const ScriptArtboard& artboard) {
                         d.get().removeArtboard(artboardRef(d, artboard));
                     }, py::arg("artboard"), "Deletes the artboard, not the artwork on it. Raises for the last one.")
                .def("reorder_artboards", [](const ScriptDocument& d, const std::vector<ScriptArtboard>& order) {
                         std::vector<NodeRef> refs;
                         for (const ScriptArtboard& artboard : order) {
                             refs.push_back(artboardRef(d, artboard));
                         }
                         try {
                             d.get().reorderArtboards(refs);
                         } catch (const std::runtime_error& error) {
                             throw py::value_error(error.what());
                         }
                     }, py::arg("order"), "Sets the page order; `order` names every artboard once.");
        }

    }

}
