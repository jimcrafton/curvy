#include "scriptmoduleinternal.h"

#include "curvy/io/drawingimport.h"

namespace curvy {

    namespace scripting::detail {

        const FormatRegistry*& formatsHost() {
            static const FormatRegistry* host = nullptr;
            return host;
        }

        const FormatRegistry& requireFormats() {
            if (formatsHost() == nullptr) {
                throw std::runtime_error("the editor's file formats are not available here");
            }
            return *formatsHost();
        }

        // bool before int: a Python bool is an int too.
        OptionValue optionValueFrom(const std::string& key, const py::handle& value) {
            if (py::isinstance<py::bool_>(value)) {
                return value.cast<bool>();
            }
            if (py::isinstance<py::int_>(value)) {
                return value.cast<int>();
            }
            if (py::isinstance<py::float_>(value)) {
                return value.cast<double>();
            }
            if (py::isinstance<py::str>(value)) {
                return value.cast<std::string>();
            }
            if (py::isinstance<py::list>(value) || py::isinstance<py::tuple>(value)) {
                std::vector<int> pages;
                for (const py::handle page : value) {
                    if (!py::isinstance<py::int_>(page) || py::isinstance<py::bool_>(page)) {
                        throw py::type_error("the option '" + key + "' is a list of page numbers");
                    }
                    pages.push_back(page.cast<int>());
                }
                return pages;
            }
            throw py::type_error("the option '" + key + "' is a bool, an int, a float, a str or a list of ints");
        }

        FormatOptions optionsFrom(const py::kwargs& given) {
            FormatOptions options;
            for (const auto& [key, value] : given) {
                const std::string name = key.cast<std::string>();
                options.set(name, optionValueFrom(name, value));
            }
            return options;
        }

        py::list describeOptions(const std::vector<FormatOption>& options) {
            py::list result;
            for (const FormatOption& option : options) {
                py::dict entry;
                entry["key"] = option.key;
                entry["label"] = option.label;
                entry["help"] = option.help;
                entry["default"] = std::visit([](const auto& value) { return py::object(py::cast(value)); }, option.defaultValue);
                entry["choices"] = option.choices;
                result.append(entry);
            }
            return result;
        }

        void requireOk(const IoResult& result, const std::string& what, const std::string& path) {
            if (!result.ok) {
                throw std::runtime_error("could not " + what + " " + path + ": " + (result.cancelled ? std::string("cancelled") : result.problem));
            }
        }

        void bindFormats(py::module_& curvy) {
            curvy.def("formats", []() {
                py::list result;
                for (const std::unique_ptr<FileFormat>& format : requireFormats().formats()) {
                    py::dict entry;
                    entry["id"] = format->info().id;
                    entry["name"] = format->info().name;
                    entry["extensions"] = format->info().extensions;
                    entry["can_read"] = format->importer() != nullptr;
                    entry["can_write"] = format->exporter() != nullptr;
                    entry["import_options"] = describeOptions(format->importer() != nullptr ? format->importer()->importOptions() : std::vector<FormatOption>());
                    entry["export_options"] = describeOptions(format->exporter() != nullptr ? format->exporter()->exportOptions() : std::vector<FormatOption>());
                    result.append(entry);
                }
                return result;
            }, "The file formats besides .curvy, as dicts: id ('svg'), name, extensions ('.svg'), can_read, can_write, import_options and "
               "export_options. An option is a dict with key (the keyword to pass), label, help, default and choices ([] when free).");

            documentClass(curvy)
                .def("import_file", [](const ScriptDocument& d, const std::string& path, const std::string& format, bool discardChanges,
                                       const py::kwargs& options) {
                         SketchDocument& doc = d.get();
                         const FormatRegistry& formats = requireFormats();
                         const FormatOptions given = optionsFrom(options);
                         if (doc.isModified() && !discardChanges) {
                             throw std::runtime_error("the document has unsaved changes: save it first, or pass discard_changes=True");
                         }
                         IoResult result;
                         {
                             HistoryChange change(*d.guard());
                             TaskProgress progress;
                             result = importInto(formats, path, doc, given, progress, format);
                         }
                         requireOk(result, "import", path);
                         notifyFileHook(true);
                         return result.warnings;
                     }, py::arg("path"), py::arg("format") = "", py::arg("discard_changes") = false,
                     "Replaces the document with a file of another format (SVG, ...; see curvy.formats()), as Import does: untitled, modified, named "
                     "after the file. `format` is a format id; '' picks it by the extension, else the first bytes. Other keywords are the format's "
                     "options. Returns the warnings, a list of str. Refuses unsaved changes unless discard_changes=True. Not undoable; objects and "
                     "nodes from before are gone. RuntimeError, with the document left as it was, when the file cannot be read.")
                .def("place", [](const ScriptDocument& d, const std::string& path, const std::optional<double>& x, const std::optional<double>& y,
                                 const std::string& format, const py::kwargs& options) {
                         SketchDocument& doc = d.get();
                         const FormatRegistry& formats = requireFormats();
                         const FormatOptions given = optionsFrom(options);
                         if (x.has_value() != y.has_value()) {
                             throw py::value_error("place takes both x and y, or neither");
                         }
                         TaskProgress progress;
                         SketchDocument* scratch = doc.createOwned<SketchDocument>();
                         const ImportedDrawing drawing = readDrawing(formats, path, *scratch, given, progress, format);
                         scratch->free();
                         requireOk(drawing.result, "place", path);
                         const std::vector<NodeRef> layers = placeDrawing(doc, drawing, path, x ? std::optional<BLPoint>(BLPoint(*x, *y)) : std::nullopt);
                         return py::make_tuple(wrapObjects(d.guard(), layers), drawing.result.warnings);
                     }, py::arg("path"), py::arg("x") = py::none(), py::arg("y") = py::none(), py::arg("format") = "",
                     "Adds a file of another format to the document: its layers go on top of the document's, as one undo step. The middle of what it "
                     "draws goes to (x, y) in points; without them it keeps its place on the page. `format` and other keywords as for import_file. "
                     "The document's page and metadata stay. Returns (layers, warnings). RuntimeError, changing nothing, when it cannot be read.")
                .def("export_file", [](const ScriptDocument& d, const std::string& path, const std::string& format, bool strict, const py::kwargs& options) {
                         const FormatRegistry& formats = requireFormats();
                         const FormatOptions given = optionsFrom(options);
                         TaskProgress progress;
                         IoResult result;
                         d.get().runLocked([&](const SketchDocument& locked) { result = formats.exportFile(locked, path, given, progress, format, strict); });
                         requireOk(result, "export", path);
                         return result.warnings;
                     }, py::arg("path"), py::arg("format") = "", py::arg("strict") = false,
                     "Writes the document in another format, which `format` (an id) or the path's extension picks. Other keywords are the format's "
                     "options, e.g. doc.export_file('a.svg', precision=1, metadata=False). A PDF gets a page per artboard, or those of "
                     "artboards=[1, 3]; an SVG the active artboard, or with artboard='each' a file per artboard, named by fileName. "
                     "What the format has nothing for is drawn as a picture, pictureResolution pixels to the inch; strict=True writes nothing and raises "
                     "RuntimeError instead (check_export lists it). "
                     "Returns the warnings, a list of str. The document, its own file and its unsaved state stay as they are. RuntimeError for an unknown format or option, or when it cannot be written.")
                .def("check_export", [](const ScriptDocument& d, const std::string& path, const std::string& format, const py::kwargs& options) {
                         const FormatRegistry& formats = requireFormats();
                         const FormatOptions given = optionsFrom(options);
                         TaskProgress progress;
                         PreparedExport prepared;
                         d.get().runLocked([&](const SketchDocument& locked) { prepared = formats.prepareExport(locked, path, given, progress, format); });
                         requireOk(prepared.result, "export", path);
                         py::list found;
                         for (const DrawnPictures::Entry& entry : prepared.result.pictures.entries()) {
                             const NodeRef made = entry.key.empty() ? kNoNode : d.get().nodeForShapeKey(entry.key);
                             const NodeRef object = made.valid() ? d.get().itemOf(made) : kNoNode;
                             py::dict line;
                             line["object"] = object.valid() ? wrapAny(d.guard(), object) : py::object(py::none());
                             line["name"] = entry.object;
                             line["what"] = DrawnPictures::nameOf(entry.kind);
                             line["part"] = entry.part == DrawnPictures::Part::Fill ? "fill" : entry.part == DrawnPictures::Part::Stroke ? "stroke" : "";
                             found.append(line);
                         }
                         return found;
                     }, py::arg("path"), py::arg("format") = "",
                     "What export_file with the same arguments would draw as a picture because the format has nothing for it, without writing a file: a list "
                     "of dicts with object (None for splats), name, what ('conic gradient', 'point gradient', 'function paint' or 'splats') and part ('fill', 'stroke' or ''). "
                     "Empty when everything stays vectors.");
        }

    }

}
