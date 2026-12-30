#include "scriptmoduleinternal.h"

#include "curvy/services/ringset.h"

#include <algorithm>

namespace curvy {

    namespace scripting::detail {

        ScriptRings*& ringsHost() {
            static ScriptRings* host = nullptr;
            return host;
        }

        ScriptRings& requireRings() {
            ScriptRings* host = ringsHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's ring menus are not available here");
            }
            return *host;
        }

        // One ring as a script sees it: a snapshot. A gap is None in slots.
        struct ScriptRingSlot {
            std::string label, key, command, options;
        };

        struct ScriptRing {
            std::string id, title, caption, hub, openAt, dynamic;
            int bottomSlot = -1;
            bool overridden = false;
            bool user = false;
            py::list slots;
        };

        ScriptRing describeRing(const RingSet& set, const RadialRing& ring) {
            ScriptRing result;
            result.id = ring.id;
            result.title = ring.title;
            result.caption = ring.caption;
            result.hub = ring.hubCommand;
            result.openAt = ring.openAtParent ? "parent" : "pointer";
            result.dynamic = ring.dynamic;
            result.bottomSlot = ring.bottomSlot;
            result.overridden = set.isOverridden(ring.id);
            result.user = set.isUserRing(ring.id);
            for (const RadialSlot& slot : ring.slots) {
                if (slot.isGap()) {
                    result.slots.append(py::none());
                } else {
                    result.slots.append(py::cast(ScriptRingSlot{slot.label, slot.key, slot.command, slot.optionsCommand}));
                }
            }
            return result;
        }

        void requireDone(const std::string& error) {
            if (!error.empty()) {
                throw std::invalid_argument(error);
            }
        }

        void bindRings(py::module_& curvy) {
            py::module_ rings = py::module_::import("types").attr("ModuleType")("curvy.rings");
            rings.attr("__doc__") = "The editor's ring menus: the shipped rings with your changes on top. Changes are saved in rings.json5 next to the settings.";
            py::module_::import("sys").attr("modules")["curvy.rings"] = rings;
            curvy.attr("rings") = rings;

            py::class_<ScriptRingSlot>(rings, "Slot", "One slot of a ring (a snapshot): its label, key (one capital letter or digit, '' for none), command and option-box command.")
                .def_readonly("label", &ScriptRingSlot::label)
                .def_readonly("key", &ScriptRingSlot::key)
                .def_readonly("command", &ScriptRingSlot::command)
                .def_readonly("options", &ScriptRingSlot::options)
                .def("__repr__", [](const ScriptRingSlot& s) { return "Slot('" + s.label + "', '" + s.command + "')"; });
            py::class_<ScriptRing>(rings, "Ring",
                                   "One ring menu (a snapshot). `id` is also the command that opens it ('ring.create'); `slots` lists its slots clockwise from the top, "
                                   "a gap as None; `overridden` is True when you changed it.")
                .def_readonly("id", &ScriptRing::id)
                .def_readonly("title", &ScriptRing::title, "The hub's name; '{node}' and '{timeline}' are filled in when the ring opens.")
                .def_readonly("caption", &ScriptRing::caption, "What the hub's '...' says it opens.")
                .def_readonly("hub", &ScriptRing::hub, "The command tapping the hub runs.")
                .def_readonly("open_at", &ScriptRing::openAt, "'pointer', or 'parent': where the ring that opened it opened.")
                .def_readonly("dynamic", &ScriptRing::dynamic,
                              "'assets' for a ring whose slots the editor adds each time it opens (the installed assets, recent first), else ''.")
                .def_readonly("bottom_slot", &ScriptRing::bottomSlot, "The slot turned to the bottom; -1 leaves slot 0 at the top.")
                .def_readonly("overridden", &ScriptRing::overridden)
                .def_readonly("user", &ScriptRing::user, "True for a ring of your own (add_ring), False for one the editor ships.")
                .def_readonly("slots", &ScriptRing::slots)
                .def("__repr__", [](const ScriptRing& r) { return "Ring('" + r.id + "')"; });

            rings.def("list", []() {
                const RingSet& set = requireRings().ringSet();
                std::vector<ScriptRing> result;
                for (const RadialRing& ring : set.rings()) {
                    result.push_back(describeRing(set, ring));
                }
                return result;
            }, "Every ring, as Ring objects, your changes applied.");
            rings.def("get", [](const std::string& id, bool shipped) {
                const RingSet& set = requireRings().ringSet();
                const RadialRing* ring = shipped ? set.findDefault(id) : set.find(id);
                if (ring == nullptr) {
                    throw std::invalid_argument("there is no ring '" + id + "'");
                }
                return describeRing(set, *ring);
            }, py::arg("id"), py::arg("shipped") = false,
               "The Ring with this id, your changes applied; with shipped=True as the editor ships it. ValueError if there is none.");
            rings.def("set_slot", [](const std::string& ring, int index, const std::optional<std::string>& command, const std::string& label,
                                     const std::string& key, const std::string& options) {
                ScriptRings& host = requireRings();
                RadialSlot slot;
                if (command && !command->empty()) {
                    slot = RadialSlot{label, key, *command, options};
                }
                requireDone(host.ringSet().setSlot(ring, index, slot));
                host.ringsChanged();
            }, py::arg("ring"), py::arg("index"), py::arg("command") = py::none(), py::arg("label") = "", py::arg("key") = "", py::arg("options") = "",
               "Replaces slot `index` (0 is the top, then clockwise) of a ring. No command makes the slot a gap, so the other slots keep their directions; "
               "an index past the last slot adds slots. `key` is one capital letter or digit not used by another slot of the ring. "
               "Setting what the shipped ring has drops your change. ValueError for an unknown ring, an index outside 0 to 11, or a bad or taken key.");
            rings.def("set_ring", [](const std::string& ring, const std::optional<std::string>& title, const std::optional<std::string>& caption,
                                     const std::optional<std::string>& hub) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().setRing(ring, title, caption, hub));
                host.ringsChanged();
            }, py::arg("ring"), py::arg("title") = py::none(), py::arg("caption") = py::none(), py::arg("hub") = py::none(),
               "Changes a ring's hub: its title, caption and the command tapping it runs. Arguments left None are left as they are. ValueError for an unknown ring.");
            rings.def("add_ring", [](const std::string& id, const std::optional<std::string>& title, const std::string& caption, const std::string& hub,
                                     const std::optional<std::string>& copyOf) {
                ScriptRings& host = requireRings();
                RadialRing ring;
                if (copyOf) {
                    const RadialRing* original = host.ringSet().find(*copyOf);
                    if (original == nullptr) {
                        throw std::invalid_argument("there is no ring '" + *copyOf + "'");
                    }
                    ring = *original;
                    ring.openAtParent = false;
                    ring.bottomSlot = -1;
                }
                ring.id = id;
                ring.title = title.value_or(copyOf ? ring.title : id.substr(std::min<std::size_t>(5, id.size())));
                if (!copyOf || !caption.empty()) {
                    ring.caption = caption;
                }
                if (!copyOf || !hub.empty()) {
                    ring.hubCommand = hub;
                }
                requireDone(host.ringSet().addRing(ring));
                host.ringsChanged();
            }, py::arg("id"), py::arg("title") = py::none(), py::arg("caption") = "", py::arg("hub") = "", py::arg("copy_of") = py::none(),
               "Adds a ring of your own, with no slots, or with copy_of a copy of that ring's slots and hub. Its id ('ring.mine') is also the command "
               "that opens it; put that command in a slot or a context to reach it. ValueError for an id that is not ring.* or is taken.");
            rings.def("remove_ring", [](const std::string& id) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().removeRing(id));
                host.ringsChanged();
            }, py::arg("id"),
               "Removes a ring of your own; slots that opened it become gaps and a context that opened it opens its shipped ring again. "
               "ValueError for a shipped ring (use reset) or an unknown one.");
            rings.def("contexts", []() { return requireRings().ringSet().contextRings(); },
                      "Which ring each place opens: {context: ring id}. The contexts, in the order the editor checks them: 'timeline', 'node', "
                      "'noDocument', 'tracing', 'overPoint', 'overText', 'overShape', 'artboard', 'page', 'workspace'.");
            rings.def("set_context", [](const std::string& context, const std::string& ring) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().setContext(context, ring));
                host.ringsChanged();
            }, py::arg("context"), py::arg("ring"), "Makes `context` open another ring. ValueError for an unknown context or ring.");
            rings.def("reset", [](const std::string& ring) {
                ScriptRings& host = requireRings();
                if (host.ringSet().findDefault(ring) == nullptr && !host.ringSet().isOverridden(ring)) {
                    throw std::invalid_argument("there is no ring '" + ring + "'");
                }
                host.ringSet().reset(ring);
                host.ringsChanged();
            }, py::arg("ring"), "Puts one ring back as the editor ships it. ValueError for an unknown ring.");
            rings.def("reset_context", [](const std::string& context) {
                ScriptRings& host = requireRings();
                const std::vector<std::string>& known = RingSet::contexts();
                if (std::find(known.begin(), known.end(), context) == known.end()) {
                    throw std::invalid_argument("unknown context '" + context + "'");
                }
                host.ringSet().resetContext(context);
                host.ringsChanged();
            }, py::arg("context"), "Makes a context open the ring the editor ships for it.");
            rings.def("reset_all", []() {
                ScriptRings& host = requireRings();
                host.ringSet().resetAll();
                host.ringsChanged();
            }, "Puts every ring and context back as the editor ships them (what the rings.resetAll command does).");
            rings.def("problems", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const RingSet::Problem& problem : requireRings().ringSet().problems()) {
                    result.emplace_back(problem.ring, problem.message, problem.warning ? "warning" : "error");
                }
                return result;
            }, "What reading the ring files found, as (ring id or '', message, 'error' or 'warning').");
            rings.def("import_file", [](const std::string& path) {
                ScriptRings& host = requireRings();
                requireDone(host.ringSet().importOverrides(path));
                host.ringsChanged();
            }, py::arg("path"),
               "Replaces your ring changes and your own rings with a ring file's (what rings.import and Settings > Rings do); what it skipped is in "
               "problems(). ValueError for a file that cannot be read or is not a json5 object.");
            rings.def("export_file", [](const std::string& path) {
                requireDone(requireRings().ringSet().exportOverrides(path));
            }, py::arg("path"), "Writes your ring changes and your own rings to a ring file (what rings.export does). ValueError when it cannot be written.");
            rings.def("differences", []() {
                std::vector<std::tuple<std::string, std::string, std::string>> result;
                for (const RingSet::Difference& difference : requireRings().ringSet().differences()) {
                    const char* kind = difference.kind == RingSet::Difference::Kind::Ring       ? "ring"
                                       : difference.kind == RingSet::Difference::Kind::UserRing ? "yours"
                                                                                                : "context";
                    result.emplace_back(kind, difference.id, difference.detail);
                }
                return result;
            }, "What differs from the shipped rings, as (kind, id, what changed): kind 'ring' (a ring changed), 'yours' (a ring of your own) or "
               "'context' (a context opening another ring), id the ring's id or the context's name.");
            for (const char* name : {"list", "get", "set_slot", "set_ring", "add_ring", "remove_ring", "contexts", "set_context", "reset", "reset_context", "reset_all", "problems",
                                     "import_file", "export_file", "differences"}) {
                rings.attr(name) = guarded(rings.attr(name));
            }
        }

    }

}
