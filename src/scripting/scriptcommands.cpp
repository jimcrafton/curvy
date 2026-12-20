#include "scriptmoduleinternal.h"

#include "curvy/services/commandregistry.h"
#include "curvy/services/keymap.h"

#include <algorithm>

namespace curvy {

    namespace scripting::detail {

        ScriptCommandHost*& commandHost() {
            static ScriptCommandHost* host = nullptr;
            return host;
        }

        ScriptCommandHost& requireCommandHost() {
            ScriptCommandHost* host = commandHost();
            if (host == nullptr) {
                throw std::runtime_error("the editor's commands are not available here");
            }
            return *host;
        }

        const CommandRegistry::Entry& requireCommand(ScriptCommandHost& host, const std::string& id) {
            const CommandRegistry::Entry* entry = host.commandRegistry().find(id);
            if (entry == nullptr) {
                throw std::invalid_argument("no command '" + id + "'");
            }
            return *entry;
        }

        // The context a call without one means: where the command's first key is bound, "global" for a command with no key.
        std::string defaultContext(ScriptCommandHost& host, const std::string& id) {
            const std::vector<KeyMap::Binding> bindings = host.keyMap().bindingsFor(id);
            return bindings.empty() ? std::string("global") : bindings.front().context;
        }

        void requireContext(const std::string& context) {
            const std::vector<std::string>& known = KeyMap::contexts();
            if (std::find(known.begin(), known.end(), context) == known.end()) {
                std::string list;
                for (const std::string& name : known) {
                    list += (list.empty() ? "" : ", ") + name;
                }
                throw std::invalid_argument("unknown context '" + context + "' (one of " + list + ")");
            }
        }

        std::vector<std::string> keyNames(const std::vector<KeyMap::Key>& keys) {
            std::vector<std::string> names;
            for (const KeyMap::Key& key : keys) {
                names.push_back(KeyMap::formatKey(key));
            }
            return names;
        }

        // One command as a script sees it: a plain value, a snapshot taken by list() / get().
        struct ScriptCommand {
            std::string id, title, category, label;
            bool enabled = true;
            std::optional<bool> checked;   // None: not a switch
            std::map<std::string, std::vector<std::string>> shortcuts;   // context -> keys
        };

        ScriptCommand describeCommand(ScriptCommandHost& host, const CommandRegistry::Entry& entry) {
            ScriptCommand command;
            command.id = entry.id;
            command.title = entry.title;
            command.category = entry.category;
            command.label = entry.label ? entry.label() : std::string();
            if (entry.checked) {
                command.checked = entry.checked();
            }
            command.enabled = host.commandRegistry().enabled(entry.id);
            for (const KeyMap::Binding& binding : host.keyMap().bindingsFor(entry.id)) {
                command.shortcuts[binding.context].push_back(KeyMap::formatKey(binding.key));
            }
            return command;
        }

        // Looked up when needed: a module object captured by a function that outlives the interpreter would be released too late.
        py::object scriptCommandModule() {
            return py::module_::import("sys").attr("modules")["curvy.commands"];
        }

        void bindCommands(py::module_& curvy) {
            py::module_ commands = py::module_::import("types").attr("ModuleType")("curvy.commands");
            commands.attr("__doc__") = "The editor's commands (the things its rings, menus and keys run) and their keyboard shortcuts.";
            py::module_::import("sys").attr("modules")["curvy.commands"] = commands;
            curvy.attr("commands") = commands;

            py::class_<ScriptCommand>(commands, "Command", "One editor command (a snapshot). `id` is its stable name ('tool.traceArc'), `shortcuts` maps a context to its key names.")
                .def_readonly("id", &ScriptCommand::id)
                .def_readonly("title", &ScriptCommand::title)
                .def_readonly("category", &ScriptCommand::category)
                .def_readonly("label", &ScriptCommand::label,
                              "What a ring slot running this command shows now, when the command reports it (the timeline's Curves / Keys); '' when it does not.")
                .def_readonly("enabled", &ScriptCommand::enabled)
                .def_readonly("checked", &ScriptCommand::checked,
                              "For a switch (Snapping on / off), whether it is on now: a ring shows it green with a tick. None for a command that is not a switch.")
                .def_readonly("shortcuts", &ScriptCommand::shortcuts)
                .def("__repr__", [](const ScriptCommand& c) { return "Command('" + c.id + "')"; });

            commands.def("list", [](const std::optional<std::string>& search) {
                ScriptCommandHost& host = requireCommandHost();
                std::vector<ScriptCommand> result;
                for (const CommandRegistry::Entry* entry : host.commandRegistry().search(search.value_or(std::string()))) {
                    result.push_back(describeCommand(host, *entry));
                }
                return result;
            }, py::arg("search") = py::none(),
               "Every command, in registration order, as Command objects. `search` keeps those whose id, title or category contains every word (case-insensitive).");
            commands.def("get", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                return describeCommand(host, requireCommand(host, id));
            }, py::arg("id"), "The Command with this id; ValueError if there is none.");
            commands.def("run", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                if (id == "edit.undo" || id == "edit.redo") {
                    throw std::invalid_argument("use doc.undo() / doc.redo() from a script: the run's undo step is kept as one");
                }
                if (!host.runCommand(id)) {
                    throw std::runtime_error("the command '" + id + "' is not available right now");
                }
            }, py::arg("id"),
               "Runs a command as if its key had been pressed. ValueError for an unknown id; RuntimeError when the command is disabled (no document, for example).");
            commands.def("contexts", []() { return KeyMap::contexts(); },
                         "The contexts a shortcut can belong to: 'global', 'canvas', 'trace', 'graph', 'textInput', 'ring'. A key counts in its context and the ones below it.");
            commands.def("shortcut", [](const std::string& id, const std::optional<std::string>& context) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                const std::string where = context.value_or(defaultContext(host, id));
                requireContext(where);
                return keyNames(host.keyMap().keysFor(id, where));
            }, py::arg("id"), py::arg("context") = py::none(),
               "The key names of a command in one context, e.g. ['Ctrl+Y', 'Ctrl+Shift+Z']. Without a context, the one the command's first key is bound in ('global' when it has none).");
            commands.def("set_shortcut", [](const std::string& id, const py::object& keys, const std::optional<std::string>& context) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                const std::string where = context.value_or(defaultContext(host, id));
                requireContext(where);
                std::vector<std::string> names;
                if (py::isinstance<py::str>(keys)) {
                    if (!keys.cast<std::string>().empty()) {
                        names.push_back(keys.cast<std::string>());
                    }
                } else if (!keys.is_none()) {
                    names = keys.cast<std::vector<std::string>>();
                }
                std::vector<KeyMap::Key> parsed;
                for (const std::string& name : names) {
                    KeyMap::Key key;
                    if (!KeyMap::parseKey(name, key)) {
                        throw std::invalid_argument("'" + name + "' is not a key that can be assigned (Esc, Space and a modifier alone cannot)");
                    }
                    parsed.push_back(key);
                }
                if (!host.keyMap().setKeys(id, where, parsed)) {
                    throw std::invalid_argument("could not set the shortcut of '" + id + "'");
                }
                host.keyMapChanged();
            }, py::arg("id"), py::arg("keys"), py::arg("context") = py::none(),
               "Replaces the keys of a command in one context with `keys` (one name or a list, e.g. 'Ctrl+K'); '' or [] unbinds it there. The change is saved in keymap.json5. ValueError for an unknown command or context, or a key that cannot be assigned.");
            commands.def("reset", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                requireCommand(host, id);
                host.keyMap().reset(id);
                host.keyMapChanged();
            }, py::arg("id"), "Puts the command's shortcuts back to the defaults, in every context.");
            commands.attr("_callbacks") = py::dict();
            commands.def("register", [](const std::string& id, const std::string& title, const py::object& callback, const std::string& category,
                                                const std::string& shortcut, const std::string& context) {
                ScriptCommandHost& host = requireCommandHost();
                if (id.empty() || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '.' || c == '_' || c == '-'; })) {
                    throw std::invalid_argument("a command id is letters, digits, '.', '_' and '-' (like 'my.sortLayers')");
                }
                if (!PyCallable_Check(callback.ptr())) {
                    throw std::invalid_argument("the callback must be callable");
                }
                requireContext(context);
                if (!shortcut.empty()) {
                    KeyMap::Key key;
                    if (!KeyMap::parseKey(shortcut, key)) {
                        throw std::invalid_argument("'" + shortcut + "' is not a key that can be assigned (Esc, Space and a modifier alone cannot)");
                    }
                    if (!KeyMap::allowedIn(context, key)) {
                        throw std::invalid_argument("'" + shortcut + "' needs Ctrl or Alt in the '" + context + "' context: a bare key would fire while typing");
                    }
                }
                const std::string error = host.addScriptCommand(id, title, category, context, shortcut);
                if (!error.empty()) {
                    throw std::invalid_argument(error);
                }
                scriptCommandModule().attr("_callbacks")[py::str(id)] = callback;
                host.keyMapChanged();
            }, py::arg("id"), py::arg("title"), py::arg("callback"), py::arg("category") = "Script", py::arg("shortcut") = "", py::arg("context") = "canvas",
               "Adds your own command to the editor: `callback(doc)` runs, as a script run (one undo step), when the command is chosen from the palette (Ctrl+Shift+P), the Keyboard settings or its shortcut. `shortcut` ('Ctrl+K') is the default key in `context` (default 'canvas'; 'global' and 'textInput' keys need Ctrl or Alt); the user can change it on the Keyboard page. Registering the same id again replaces the command; an id that belongs to a built-in command raises ValueError. The command lasts until the editor closes: run the script again to bring it back.");
            commands.def("unregister", [](const std::string& id) {
                ScriptCommandHost& host = requireCommandHost();
                const std::string error = host.removeScriptCommand(id);
                if (!error.empty()) {
                    throw std::invalid_argument(error);
                }
                py::dict callbacks = scriptCommandModule().attr("_callbacks");
                if (callbacks.contains(py::str(id))) {
                    PyDict_DelItemString(callbacks.ptr(), id.c_str());
                }
                host.keyMapChanged();
            }, py::arg("id"),
               "Removes a command a script added with register(), with its shortcut. Keys the user set for it on the Keyboard page are kept and come back if it is registered again. ValueError for an unknown id or a built-in command.");
            commands.def("_invoke", [](const std::string& id, const py::object& doc) {
                const py::dict callbacks = scriptCommandModule().attr("_callbacks");
                if (!callbacks.contains(py::str(id))) {
                    throw std::invalid_argument("no script command '" + id + "'");
                }
                callbacks[py::str(id)](doc);
            }, py::arg("id"), py::arg("doc"), "Used by the editor to run a registered command's callback.");
            for (const char* name : {"list", "get", "run", "contexts", "shortcut", "set_shortcut", "reset", "register", "unregister"}) {
                commands.attr(name) = guarded(commands.attr(name));
            }
        }

    }

}
