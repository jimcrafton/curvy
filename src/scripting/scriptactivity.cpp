#include "scriptmoduleinternal.h"

#include "curvy/services/messagelog.h"
#include "curvy/services/taskcenter.h"

#include <chrono>

namespace curvy {

    namespace scripting::detail {

        const ScriptActivityHost*& activityHost() {
            static const ScriptActivityHost* host = nullptr;
            return host;
        }

        MessageLog& requireLog() {
            const ScriptActivityHost* host = activityHost();
            if (host == nullptr || host->log == nullptr) {
                throw std::runtime_error("the editor's message log is not available here");
            }
            return *host->log;
        }

        TaskCenter& requireTasks() {
            const ScriptActivityHost* host = activityHost();
            if (host == nullptr || host->tasks == nullptr) {
                throw std::runtime_error("the editor's background tasks are not available here");
            }
            return *host->tasks;
        }

        // One log message as a script sees it: a snapshot.
        struct ScriptMessage {
            std::uint64_t serial = 0;
            double time = 0.0;   // seconds since the Unix epoch, as time.time()
            std::string severity, source, text;
        };

        struct ScriptTask {
            int id = 0;
            std::string kind, label, state, message;
            float fraction = -1.0f;
        };

        void bindActivity(py::module_& curvy) {
            py::class_<ScriptMessage>(curvy, "Message", "One entry of the editor's message log (a snapshot).")
                .def_readonly("serial", &ScriptMessage::serial)
                .def_readonly("time", &ScriptMessage::time)
                .def_readonly("severity", &ScriptMessage::severity)
                .def_readonly("source", &ScriptMessage::source)
                .def_readonly("text", &ScriptMessage::text)
                .def("__repr__", [](const ScriptMessage& m) { return "Message(" + m.severity + ", '" + m.text + "')"; });
            py::class_<ScriptTask>(curvy, "Task", "One background task of the editor, such as a render to disk (a snapshot).")
                .def_readonly("id", &ScriptTask::id)
                .def_readonly("kind", &ScriptTask::kind)
                .def_readonly("label", &ScriptTask::label)
                .def_readonly("state", &ScriptTask::state)
                .def_readonly("fraction", &ScriptTask::fraction)
                .def_readonly("message", &ScriptTask::message)
                .def("__repr__", [](const ScriptTask& t) { return "Task(" + std::to_string(t.id) + ", '" + t.label + "', " + t.state + ")"; });

            curvy.def("log", [](const std::string& text, const std::string& severity, const std::string& source) {
                Severity parsed = Severity::info;
                if (!parseSeverity(severity, parsed)) {
                    throw std::invalid_argument("severity is 'info', 'warning' or 'error', not '" + severity + "'");
                }
                requireLog().add(parsed, source, text);
            }, py::arg("text"), py::arg("severity") = "info", py::arg("source") = "script",
               "Adds a line to the editor's message log (the Activity panel), which keeps it to be read later. ValueError for another severity.");
            curvy.def("messages", []() {
                std::vector<ScriptMessage> result;
                for (const LogMessage& message : requireLog().messages()) {
                    ScriptMessage entry;
                    entry.serial = message.serial;
                    entry.time = std::chrono::duration<double>(message.time.time_since_epoch()).count();
                    entry.severity = severityName(message.severity);
                    entry.source = message.source;
                    entry.text = message.text;
                    result.push_back(std::move(entry));
                }
                return result;
            }, "The message log, oldest first, as Message objects.");
            curvy.def("tasks", []() {
                std::vector<ScriptTask> result;
                for (const TaskInfo& info : requireTasks().tasks()) {
                    ScriptTask task;
                    task.id = info.id;
                    task.kind = info.kind;
                    task.label = info.label;
                    task.state = taskStateName(info.state);
                    task.fraction = info.fraction;
                    task.message = info.message;
                    result.push_back(std::move(task));
                }
                return result;
            }, "The editor's background tasks as Task objects: the finished ones still kept, the running one, then the queued ones. "
               "state is 'queued', 'running', 'done', 'failed' or 'cancelled'.");
        }

    }

}
