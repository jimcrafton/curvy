#include "scriptmoduleinternal.h"

#include <cstdio>

namespace curvy {

    namespace scripting::detail {

        // `doc.meta.custom`: the custom fields as a mapping from name to value.
        class ScriptCustomFields {
        public:
            explicit ScriptCustomFields(std::shared_ptr<DocumentGuard> guard) : guard_(std::move(guard)) {}

            const MetadataField& field(const std::string& name) const {
                const MetadataField* found = guard_->get().metadata().field(name);
                if (found == nullptr) {
                    throw py::key_error(name);
                }
                return *found;
            }

            py::object get(const std::string& name) const {
                const MetadataField& found = field(name);
                if (found.type == MetadataFieldType::Number) {
                    return py::float_(std::stod(found.value));
                }
                return py::str(found.value);
            }

            void set(const std::string& name, const py::object& value, const std::optional<std::string>& typeName) const {
                MetadataFieldType type = MetadataFieldType::Text;
                std::string text;
                if (py::isinstance<py::bool_>(value)) {
                    throw py::type_error("a custom field holds text, a number, a date or a colour, not True or False");
                }
                if (py::isinstance<py::int_>(value) || py::isinstance<py::float_>(value)) {
                    char buffer[32];
                    std::snprintf(buffer, sizeof(buffer), "%.17g", value.cast<double>());
                    type = MetadataFieldType::Number;
                    text = buffer;
                } else if (py::isinstance<py::str>(value)) {
                    text = value.cast<std::string>();
                } else {
                    throw py::type_error("a custom field's value is a str, int or float");
                }
                if (typeName) {
                    const std::optional<MetadataFieldType> named = fieldTypeFromName(*typeName);
                    if (!named) {
                        throw std::invalid_argument("type is 'text', 'number', 'date' or 'color'");
                    }
                    type = *named;
                }
                guard_->get().setCustomField(name, type, text);
            }

            std::vector<std::string> names() const {
                std::vector<std::string> out;
                for (const MetadataField& entry : guard_->get().metadata().custom) {
                    out.push_back(entry.name);
                }
                return out;
            }

            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }

        private:
            std::shared_ptr<DocumentGuard> guard_;
        };

        // `doc.meta`: the document's metadata (docs/io-plan.md MD-1).
        class ScriptMetadata {
        public:
            explicit ScriptMetadata(std::shared_ptr<DocumentGuard> guard) : guard_(std::move(guard)) {}

            SketchDocument& document() const { return guard_->get(); }
            const DocumentMetadata& meta() const { return guard_->get().metadata(); }
            const std::shared_ptr<DocumentGuard>& guard() const { return guard_; }

        private:
            std::shared_ptr<DocumentGuard> guard_;
        };

        namespace {

            py::object optionalText(const std::string& text) {
                return text.empty() ? py::none() : py::object(py::str(text));
            }

            py::object locationOf(const std::optional<GeoLocation>& location) {
                if (!location) {
                    return py::none();
                }
                py::dict out;
                out["latitude"] = location->latitude;
                out["longitude"] = location->longitude;
                out["altitude"] = location->altitude ? py::object(py::float_(*location->altitude)) : py::none();
                out["place"] = location->placeName;
                return out;
            }

            std::optional<GeoLocation> locationFrom(const py::object& value) {
                if (value.is_none()) {
                    return std::nullopt;
                }
                if (!py::isinstance<py::dict>(value)) {
                    throw py::type_error("location is None or a dict with latitude, longitude and optionally altitude and place");
                }
                const py::dict entries = value.cast<py::dict>();
                if (!entries.contains("latitude") || !entries.contains("longitude")) {
                    throw std::invalid_argument("a location needs latitude and longitude");
                }
                GeoLocation location;
                location.latitude = entries["latitude"].cast<double>();
                location.longitude = entries["longitude"].cast<double>();
                if (entries.contains("altitude") && !entries["altitude"].is_none()) {
                    location.altitude = entries["altitude"].cast<double>();
                }
                if (entries.contains("place")) {
                    location.placeName = entries["place"].cast<std::string>();
                }
                return location;
            }

            template <SketchDocument::MetadataText Field>
            void textProperty(py::class_<ScriptMetadata>& metadata, const char* name, std::string DocumentMetadata::*member, const char* doc) {
                metadata.def_property(name, [member](const ScriptMetadata& m) { return m.meta().*member; },
                                      [](const ScriptMetadata& m, const std::string& value) { m.document().setMetadataText(Field, value); }, doc);
            }

        }

        void bindDocumentMetadata(py::module_& module) {
            py::class_<ScriptCustomFields>(module, "MetadataFields",
                                           "doc.meta.custom: the custom metadata fields by name, in the order added. A value is a str (text, date, colour) "
                                           "or a float (number). Each change is one undo step.")
                .def("__getitem__", &ScriptCustomFields::get, py::arg("name"))
                .def("__setitem__", [](const ScriptCustomFields& c, const std::string& name, const py::object& value) { c.set(name, value, std::nullopt); },
                     py::arg("name"), py::arg("value"), "A str makes a text field, an int or float a number field.")
                .def("__delitem__", [](const ScriptCustomFields& c, const std::string& name) {
                    (void)c.field(name);
                    c.guard()->get().removeCustomField(name);
                })
                .def("__contains__", [](const ScriptCustomFields& c, const std::string& name) {
                    return c.guard()->get().metadata().field(name) != nullptr;
                })
                .def("__len__", [](const ScriptCustomFields& c) { return c.guard()->get().metadata().custom.size(); })
                .def("__iter__", [](const ScriptCustomFields& c) { return py::iter(py::cast(c.names())); })
                .def("keys", &ScriptCustomFields::names, "The field names, in the order added.")
                .def("set", &ScriptCustomFields::set, py::arg("name"), py::arg("value"), py::arg("type") = py::none(),
                     "Adds or changes a field with an explicit type: 'text', 'number', 'date' (YYYY-MM-DD or YYYY-MM-DDTHH:MM:SSZ) or 'color' "
                     "('#rrggbb' or '#rrggbbaa'). ValueError for a value that is not of the type.")
                .def("type_of", [](const ScriptCustomFields& c, const std::string& name) { return std::string(fieldTypeName(c.field(name).type)); },
                     py::arg("name"), "'text', 'number', 'date' or 'color'.");

            py::class_<ScriptMetadata> metadata(module, "Metadata",
                                                "doc.meta: the document's metadata, saved in the .curvy file. Each change is one undo step and marks the "
                                                "document modified.");
            textProperty<SketchDocument::MetadataText::Title>(metadata, "title", &DocumentMetadata::title, "The document's title.");
            textProperty<SketchDocument::MetadataText::Description>(metadata, "description", &DocumentMetadata::description, "A description.");
            textProperty<SketchDocument::MetadataText::Copyright>(metadata, "copyright", &DocumentMetadata::copyright, "The copyright line.");
            textProperty<SketchDocument::MetadataText::Licence>(metadata, "licence", &DocumentMetadata::licence, "The licence.");
            metadata
                .def_property("authors", [](const ScriptMetadata& m) { return m.meta().authors; },
                              [](const ScriptMetadata& m, const std::vector<std::string>& authors) { m.document().setAuthors(authors); },
                              "A list of names; the first is the author. Empty names are dropped.")
                .def_property("keywords", [](const ScriptMetadata& m) { return m.meta().keywords; },
                              [](const ScriptMetadata& m, const std::vector<std::string>& keywords) { m.document().setKeywords(keywords); },
                              "A list of keywords. Empty ones are dropped.")
                .def_property_readonly("custom", [](const ScriptMetadata& m) { return ScriptCustomFields(m.guard()); },
                                       "The custom fields (a MetadataFields).")
                .def_property("location", [](const ScriptMetadata& m) { return locationOf(m.meta().location); },
                              [](const ScriptMetadata& m, const py::object& value) { m.document().setLocation(locationFrom(value)); },
                              "None, or a dict: latitude (-90..90), longitude (-180..180), altitude (metres or None), place (a name). Set None to "
                              "clear it. ValueError for a value out of range.")
                .def_property_readonly("created", [](const ScriptMetadata& m) { return optionalText(m.meta().created); },
                                       "When the document was first saved (UTC, ISO 8601), or None.")
                .def_property_readonly("modified", [](const ScriptMetadata& m) { return optionalText(m.meta().modified); },
                                       "When the document was last saved (UTC, ISO 8601), or None.")
                .def_property_readonly("saved_version", [](const ScriptMetadata& m) -> py::object {
                    const int version = m.document().savedFormatVersion();
                    return version > 0 ? py::object(py::int_(version)) : py::none();
                }, "The format version of the file the document was last opened from or saved to, or None.")
                .def_property_readonly("saved_by", [](const ScriptMetadata& m) { return optionalText(m.document().savedAppVersion()); },
                                       "The version of the curvy that wrote that file, or None.");

            documentClass(module).def_property_readonly("meta", [](const ScriptDocument& d) { return ScriptMetadata(d.guard()); },
                                                        "The document's metadata (a Metadata).");
        }

    }

}
