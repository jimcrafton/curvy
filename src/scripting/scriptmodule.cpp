#include "curvy/scripting/scriptmodule.h"

#include "scriptmoduleinternal.h"

#include "curvy/document/blendmodes.h"
#include "curvy/document/shapetable.h"
#include "curvy/document/textlayout.h"
#include "curvy/services/settings.h"
#include "curvy/scripting/wranglecheck.h"

#include <newui/fontmanager.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace curvy {

    using namespace scripting::detail;

    namespace scripting::detail {

        struct Dispatch {
            std::mutex mutex;
            MainThreadPoster poster;
            std::thread::id mainThread;
            std::atomic<bool> aborting{false};
            ScriptProgress progress;
        };

        Dispatch& dispatch() {
            static Dispatch instance;
            return instance;
        }

        // One call a script thread hands to the main thread. The pointers belong to the waiting thread, which stays blocked until the
        // call finished or was abandoned before it started, so the main thread never sees them after that.
        struct MainCall {
            std::mutex mutex;
            std::condition_variable finishedCondition;
            bool started = false;
            bool finished = false;
            bool abandoned = false;
            bool failed = false;
            PyObject* function = nullptr;
            PyObject* args = nullptr;
            PyObject* kwargs = nullptr;
            // Only touched with the GIL held.
            py::object result;
            py::object error;
        };

        void runMainCall(MainCall& call) {
            {
                std::lock_guard<std::mutex> lock(call.mutex);
                if (call.abandoned) {
                    return;
                }
                call.started = true;
            }
            {
                py::gil_scoped_acquire gil;
                try {
                    const py::object function = py::reinterpret_borrow<py::object>(call.function);
                    const py::args args = py::reinterpret_borrow<py::args>(call.args);
                    const py::kwargs kwargs = py::reinterpret_borrow<py::kwargs>(call.kwargs);
                    call.result = function(*args, **kwargs);
                } catch (py::error_already_set& e) {
                    call.failed = true;
                    call.error = e.value();
                }
            }
            {
                std::lock_guard<std::mutex> lock(call.mutex);
                call.finished = true;
            }
            call.finishedCondition.notify_all();
        }

        py::object callOnMain(const py::object& function, const py::args& args, const py::kwargs& kwargs) {
            Dispatch& state = dispatch();
            MainThreadPoster poster;
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                poster = state.poster;
            }
            if (!poster || std::this_thread::get_id() == state.mainThread) {
                return function(*args, **kwargs);
            }

            auto call = std::make_shared<MainCall>();
            call->function = function.ptr();
            call->args = args.ptr();
            call->kwargs = kwargs.ptr();
            {
                py::gil_scoped_release release;
                poster([call]() { runMainCall(*call); });
                std::unique_lock<std::mutex> lock(call->mutex);
                while (!call->finished) {
                    call->finishedCondition.wait_for(lock, std::chrono::milliseconds(20));
                    if (!call->finished && !call->started && state.aborting.load()) {
                        call->abandoned = true;
                        break;
                    }
                }
            }
            if (call->abandoned) {
                PyErr_SetString(py::module_::import("curvy").attr("Cancelled").ptr(), "the window is closing");
                throw py::error_already_set();
            }
            if (call->failed) {
                py::object error = std::move(call->error);
                PyErr_SetObject(reinterpret_cast<PyObject*>(Py_TYPE(error.ptr())), error.ptr());
                throw py::error_already_set();
            }
            return std::move(call->result);
        }

        py::object guarded(const py::object& original) {
            if (original.is_none()) {
                return original;
            }
            return py::cpp_function([original](const py::args& args, const py::kwargs& kwargs) { return callOnMain(original, args, kwargs); });
        }

        // Replaces every method and property of a class with one that runs on the main thread (see setScriptMainThreadPoster). The
        // constructor and the other construction and pickling hooks stay: they touch nothing shared.
        void guardClass(const py::object& cls) {
            py::module_ builtins = py::module_::import("builtins");
            const py::object propertyType = builtins.attr("property");
            const py::list members = builtins.attr("list")(cls.attr("__dict__").attr("items")());
            for (const py::handle item : members) {
                const py::tuple pair = py::reinterpret_borrow<py::tuple>(item);
                const std::string name = pair[0].cast<std::string>();
                const py::object value = py::reinterpret_borrow<py::object>(pair[1]);
                if (name == "__init__" || name == "__new__" || name == "__del__" || name == "__getstate__" || name == "__setstate__") {
                    continue;
                }
                if (py::isinstance(value, propertyType)) {
                    cls.attr(name.c_str()) = propertyType(guarded(value.attr("fget")), guarded(value.attr("fset")), guarded(value.attr("fdel")),
                                                          value.attr("__doc__"));
                } else if (std::string(py::str(py::type::of(value).attr("__name__"))) == "instancemethod") {
                    const std::string doc = value.attr("__doc__").is_none() ? std::string() : value.attr("__doc__").cast<std::string>();
                    cls.attr(name.c_str()) = py::cpp_function(
                        [value](const py::args& args, const py::kwargs& kwargs) { return callOnMain(value, args, kwargs); },
                        py::name(name.c_str()), py::is_method(cls), py::doc(doc.c_str()));
                }
            }
        }

    }

    void setScriptMainThreadPoster(MainThreadPoster poster) {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.poster = std::move(poster);
    }

    bool hasScriptMainThreadPoster() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        return static_cast<bool>(state.poster);
    }

    namespace scripting::detail {

        std::mutex& fileHookMutex() {
            static std::mutex instance;
            return instance;
        }

        ScriptDocumentFileHook& fileHook() {
            static ScriptDocumentFileHook instance;
            return instance;
        }

        void notifyFileHook(bool contentReplaced) {
            ScriptDocumentFileHook hook;
            {
                std::lock_guard<std::mutex> lock(fileHookMutex());
                hook = fileHook();
            }
            if (hook) {
                hook(contentReplaced);
            }
        }

    }

    void setScriptDocumentFileHook(ScriptDocumentFileHook hook) {
        std::lock_guard<std::mutex> lock(fileHookMutex());
        fileHook() = std::move(hook);
    }

    void setScriptDispatchAborting(bool aborting) {
        dispatch().aborting = aborting;
    }

    ScriptProgress scriptProgress() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        return state.progress;
    }

    void resetScriptProgress() {
        Dispatch& state = dispatch();
        std::lock_guard<std::mutex> lock(state.mutex);
        state.progress = ScriptProgress();
    }

    void setScriptTimelineHost(const ScriptTimelineHost* host) {
        timelineHost() = host;
    }

    void clearScriptTimelineHost(const ScriptTimelineHost* host) {
        if (timelineHost() == host) {
            timelineHost() = nullptr;
        }
    }

    void setScriptActivityHost(const ScriptActivityHost* host) {
        activityHost() = host;
    }

    void clearScriptActivityHost(const ScriptActivityHost* host) {
        if (activityHost() == host) {
            activityHost() = nullptr;
        }
    }

    void setScriptFormatsHost(const FormatRegistry* formats) {
        formatsHost() = formats;
    }

    void clearScriptFormatsHost(const FormatRegistry* formats) {
        if (formatsHost() == formats) {
            formatsHost() = nullptr;
        }
    }

    void setScriptRingsHost(ScriptRings* host) {
        ringsHost() = host;
    }

    void clearScriptRingsHost(const ScriptRings* host) {
        if (ringsHost() == host) {
            ringsHost() = nullptr;
        }
    }

    void setScriptScrubsHost(ScriptScrubs* host) {
        scrubsHost() = host;
    }

    void clearScriptScrubsHost(const ScriptScrubs* host) {
        if (scrubsHost() == host) {
            scrubsHost() = nullptr;
        }
    }

    void setScriptCommandHost(ScriptCommandHost* host) {
        commandHost() = host;
    }

    void clearScriptCommandHost(const ScriptCommandHost* host) {
        if (commandHost() == host) {
            commandHost() = nullptr;
        }
    }

    void registerCurvyModule() {
        dispatch().mainThread = std::this_thread::get_id();
        py::module_ module = py::module_::import("types").attr("ModuleType")("curvy");
        py::module_::import("sys").attr("modules")["curvy"] = module;
        // A BaseException, like KeyboardInterrupt, so a script's `except Exception` does not swallow a cancel.
        module.attr("Cancelled") = py::module_::import("builtins").attr("type")(
            "Cancelled", py::make_tuple(py::handle(PyExc_BaseException)), py::dict());
        bindSwatches(module);
        bindSelection(module);
        bindObject(module);
        bindDocument(module);
        bindGradients(module);
        bindArtboards(module);
        bindCameras(module);
        bindCommands(module);
        bindRings(module);
        bindScrubs(module);
        bindActivity(module);
        bindFormats(module);
        bindTimeline(module);
        bindInput(module);
        module.def("progress", [](float fraction, const std::string& message) {
            Dispatch& state = dispatch();
            std::lock_guard<std::mutex> lock(state.mutex);
            state.progress.fraction = fraction;
            state.progress.message = message;
        }, py::arg("fraction"), py::arg("message") = "",
           "Reports how far the script is (0..1, or negative for unknown) and what it is doing; the console panel shows it while the script runs.");
        module.def("check_wrangle", [](const std::string& code) -> py::object {
            const std::optional<SyntaxProblem> problem = checkWrangle(code);
            if (!problem) {
                return py::none();
            }
            return py::make_tuple(problem->line, problem->column, problem->message);
        }, py::arg("code"),
           "Compiles wrangle code without running it: None when it parses, else (line, column, message), 1-based. What the Node panel's Code editor shows.");
        module.def("to_points", [](double value, const std::string& unit, double ppi) { return units::toPoints(value, lengthUnitFrom(unit), ppi); },
                   py::arg("value"), py::arg("unit"), py::arg("ppi") = 72.0,
                   "A length in 'px', 'pt', 'mm', 'cm', 'in', 'pc', 'm', 'ft' or 'dip' as points (1/72 in), the unit geometry is stored in. 'px' needs the ppi.");
        module.def("from_points", [](double points, const std::string& unit, double ppi) { return units::fromPoints(points, lengthUnitFrom(unit), ppi); },
                   py::arg("points"), py::arg("unit"), py::arg("ppi") = 72.0, "The inverse of to_points.");
        module.def("blend_modes", []() { return blendmodes::names(); }, "The blend modes an object offers, as names (Normal first).");
        module.def("shape_types", []() { return shapeTypes(); }, "The generator types Object.add_shape makes: rect, ellipse, polygon, star, circle, line, curvyText.");
        module.def("font_families", []() { return textfonts::families(); }, "The installed font families by name, as Text.font takes them.");
        module.def("node_types", []() {
                       const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
                       const std::vector<std::string> assets = registry.assetNames();
                       py::list result;
                       for (const std::string& type : registry.typeNames()) {
                           py::dict entry;
                           entry["type"] = type;
                           entry["description"] = registry.description(type);
                           entry["asset"] = std::find(assets.begin(), assets.end(), type) != assets.end();
                           result.append(entry);
                       }
                       return result;
                   },
                   "Every node type doc.add_node takes, assets included, by name: dicts with type, description (one line) and asset (True for an "
                   "installed asset). The editor's Add node commands are node.add.<type>.");
        module.def("node_description", [](const std::string& type) {
                       if (!jitnodes::NodeRegistry::instance().has(type)) {
                           throw py::value_error("there is no node type '" + type + "'");
                       }
                       return jitnodes::NodeRegistry::instance().description(type);
                   }, py::arg("type"), "The node type's one-line description, as the node browser shows it ('' when it has none).");
        module.def("node_info", [](const std::string& type) {
                       const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
                       if (!registry.has(type)) {
                           throw py::value_error("there is no node type '" + type + "'");
                       }
                       const jitnodes::NodeTypeInfo info = registry.info(type);
                       py::dict result;
                       result["type"] = type;
                       result["description"] = info.description;
                       result["icon"] = info.icon;
                       result["author"] = info.author;
                       result["version"] = info.version;
                       result["created"] = info.created;
                       result["modified"] = info.modified;
                       result["tags"] = info.tags;
                       result["help"] = info.help;
                       return result;
                   }, py::arg("type"),
                   "What the node browser shows about a type, as a dict: type, description, icon (an icon name, SVG text or ''), author, version, "
                   "created and modified ('YYYY-MM-DD' or ''), tags (a list) and help. An asset's come from its definition.");
        module.def("wrangle_functions", []() {
            std::vector<std::tuple<std::string, int>> functions;
            for (const WrangleFunction& function : wrangleFunctions()) {
                functions.emplace_back(function.name, function.arity);
            }
            return functions;
        }, "The functions the wrangle language has, as (name, number of arguments).");
        module.def("ui_text_size", []() {
            const Settings::UiTextSize sizes[] = {Settings::UiTextSize::Small, Settings::UiTextSize::Medium, Settings::UiTextSize::Large};
            Settings::UiTextSize nearest = Settings::UiTextSize::Medium;
            for (Settings::UiTextSize size : sizes) {
                if (std::abs(Settings::uiScale(size) - newui::FontManager::uiScale()) < std::abs(Settings::uiScale(nearest) - newui::FontManager::uiScale())) {
                    nearest = size;
                }
            }
            return std::string(Settings::uiTextSizeName(nearest));
        }, "The editor's UI text size (Settings > Appearance): 'small', 'medium' or 'large'.");
        module.def("set_ui_text_size", [](const std::string& name) {
            Settings::UiTextSize size = Settings::UiTextSize::Medium;
            if (!Settings::parseUiTextSize(name, size)) {
                throw py::value_error("set_ui_text_size: '" + name + "' is not 'small', 'medium' or 'large'");
            }
            newui::FontManager::setUiScale(Settings::uiScale(size));
        }, py::arg("size"),
           "Sets the editor's UI text size, as the Settings dialog does: the open panels and bars resize at once and the choice is saved with the "
           "settings. Not an undo step. Raises ValueError for any other name.");

        for (const char* name : {"Selection", "Object", "Image", "Text", "Light", "Path", "Symbol", "Instance", "Artboard", "Camera", "Fill", "Stroke", "Metadata", "MetadataFields",
                                 "Transaction", "Document", "Assets"}) {
            guardClass(module.attr(name));
        }
        for (const char* name : {"log", "messages", "tasks", "formats", "ui_text_size", "set_ui_text_size"}) {
            module.attr(name) = guarded(module.attr(name));
        }
        // Input assets come from the process-global asset library, so these run on the main thread as the jitnodes.assets calls do.
        py::module_ input = module.attr("input");
        for (const char* name : {"assets", "process", "test_strokes", "test_stroke"}) {
            input.attr(name) = guarded(input.attr(name));
        }
        py::module_ inputLibrary = input.attr("library");
        for (const char* name : {"folder", "duplicate", "restore_default"}) {
            inputLibrary.attr(name) = guarded(inputLibrary.attr(name));
        }
        py::module_ jitnodes = py::module_::import("jitnodes");
        for (const char* name : {"Network", "Node", "History"}) {
            guardClass(jitnodes.attr(name));
        }
        // The asset library is process-global and not thread safe, so a script on a worker thread reaches it through the main thread too.
        py::module_ assets = jitnodes.attr("assets");
        guardClass(assets.attr("AssetDef"));
        guardClass(assets.attr("_Restricted"));
        for (const char* name : {"list", "has", "get", "install", "install_directory", "reload", "uninstall", "update_instances", "create", "unlock",
                                 "rename_parameter", "check_scripts", "restricted"}) {
            assets.attr(name) = guarded(assets.attr(name));
        }
    }

    void ScriptDocumentRef::reset(SketchDocument* document) {
        if (document == document_) {
            return;
        }
        if (document_ != nullptr) {
            document_->onFreeing().remove(going_);
            going_ = newui::Connection();
        }
        document_ = document;
        if (document_ != nullptr) {
            going_ = document_->onFreeing().add([this](newui::Component&) {
                document_ = nullptr;
                going_ = newui::Connection();
                return newui::SyncReturn(newui::SyncReturn::Ignored);
            });
        }
    }

    void ScriptTransaction::begin(SketchDocument& document) {
        end();
        document_.reset(&document);
        document.undoStack().hold();   // the run loop may turn while a script runs: its steps stay until they are one
        mark_ = document.undoStack().depth();
    }

    void ScriptTransaction::end() {
        if (SketchDocument* document = document_.get()) {
            document->undoStack().mergeSince(mark_, "Script");
            document->undoStack().release();
        }
        document_.reset(nullptr);
    }

    bool ScriptTransaction::covers(const SketchDocument& document) const {
        return document_.get() == &document;
    }

    py::object makeScriptDocument(SketchDocument& document, ScriptTransaction& transaction, SelectionModel* selection, SnapOptions* snap) {
        return py::cast(ScriptDocument(document, transaction, selection, snap));
    }

}
