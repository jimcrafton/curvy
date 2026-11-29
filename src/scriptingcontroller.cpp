#include "curvy/scriptingcontroller.h"

#include <pyPythonNode.h>
#include "curvy/scriptconsole.h"
#include "curvy/selectionmodel.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/rootview.h>

#include <windows.h>
#include <shellapi.h>

#include <cstdio>

namespace curvy {

    using namespace newui;

    ScriptingController::ScriptingController(WorkspaceContext& context, GraphView& graph, CommandsController& commands, CanvasInputController& input,
                                             DocumentsController& documents, AssetsController& assets, const SettingsController& settings)
        : context_(context), graph_(graph), commands_(commands), input_(input), documents_(documents), assets_(assets), settings_(settings) {}

    void ScriptingController::beforeDestruction() {
        clearScriptCommandHost(&host_);
        if (console_ != nullptr) {
            console_->abort();   // a background script edits the document that is about to go
            releaseConsole();
        }
        stopStatus();
        cancelCommandLineTimer();
    }

    void ScriptingController::releaseConsole() {
        if (console_ != nullptr) {
            console_->setDocumentFileHook(nullptr);   // the console must not call into this window any more
            console_->setSnapOptions(nullptr);        // it points into the settings, which go with this window
        }
    }

    void ScriptingController::setConsole(ScriptConsole* console) {
        if (console_ != console) {
            releaseConsole();
        }
        console_ = console;
        assets_.setConsole(console);
        if (console == nullptr) {
            return;
        }
        RunLoop* loop = &context_.loop;
        console->setMainThreadPoster([loop](std::function<void()> task) { loop->post(std::move(task)); });
        console->setTimeout(std::chrono::seconds(context_.settings.scriptTimeout ? context_.settings.scriptTimeoutSeconds : 0));
        console->setSnapOptions(&context_.settings.snap);
        console->setDocumentFileHook([this](bool contentReplaced) {
            if (contentReplaced) {
                documents_.showDocument();   // the canvas, graph view and panels show the new file; its saved view is applied
                const std::size_t damaged = context_.document.objectProblems().size();
                context_.model.say("A script opened " + DocumentsController::fileNameOf(context_.document.filePath()) +
                                   (damaged > 0 ? " (" + std::to_string(damaged) + " damaged object(s), not repaired)" : std::string()));
                assets_.fireLoadedEvents();
            } else {
                documents_.showTitle();
            }
        });
    }

    void ScriptingController::applySettings() {
        if (console_ != nullptr) {
            console_->setTimeout(std::chrono::seconds(context_.settings.scriptTimeout ? context_.settings.scriptTimeoutSeconds : 0));
            jitnodes::python::setPythonNodeTimeLimit(std::chrono::seconds(context_.settings.pythonNodeSeconds));
        }
        if (editorPanel_) {
            editorPanel_->applySettings(context_.settings);   // font, tab width and colours
        }
    }

    bool ScriptingController::cancelRunning() {
        if (console_ == nullptr || !console_->running()) {
            return false;
        }
        console_->cancel();
        return true;
    }

    std::string ScriptingController::statusText(bool finished) const {
        const long long seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started_).count();
        const std::string elapsed = seconds >= 60 ? std::to_string(seconds / 60) + " min " + std::to_string(seconds % 60) + " s" : std::to_string(seconds) + " s";
        if (finished) {
            return "Script ended after " + elapsed;
        }
        std::string text = "A script is running";
        if (seconds >= 1) {
            text += " for " + elapsed;
        }
        if (console_ != nullptr) {
            const ScriptProgress progress = console_->progress();
            if (progress.fraction >= 0.0f) {
                text += " (" + std::to_string(int(progress.fraction * 100.0f + 0.5f)) + "%)";
            }
            if (!progress.message.empty()) {
                text += " - " + progress.message;
            }
        }
        return text + " - Esc cancels";
    }

    void ScriptingController::startStatus() {
        started_ = std::chrono::steady_clock::now();
        statusShown_ = false;
        stopStatus();
        // A short script leaves the status bar alone (it would replace the hint a script's own selection change just set); only a
        // script that is still going after a moment gets the line, then every few seconds.
        statusTimer_ = context_.loop.postDelayed(std::chrono::seconds(2), [this]() {
            statusShown_ = true;
            context_.model.say(statusText());
            statusTimer_ = context_.loop.postDelayed(std::chrono::seconds(5), [this]() {
                context_.model.say(statusText());
                return false;
            });
            return true;
        });
    }

    void ScriptingController::stopStatus() {
        if (statusTimer_ != RunLoop::kInvalidTimerHandle) {
            context_.loop.cancelDelayed(statusTimer_);
            statusTimer_ = RunLoop::kInvalidTimerHandle;
        }
    }

    void ScriptingController::flushCommandLineOutput(const std::string& text) {
        if (text.size() > commandLinePrinted_) {
            std::fwrite(text.data() + commandLinePrinted_, 1, text.size() - commandLinePrinted_, stdout);
            std::fflush(stdout);
            commandLinePrinted_ = text.size();
        }
    }

    void ScriptingController::cancelCommandLineTimer() {
        if (commandLineTimer_ != RunLoop::kInvalidTimerHandle) {
            context_.loop.cancelDelayed(commandLineTimer_);
            commandLineTimer_ = RunLoop::kInvalidTimerHandle;
        }
    }

    void ScriptingController::finishCommandLineRun(int code) {
        cancelCommandLineTimer();
        commandLineRun_ = false;
        onExitCode(*this, code);
        if (console_ != nullptr) {
            console_->setArguments({});   // the editor's runs later see no arguments
        }
        if (exitWhenDone_) {
            // The window closes the way the X button closes it, so everything is torn down in the usual order, but without the prompts a
            // batch run could never answer (and without saving the window placement: a batch run is not the user rearranging the window).
            closingAfterRun_ = true;
            ::PostMessageW(context_.frame.frameHandle(), WM_CLOSE, 0, 0);
        }
    }

    void ScriptingController::runFile(const std::string& path, std::vector<std::string> arguments, bool exitWhenDone) {
        exitWhenDone_ = exitWhenDone;
        if (console_ == nullptr || !consolePanel_) {
            std::fprintf(stderr, "curvy: Python is not available, so %s was not run\n", path.c_str());
            finishCommandLineRun(4);
            return;
        }
        if (documents_.busy()) {
            // A file given with --open is still loading.
            context_.loop.postDelayed(std::chrono::milliseconds(50), [this, alive = lifetime(), path, arguments, exitWhenDone]() {
                if (!alive.expired()) {
                    runFile(path, arguments, exitWhenDone);
                }
                return true;
            });
            return;
        }
        std::string code;
        if (!ScriptsMenu::readScript(std::filesystem::u8path(path), code)) {
            std::fprintf(stderr, "curvy: cannot read the script %s\n", path.c_str());
            finishCommandLineRun(3);
            return;
        }
        if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
            finishCommandLineRun(0);   // nothing to run
            return;
        }
        commandLineRun_ = true;
        commandLinePrinted_ = 0;
        console_->setArguments(std::move(arguments));
        consolePanel_->runScript(code, DocumentsController::fileNameOf(path));
        // What the script prints reaches stdout as it goes, not only when it ends: a long batch job can be watched or piped.
        if (commandLineRun_ && console_->running()) {
            commandLineTimer_ = context_.loop.postDelayed(std::chrono::milliseconds(100), [this]() {
                flushCommandLineOutput(console_->outputSoFar());
                return false;
            });
        }
    }

    void ScriptingController::addPanelSpecs(PanelsController& panels) {
        if (console_ == nullptr) {
            return;
        }
        panels.add({"pyconsole", "Python Console", DockSide::Right, false,
                    [this]() -> Panel* {
                        consolePanel_ = context_.frame.rootView().createOwned<PyConsolePanel>(*console_, &context_.document);
                        return consolePanel_.get();
                    },
                    {}});
        panels.add({"pyeditor", "Python Script Editor", DockSide::Right, false,
                    [this]() -> Panel* {
                        editorPanel_ = context_.frame.rootView().createOwned<ScriptEditorPanel>();
                        return editorPanel_.get();
                    },
                    [this]() { connectPythonPanels(); }});
    }

    void ScriptingController::attachNodePanel(NodePanel& panel) {
        panel.onCheckPython.set(*this, [this](const std::string& code) -> std::optional<SyntaxProblem> {
            return console_ != nullptr ? console_->checkSyntax(code) : std::nullopt;
        });
        const auto trustCode = [this](auto&&, const std::string& code) {
            assets_.trustNodeCode(code);
            return SyncReturn::Handled;
        };
        connect(panel.onPythonCodeCommitted, trustCode);
        connect(panel.onPythonCodeAllowed, trustCode);
    }

    void ScriptingController::connectPythonPanels() {
        consolePanel_->setSelection(&graph_.selectionModel());
        connect(consolePanel_->onBeforeRun, [this](PyConsolePanel&) {
            context_.frame.rootView().repaintNow();
            ::UpdateWindow(context_.frame.rootView().windowHandle());
            return SyncReturn::Handled;
        });
        connect(consolePanel_->onFinished, [this](PyConsolePanel&, const ScriptResult& result) {
            if (startupRunning_) {
                startupRunning_ = false;
                if (!result.ok) {
                    context_.model.say("A startup script failed; see the console");
                }
                runNextStartupScript();
                return SyncReturn::Handled;
            }
            if (!commandLineRun_) {
                return SyncReturn::Handled;
            }
            flushCommandLineOutput(result.output);   // the rest: what was printed since the last poll
            if (!result.ok) {
                std::fputs(result.error.c_str(), stderr);
            }
            std::fflush(stdout);
            std::fflush(stderr);
            finishCommandLineRun(result.ok ? 0 : (result.cancelled ? 2 : 1));
            return SyncReturn::Handled;
        });
        connect(consolePanel_->onRunningChanged, [this](PyConsolePanel&, bool running) {
            documents_.setBusy(running, "A script is running");
            if (editorPanel_) {
                editorPanel_->setRunning(running);
            }
            if (running) {
                startStatus();
            } else {
                stopStatus();
                if (statusShown_) {
                    context_.model.say(statusText(true));
                }
            }
            return SyncReturn::Handled;
        });
        connect(consolePanel_->onExecuted, [this](PyConsolePanel&) {
            documents_.showTitle();   // the modified marker is not refreshed while a script runs
            graph_.style().markDirty();
            context_.canvas.style().markDirty();
            onScriptExecuted(*this);
            return SyncReturn::Handled;
        });
        editorPanel_->applySettings(context_.settings);
        connect(editorPanel_->onRun, [this](ScriptEditorPanel&, const std::string& code, const std::string& name) {
            if (consolePanel_) {
                consolePanel_->runScript(code, name);
            }
            return SyncReturn::Handled;
        });
        connect(editorPanel_->onStop, [this](ScriptEditorPanel&) {
            if (consolePanel_) {
                consolePanel_->cancelRun();
            }
            return SyncReturn::Handled;
        });
        editorPanel_->onChooseOpen.set(*this, [this]() {
            FileDialogOptions options;
            options.title = "Open script";
            options.filters.push_back({"Python scripts", "*.py"});
            options.filters.push_back({"All Files", "*.*"});
            std::string file;
            return Dialog::showOpenFile(context_.frame.frameHandle(), options, file) ? std::filesystem::path(file) : std::filesystem::path();
        });
        editorPanel_->onChooseSave.set(*this, [this](const std::filesystem::path& current) {
            FileDialogOptions options;
            options.title = "Save script";
            options.filters.push_back({"Python scripts", "*.py"});
            options.defaultExtension = "py";
            options.defaultFileName = current.empty() ? std::string("script.py") : current.filename().string();
            std::string file;
            return Dialog::showSaveFile(context_.frame.frameHandle(), options, file) ? std::filesystem::path(file) : std::filesystem::path();
        });
        connect(editorPanel_->onMessage, [this](ScriptEditorPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn::Handled;
        });
        if (!settings_.path().empty()) {
            // Next to the settings file, so a run with another --settings file keeps its own script.
            editorPanel_->setScratchFile(std::filesystem::path(settings_.path()).parent_path() / "scratch.py");
        }
        editorPanel_->onCheckSyntax.set(*this, [this](const std::string& code) { return console_->checkSyntax(code); });
        editorPanel_->restoreFile(std::filesystem::u8path(context_.settings.editorFile));
        connect(editorPanel_->onFileChanged, [this](ScriptEditorPanel&, const std::filesystem::path& file) {
            context_.settings.editorFile = file.u8string();
            settings_.save();
            return SyncReturn::Handled;
        });
    }

    void ScriptingController::bindViews(PanelsController& panels) {
        if (auto* button = dynamic_cast<Button*>(context_.frame.rootView().findView("scriptsToggle"))) {
            connect(button->onClick, [this, button, &panels](Control&) {
                showMenu(panels, button->localToScreen(Point(0.0f, button->bounds().height())));
                onFocusReleased(*this);
                return SyncReturn::Handled;
            });
        }
    }

    std::filesystem::path ScriptingController::userScriptsFolder() const {
        const std::string settingsFile = settings_.path().empty() ? Settings::defaultPath() : settings_.path();
        return std::filesystem::u8path(settingsFile).parent_path() / "scripts";
    }

    std::vector<PanelMenuEntry> ScriptingController::menuEntries() {
        return ScriptsMenu::entries(
            userScriptsFolder(), executableDirectory() / "Resources" / "samples" / "scripts",
            [this](const ScriptFile& file) { runMenuScript(file); },
            [this]() {
                const std::filesystem::path folder = userScriptsFolder();
                std::error_code ignored;
                std::filesystem::create_directories(folder, ignored);
                ::ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            });
    }

    void ScriptingController::showMenu(PanelsController& panels, const Point& screen) {
        if (console_ == nullptr || !consolePanel_) {
            context_.model.say("Python is not available, so scripts cannot run");
            return;
        }
        panels.presentMenu(menuEntries(), screen);
    }

    void ScriptingController::runMenuScript(const ScriptFile& file) {
        if (documents_.refuseWhileBusy()) {
            return;
        }
        std::string code;
        if (!ScriptsMenu::readScript(file.path, code)) {
            context_.model.say("Could not read " + file.name + ".py");
            return;
        }
        if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
            context_.model.say(file.name + ".py is empty");
            return;
        }
        consolePanel_->runScript(code, file.name + ".py");
    }

    std::filesystem::path ScriptingController::startupScriptsFolder() const {
        const std::string settingsFile = settings_.path().empty() ? Settings::defaultPath() : settings_.path();
        return std::filesystem::u8path(settingsFile).parent_path() / "startup";
    }

    void ScriptingController::runStartupScripts() {
        if (console_ == nullptr || !consolePanel_ || settings_.path().empty()) {   // a window without a settings file (the tests) never reads the user's folder
            return;
        }
        startupQueue_.clear();
        for (const ScriptFile& file : ScriptsMenu::scriptsIn(startupScriptsFolder(), false)) {
            startupQueue_.push_back(file);
        }
        runNextStartupScript();
    }

    void ScriptingController::runNextStartupScript() {
        if (documents_.busy()) {   // a file given with --open is still loading
            context_.loop.postDelayed(std::chrono::milliseconds(50), [this, alive = lifetime()]() {
                if (!alive.expired()) {
                    runNextStartupScript();
                }
                return true;
            });
            return;
        }
        while (!startupQueue_.empty()) {
            const ScriptFile file = startupQueue_.front();
            startupQueue_.pop_front();
            std::string code;
            if (!ScriptsMenu::readScript(file.path, code)) {
                context_.model.say("Could not read the startup script " + file.name + ".py");
                continue;
            }
            if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
                continue;
            }
            // The next one starts from the console's onFinished, when this one is done.
            startupRunning_ = true;
            consolePanel_->runScript(code, "startup/" + file.name + ".py");
            return;
        }
    }

    void ScriptingController::wireCommands() {
        // A script's commands.run skips the busy gate: the script is the task that is busy.
        host_.commands = &commands_.registry();
        host_.keys = &commands_.keyMap();
        host_.run = [this](const std::string& id) {
            const bool ran = commands_.registry().run(id);
            input_.syncOptionsCard();
            return ran;
        };
        host_.addCommand = [this](const std::string& id, const std::string& title, const std::string& category, const std::string& context,
                                  const std::string& key) { return addScriptCommand(id, title, category, context, key); };
        host_.removeCommand = [this](const std::string& id) { return removeScriptCommand(id); };
        host_.keysChanged = [this] {
            commands_.applyKeyMap(commands_.keyMap());
            commands_.saveKeyMap();
        };
        setScriptCommandHost(&host_);
    }

    std::string ScriptingController::addScriptCommand(const std::string& id, const std::string& title, const std::string& category, const std::string& context,
                                                      const std::string& key) {
        if (commands_.registry().has(id) && commandIds_.count(id) == 0) {
            return "'" + id + "' is a built-in command; pick another id";
        }
        std::vector<CommandRegistry::Binding> bindings;
        if (!key.empty()) {
            KeyMap::Key parsed;
            if (!KeyMap::parseKey(key, parsed) || !KeyMap::allowedIn(context, parsed)) {
                return "'" + key + "' cannot be used in the '" + context + "' context";
            }
            bindings.push_back({context, parsed.key, parsed.mask, parsed.key2, parsed.mask2});
        }
        // The handler runs the callback as a script run, so it gets the document, one undo step, the console's output and its time limit.
        const auto handler = [this, id, title] {
            if (!consolePanel_) {
                context_.model.say("Python is not available, so " + title + " cannot run");
                return;
            }
            consolePanel_->runScript("import curvy.commands\ncurvy.commands._invoke('" + id + "', doc)", title);
        };
        commands_.define(id, title, category, handler, std::move(bindings));
        commandIds_.insert(id);
        return std::string();
    }

    std::string ScriptingController::removeScriptCommand(const std::string& id) {
        if (!commands_.registry().has(id)) {
            return "no command '" + id + "'";
        }
        if (commandIds_.count(id) == 0) {
            return "'" + id + "' is a built-in command and cannot be unregistered";
        }
        commands_.undefine(id);
        commandIds_.erase(id);
        return std::string();
    }

}
