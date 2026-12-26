#include "curvy/ui/scripting/scriptingcontroller.h"

#include <pyPythonNode.h>
#include "curvy/scripting/scriptconsole.h"
#include "curvy/document/selectionmodel.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/rootview.h>
#include <newui/win32/nativehandles.h>

#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace curvy {

    using namespace newui;

    namespace {

        std::string lowered(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        bool isPython(const std::filesystem::path& path) {
            return lowered(path.extension().string()) == ".py";
        }

    }

    std::vector<ScriptFile> scriptsIn(const std::filesystem::path& folder, bool sample) {
        std::vector<ScriptFile> files;
        std::error_code error;
        std::filesystem::directory_iterator it(folder, error);
        if (error) {
            return files;
        }
        for (const std::filesystem::directory_entry& entry : it) {
            std::error_code ignored;
            if (entry.is_regular_file(ignored) && isPython(entry.path())) {
                ScriptFile file;
                file.name = entry.path().stem().u8string();
                file.path = entry.path();
                file.sample = sample;
                files.push_back(std::move(file));
            }
        }
        std::sort(files.begin(), files.end(), [](const ScriptFile& a, const ScriptFile& b) {
            const std::string left = lowered(a.name);
            const std::string right = lowered(b.name);
            return left != right ? left < right : a.name < b.name;
        });
        return files;
    }

    std::vector<PanelMenuEntry> scriptsMenuEntries(const std::filesystem::path& userFolder, const std::filesystem::path& samplesFolder,
                                                   std::function<void(const ScriptFile&)> run) {
        std::vector<PanelMenuEntry> lines;
        const auto addScripts = [&](const std::vector<ScriptFile>& files) {
            for (const ScriptFile& file : files) {
                PanelMenuEntry line;
                line.text = file.sample ? file.name + " (sample)" : file.name;
                line.run = [run, file]() {
                    if (run) {
                        run(file);
                    }
                };
                lines.push_back(std::move(line));
            }
        };

        const std::vector<ScriptFile> own = scriptsIn(userFolder, false);
        if (own.empty()) {
            PanelMenuEntry none;
            none.text = "No scripts in your scripts folder yet";
            lines.push_back(std::move(none));
        } else {
            addScripts(own);
        }

        const std::vector<ScriptFile> samples = scriptsIn(samplesFolder, true);
        if (!samples.empty()) {
            PanelMenuEntry separator;
            separator.separator = true;
            lines.push_back(std::move(separator));
            addScripts(samples);
        }
        return lines;
    }

    bool readScript(const std::filesystem::path& path, std::string& code) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        code = buffer.str();
        if (code.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            code.erase(0, 3);
        }
        return true;
    }

    ScriptingController::ScriptingController(WorkspaceContext& context, GraphView& graph, CommandsController& commands, CanvasInputController& input,
                                             DocumentsController& documents, AssetsController& assets, const SettingsController& settings,
                                             ScriptConsole* console, PyConsolePanel* consolePanel, ScriptEditorPanel* editorPanel)
        : context_(context), graph_(graph), commands_(commands), input_(input), documents_(documents), assets_(assets), settings_(settings),
          consolePanel_(consolePanel), editorPanel_(editorPanel) {
        activityHost_.log = &context_.log;
        activityHost_.tasks = &context_.tasks;
        setScriptActivityHost(&activityHost_);
        setScriptFormatsHost(&context_.formats);
        setConsole(console);   // before the panels: the editor checks the file it restores with the console
        if (consolePanel_ != nullptr && editorPanel_ != nullptr) {
            connectPythonPanels();
        }
    }

    void ScriptingController::beforeDestruction() {
        clearScriptCommandHost(this);
        clearScriptActivityHost(&activityHost_);
        clearScriptFormatsHost(&context_.formats);
        if (console_ != nullptr) {
            console_->abort();   // a background script edits the document that is about to go
            releaseConsole();
        }
        stopStatus();
        cancelCommandLineTimer();
        context_.loop.cancelPosts(this);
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
                const SketchDocument& shown = context_.document;   // an import has no file
                context_.model.say("A script opened " + (shown.hasFilePath() ? DocumentsController::fileNameOf(shown.filePath()) : shown.name()) +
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
            ::PostMessageW(win32::toHWND(context_.frame.frameHandle()), WM_CLOSE, 0, 0);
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
            context_.loop.postDelayed(this, std::chrono::milliseconds(50), [this, path, arguments, exitWhenDone]() {
                runFile(path, arguments, exitWhenDone);
                return true;
            });
            return;
        }
        std::string code;
        if (!readScript(std::filesystem::u8path(path), code)) {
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

    void ScriptingController::attachNodePanel(NodePanel& panel) {
        connect(panel.onCheckPython, [this](NodePanel&, const std::string& code, std::optional<SyntaxProblem>& problem) {
            if (console_ != nullptr) {
                problem = console_->checkSyntax(code);
            }
            return SyncReturn::Handled;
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
            ::UpdateWindow(win32::toHWND(context_.frame.rootView().windowHandle()));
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
        connect(editorPanel_->onChooseOpen, [this](ScriptEditorPanel&, std::filesystem::path& chosen) {
            FileDialogOptions options;
            options.title = "Open script";
            options.filters.push_back({"Python scripts", "*.py"});
            options.filters.push_back({"All Files", "*.*"});
            std::string file;
            if (Dialog::showOpenFile(context_.frame.frameHandle(), options, file)) {
                chosen = std::filesystem::path(file);
            }
            return SyncReturn::Handled;
        });
        connect(editorPanel_->onChooseSave, [this](ScriptEditorPanel&, const std::filesystem::path& current, std::filesystem::path& chosen) {
            FileDialogOptions options;
            options.title = "Save script";
            options.filters.push_back({"Python scripts", "*.py"});
            options.defaultExtension = "py";
            options.defaultFileName = current.empty() ? std::string("script.py") : current.filename().string();
            std::string file;
            if (Dialog::showSaveFile(context_.frame.frameHandle(), options, file)) {
                chosen = std::filesystem::path(file);
            }
            return SyncReturn::Handled;
        });
        connect(editorPanel_->onMessage, [this](ScriptEditorPanel&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn::Handled;
        });
        if (!settings_.path().empty()) {
            // Next to the settings file, so a run with another --settings file keeps its own script.
            editorPanel_->setScratchFile(std::filesystem::path(settings_.path()).parent_path() / "scratch.py");
        }
        connect(editorPanel_->onCheckSyntax, [this](ScriptEditorPanel&, const std::string& code, std::optional<SyntaxProblem>& problem) {
            problem = console_->checkSyntax(code);
            return SyncReturn::Handled;
        });
        editorPanel_->restoreFile(std::filesystem::u8path(context_.settings.editorFile));
        connect(editorPanel_->onFileChanged, [this](ScriptEditorPanel&, const std::filesystem::path& file) {
            context_.settings.editorFile = file.u8string();
            settings_.save();
            return SyncReturn::Handled;
        });
    }

    void ScriptingController::bindViews(PanelsController& panels) {
        if (auto* button = dynamic_cast<ToolbarButton*>(context_.frame.rootView().findView("scriptsButton"))) {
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

    void ScriptingController::registerCommands() {
        commands_.add(*this, "script.run", "Run script...", "Scripts", [this] { chooseAndRunScript(); });
        commands_.add(*this, "script.openFolder", "Open scripts folder", "Scripts", [this] { openScriptsFolder(); });
    }

    void ScriptingController::openScriptsFolder() {
        const std::filesystem::path folder = userScriptsFolder();
        std::error_code ignored;
        std::filesystem::create_directories(folder, ignored);
        ::ShellExecuteW(nullptr, L"open", folder.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    std::vector<PanelMenuEntry> ScriptingController::menuEntries() {
        const auto run = [this](const ScriptFile& file) { runMenuScript(file); };
        PanelMenuEntry separator;
        separator.separator = true;
        std::vector<PanelMenuEntry> lines;
        for (const std::string& recent : context_.settings.recentScripts) {
            ScriptFile file;
            file.path = std::filesystem::u8path(recent);
            file.name = file.path.stem().u8string();
            PanelMenuEntry line;
            line.text = file.name + " (recent)";
            line.run = [run, file]() { run(file); };
            lines.push_back(std::move(line));
        }
        if (!lines.empty()) {
            lines.push_back(separator);
        }
        for (PanelMenuEntry& line : scriptsMenuEntries(userScriptsFolder(), executableDirectory() / "Resources" / "samples" / "scripts", run)) {
            lines.push_back(std::move(line));
        }
        lines.push_back(separator);
        lines.push_back(commands_.menuEntry("script.run"));
        if (commands_.registry().has("panels.pyeditor")) {
            lines.push_back(commands_.menuEntry("panels.pyeditor", "Script editor"));
            lines.push_back(commands_.menuEntry("panels.pyconsole", "Console"));
        }
        lines.push_back(commands_.menuEntry("script.openFolder"));
        return lines;
    }

    void ScriptingController::chooseAndRunScript() {
        if (console_ == nullptr || !consolePanel_) {
            context_.model.say("Python is not available, so scripts cannot run");
            return;
        }
        FileDialogOptions options;
        options.title = "Run script";
        options.filters.push_back({"Python scripts", "*.py"});
        options.filters.push_back({"All Files", "*.*"});
        std::string chosen;
        if (!Dialog::showOpenFile(context_.frame.frameHandle(), options, chosen) || chosen.empty()) {
            return;
        }
        ScriptFile file;
        file.path = std::filesystem::u8path(chosen);
        file.name = file.path.stem().u8string();
        runMenuScript(file);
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
        if (!readScript(file.path, code)) {
            context_.model.say("Could not read " + file.name + ".py");
            return;
        }
        if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
            context_.model.say(file.name + ".py is empty");
            return;
        }
        context_.settings.addRecentScript(file.path.u8string());
        settings_.save();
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
        for (const ScriptFile& file : scriptsIn(startupScriptsFolder(), false)) {
            startupQueue_.push_back(file);
        }
        runNextStartupScript();
    }

    void ScriptingController::runNextStartupScript() {
        if (documents_.busy()) {   // a file given with --open is still loading
            context_.loop.postDelayed(this, std::chrono::milliseconds(50), [this]() {
                runNextStartupScript();
                return true;
            });
            return;
        }
        while (!startupQueue_.empty()) {
            const ScriptFile file = startupQueue_.front();
            startupQueue_.pop_front();
            std::string code;
            if (!readScript(file.path, code)) {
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
        setScriptCommandHost(this);
    }

    CommandRegistry& ScriptingController::commandRegistry() {
        return commands_.registry();
    }

    KeyMap& ScriptingController::keyMap() {
        return commands_.keyMap();
    }

    bool ScriptingController::runCommand(const std::string& id) {
        const bool ran = commands_.registry().run(id);
        input_.syncOptionsCard();
        return ran;
    }

    void ScriptingController::keyMapChanged() {
        commands_.applyKeyMap(commands_.keyMap());
        commands_.saveKeyMap();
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
            bindings.push_back({context, parsed.key, parsed.mask, parsed.secondKey, parsed.secondMask});
        }
        // The handler runs the callback as a script run, so it gets the document, one undo step, the console's output and its time limit.
        const auto handler = [this, id, title] {
            if (!consolePanel_) {
                context_.model.say("Python is not available, so " + title + " cannot run");
                return;
            }
            consolePanel_->runScript("import curvy.commands\ncurvy.commands._invoke('" + id + "', doc)", title);
        };
        commands_.define(*this, id, title, category, handler, std::move(bindings));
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
