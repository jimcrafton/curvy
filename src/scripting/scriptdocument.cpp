#include "scriptmoduleinternal.h"

#include "curvy/document/pagesnapshot.h"
#include "curvy/base/units.h"

namespace curvy {

    namespace scripting::detail {

        py::class_<ScriptDocument> documentClass(py::module_& module) {
            return py::reinterpret_borrow<py::class_<ScriptDocument>>(module.attr("Document"));
        }

        std::string fileFailure(const std::string& what, const std::string& path, const SketchDocument& document) {
            return "could not " + what + " " + path + (document.lastError().empty() ? std::string() : ": " + document.lastError());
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
                                       "Asset operations that rewrite nodes (update_instances, unlock) as undo steps of the document.");
            bindDocumentItems(module);
            bindDocumentShapes(module);
            bindDocumentTrace(module);
            bindDocumentAnimation(module);
            bindDocumentMetadata(module);

            documentClass(module)
                .def_property("ruler_origin",[](const ScriptDocument& d) { return std::make_pair(d.get().rulerOrigin().x, d.get().rulerOrigin().y); },
                              [](const ScriptDocument& d, const std::pair<double, double>& origin) { d.get().setRulerOrigin(RulerOrigin{origin.first, origin.second}); },
                              "Where the rulers read zero, an (x, y) pair in points from the active artboard's top left (0, 0 by default). Not undoable; raises for a non-finite number.")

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

}
