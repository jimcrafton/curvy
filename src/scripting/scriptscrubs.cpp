#include "scriptmoduleinternal.h"

#include "curvy/services/scrubset.h"

#include <algorithm>
#include <cctype>

namespace curvy {

    namespace scripting::detail {

        ScriptScrubs*& scrubsHost() {
            static ScriptScrubs* host = nullptr;
            return host;
        }

        ScriptScrubs& requireScrubs() {
            ScriptScrubs* host = scrubsHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's scrub keys are not available here");
            }
            return *host;
        }

        // One scrub entry as a script sees it: a snapshot. A field the entry leaves to the parameter's tags is None.
        struct ScriptScrubEntry {
            std::string id, key, param, channel, part;
            std::optional<std::string> name, unit;
            std::optional<double> low, high, rate, scale;
            std::optional<int> digits;
            std::optional<std::vector<double>> snaps;
            bool overridden = false;
        };

        const char* scrubChannelName(ScrubEntry::Channel channel) {
            switch (channel) {
                case ScrubEntry::Channel::Hue:
                    return "hue";
                case ScrubEntry::Channel::Saturation:
                    return "saturation";
                case ScrubEntry::Channel::Brightness:
                    return "brightness";
                default:
                    return "";
            }
        }

        ScriptScrubEntry describeScrub(const ScrubSet& set, const std::string& type, const ScrubTemplate& t) {
            ScriptScrubEntry result;
            result.id = t.id();
            result.key = t.key == 0 ? std::string() : std::string(1, t.key);
            result.param = t.param;
            result.channel = scrubChannelName(t.channel);
            result.part = t.part == ScrubParts::Outline ? "outline" : t.part == ScrubParts::Fill ? "fill" : t.part == ScrubParts::Both ? "both" : "";
            result.name = t.name;
            result.unit = t.unit;
            if (t.hasRange) {
                result.low = t.low;
                result.high = t.high;
            }
            result.rate = t.rate;
            result.scale = t.scale;
            result.digits = t.digits;
            result.snaps = t.snaps;
            result.overridden = set.isOverridden(type, result.id);
            return result;
        }

        void requireScrubType(const ScrubSet& set, const std::string& type) {
            if (set.entries(type) == nullptr && set.defaultEntries(type) == nullptr && !jitnodes::NodeRegistry::instance().has(type)) {
                throw std::invalid_argument("there is no node type '" + type + "'");
            }
        }

        void bindScrubs(py::module_& curvy) {
            py::module_ scrubs = py::module_::import("types").attr("ModuleType")("curvy.scrubs");
            scrubs.attr("__doc__") =
                "The scrub keys per node type: the letters a shape's chip shows and the keys held to scrub a value. The shipped entries with your "
                "changes on top; changes are saved in scrubs.json5 next to the settings. A shape's own scrub: tags come first and are not listed here.";
            py::module_::import("sys").attr("modules")["curvy.scrubs"] = scrubs;
            curvy.attr("scrubs") = scrubs;

            py::class_<ScriptScrubEntry>(scrubs, "Entry",
                                         "One scrub entry of a node type (a snapshot). `id` names it in set_entry: the parameter, or '<group>_<channel>' for a "
                                         "colour channel. A field that is None is left to the parameter's tags.")
                .def_readonly("id", &ScriptScrubEntry::id)
                .def_readonly("key", &ScriptScrubEntry::key, "One capital letter or digit; '' when the entry offers no key.")
                .def_readonly("param", &ScriptScrubEntry::param, "The parameter, or the colour group.")
                .def_readonly("channel", &ScriptScrubEntry::channel, "'hue', 'saturation' or 'brightness' on a colour group; '' on a parameter.")
                .def_readonly("name", &ScriptScrubEntry::name)
                .def_readonly("low", &ScriptScrubEntry::low)
                .def_readonly("high", &ScriptScrubEntry::high)
                .def_readonly("rate", &ScriptScrubEntry::rate, "Stored value per pixel of travel.")
                .def_readonly("scale", &ScriptScrubEntry::scale, "What the shown value is the stored one times (100 shows 0..1 as %).")
                .def_readonly("unit", &ScriptScrubEntry::unit)
                .def_readonly("digits", &ScriptScrubEntry::digits)
                .def_readonly("snaps", &ScriptScrubEntry::snaps, "The values Shift snaps to, stored values.")
                .def_readonly("part", &ScriptScrubEntry::part, "'outline', 'fill' or 'both'; '' leaves it to the node (a stroke the outline, a fill the fill).")
                .def_readonly("overridden", &ScriptScrubEntry::overridden, "True when you changed this entry.")
                .def("__repr__", [](const ScriptScrubEntry& e) { return "Entry('" + e.id + "', '" + e.key + "')"; });

            scrubs.def("types", []() {
                std::vector<std::string> result;
                for (const auto& [type, entries] : requireScrubs().scrubSet().types()) {
                    result.push_back(type);
                }
                return result;
            }, "The node types that have scrub entries, by name.");
            scrubs.def("entries", [](const std::string& type, bool shipped) {
                const ScrubSet& set = requireScrubs().scrubSet();
                requireScrubType(set, type);
                std::vector<ScriptScrubEntry> result;
                const std::vector<ScrubTemplate>* entries = shipped ? set.defaultEntries(type) : set.entries(type);
                if (entries != nullptr) {
                    for (const ScrubTemplate& t : *entries) {
                        result.push_back(describeScrub(set, type, t));
                    }
                }
                return result;
            }, py::arg("type"), py::arg("shipped") = false,
               "A node type's entries in chip order; with shipped=True, as the editor ships them. ValueError for an unknown node type.");
            scrubs.def("set_entry", [](const std::string& type, const std::string& id, const py::kwargs& fields) {
                ScrubTemplate t;
                std::set<std::string> given;
                for (const auto& [nameHandle, value] : fields) {
                    const std::string name = py::cast<std::string>(nameHandle);
                    if (value.is_none()) {
                        throw std::invalid_argument(name + "=None: leave the field out, or reset_entry to go back to the shipped entry");
                    }
                    if (name == "key") {
                        const std::string key = py::cast<std::string>(value);
                        if (key.size() > 1 || (key.size() == 1 && !std::isalnum(static_cast<unsigned char>(key[0])))) {
                            throw std::invalid_argument("the key '" + key + "' is not one letter or digit");
                        }
                        t.key = key.empty() ? char(0) : char(std::toupper(static_cast<unsigned char>(key[0])));
                    } else if (name == "name") {
                        t.name = py::cast<std::string>(value);
                    } else if (name == "unit") {
                        t.unit = py::cast<std::string>(value);
                    } else if (name == "low") {
                        t.hasRange = true;
                        t.low = py::cast<double>(value);
                    } else if (name == "high") {
                        t.hasRange = true;
                        t.high = py::cast<double>(value);
                    } else if (name == "rate") {
                        t.rate = py::cast<double>(value);
                    } else if (name == "scale") {
                        t.scale = py::cast<double>(value);
                    } else if (name == "digits") {
                        const int digits = py::cast<int>(value);
                        if (digits < 0) {
                            throw std::invalid_argument("digits must be 0 or more");
                        }
                        t.digits = digits;
                    } else if (name == "snaps") {
                        t.snaps = py::cast<std::vector<double>>(value);
                    } else if (name == "part") {
                        const std::string part = py::cast<std::string>(value);
                        if (part == "outline") {
                            t.part = ScrubParts::Outline;
                        } else if (part == "fill") {
                            t.part = ScrubParts::Fill;
                        } else if (part == "both") {
                            t.part = ScrubParts::Both;
                        } else {
                            throw std::invalid_argument("the part '" + part + "' is not 'outline', 'fill' or 'both'");
                        }
                    } else {
                        throw std::invalid_argument("unknown field '" + name + "': key, name, low, high, rate, scale, unit, digits, snaps or part");
                    }
                    given.insert(name);
                }
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().setEntry(type, id, t, given));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"),
               "Changes the fields given (key, name, low, high, rate, scale, unit, digits, snaps, part) of one entry, adding it when the type has "
               "none with that id; the fields left out stay as shipped. ValueError (and nothing changes) for an unknown type or field, a bad id, or "
               "a change the type's entries cannot take (a key another entry has, low above high, a rate of zero or less, a snap outside the range).");
            scrubs.def("remove_entry", [](const std::string& type, const std::string& id) {
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().removeEntry(type, id));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"), "Takes an entry away from a node type. ValueError when the type has no entry with that id.");
            scrubs.def("move_entry", [](const std::string& type, const std::string& id, int index) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                const std::vector<ScrubTemplate>* current = host.scrubSet().entries(type);
                std::vector<ScrubTemplate> entries = current != nullptr ? *current : std::vector<ScrubTemplate>();
                const auto found = std::find_if(entries.begin(), entries.end(), [&id](const ScrubTemplate& t) { return t.id() == id; });
                if (found == entries.end()) {
                    throw py::value_error(type + " has no entry '" + id + "'");
                }
                if (index < 0 || index >= int(entries.size())) {
                    throw py::value_error("index " + std::to_string(index) + " is outside the type's " + std::to_string(entries.size()) + " entries");
                }
                const ScrubTemplate moved = *found;
                entries.erase(found);
                entries.insert(entries.begin() + index, moved);
                requireDone(host.scrubSet().setTypeEntries(type, entries));
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id"), py::arg("index"),
               "Moves an entry to `index` in the type's list (the chip's order). ValueError for an id the type lacks or an index outside the list.");
            scrubs.def("available", [](const std::string& type) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                return host.scrubSet().availableIds(type);
            }, py::arg("type"),
               "The ids set_entry could still add to the type: its float parameters and each colour's '<group>_hue' / '_saturation' / "
               "'_brightness', without those it has.");
            scrubs.def("reset", [](const std::string& type, const std::optional<std::string>& id) {
                ScriptScrubs& host = requireScrubs();
                requireScrubType(host.scrubSet(), type);
                if (id) {
                    host.scrubSet().resetEntry(type, *id);
                } else {
                    host.scrubSet().resetType(type);
                }
                host.scrubsChanged();
            }, py::arg("type"), py::arg("id") = py::none(),
               "Puts a node type's entries back as shipped, or with an id only that entry (one you added goes away). ValueError for an unknown type.");
            scrubs.def("reset_all", []() {
                ScriptScrubs& host = requireScrubs();
                host.scrubSet().resetAll();
                host.scrubsChanged();
            }, "Puts every node type's entries back as shipped.");
            scrubs.def("problems", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const ScrubSet::Problem& problem : requireScrubs().scrubSet().problems()) {
                    result.emplace_back(problem.type, problem.message, problem.warning ? "warning" : "error");
                }
                return result;
            }, "What reading the scrub files and checking the entries found, as (node type or '', message, 'error' or 'warning').");
            scrubs.def("import_file", [](const std::string& path) {
                ScriptScrubs& host = requireScrubs();
                requireDone(host.scrubSet().importOverrides(path));
                host.scrubsChanged();
            }, py::arg("path"),
               "Replaces your scrub changes with a scrub file's (what Settings > Scrubbing's Import does); what it skipped is in problems(). "
               "ValueError for a file that cannot be read or is not a json5 object.");
            scrubs.def("export_file", [](const std::string& path) {
                requireDone(requireScrubs().scrubSet().exportOverrides(path));
            }, py::arg("path"), "Writes your scrub changes to a scrub file. ValueError when it cannot be written.");
            scrubs.def("differences", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const ScrubSet::Difference& difference : requireScrubs().scrubSet().differences()) {
                    result.emplace_back(difference.type, difference.summary, difference.detail);
                }
                return result;
            }, "What differs from the shipped keys, as (node type, summary, detail), one per node type you changed.");
            for (const char* name : {"types", "entries", "set_entry", "remove_entry", "move_entry", "available", "reset", "reset_all", "problems",
                                     "import_file", "export_file", "differences"}) {
                scrubs.attr(name) = guarded(scrubs.attr(name));
            }
        }

    }

}
