#pragma once

#include "curvy/ui/assets/assetscontroller.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/ui/scripting/pyconsolepanel.h"
#include "curvy/ui/scripting/scripteditorpanel.h"
#include "curvy/scripting/scriptmodule.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/runloop.h>

#include <chrono>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace curvy {

    // One Python file a menu can run.
    // @reflect ignore=true
    struct ScriptFile {
        std::string name;                 // the file name without ".py"
        std::filesystem::path path;
        bool sample = false;              // one of the scripts that come with the app
    };

    // The .py files directly in `folder`, ordered by name without regard to case. Empty when the folder does not exist or cannot be read.
    std::vector<ScriptFile> scriptsIn(const std::filesystem::path& folder, bool sample = false);

    // The text of a script file as Python should get it: a UTF-8 byte order mark dropped. False when the file cannot be read.
    bool readScript(const std::filesystem::path& path, std::string& code);

    // The script lines of the Scripts button's menu: the scripts in `userFolder`, then (after a separator) those in `samplesFolder`. `run`
    // gets the file of the line that was picked. A user folder with no scripts shows one line that says so and does nothing.
    std::vector<PanelMenuEntry> scriptsMenuEntries(const std::filesystem::path& userFolder, const std::filesystem::path& samplesFolder,
                                                   std::function<void(const ScriptFile&)> run);

    // Running Python in the window: the console it is given and what that reaches, the console and editor panels, the status line of a running
    // script, the Scripts menu, the startup and command-line scripts and the commands scripts register. Owned by the root view; whoever owns
    // what it is given frees it first. Freeing it aborts a running script.
    // @reflect ignore=true
    class ScriptingController : public newui::Controller, public ScriptCommandHost {
    public:
        // `console` as setConsole takes it. The two Python panels are made before this, both or neither (none without a console).
        ScriptingController(WorkspaceContext& context, GraphView& graph, CommandsController& commands, CanvasInputController& input,
                            DocumentsController& documents, AssetsController& assets, const SettingsController& settings,
                            ScriptConsole* console, PyConsolePanel* consolePanel, ScriptEditorPanel* editorPanel);

        // Null for none. The console is the application's and outlives the window; the assets are given it too.
        void setConsole(ScriptConsole* console);
        // The Node panel's code fields reach the console and the trust gate.
        void attachNodePanel(NodePanel& panel);
        // The top bar's Scripts button.
        void bindViews(PanelsController& panels);
        // script.run (Run script...) and script.openFolder; before the commands get their Actions.
        void registerCommands();
        // Sets this as what curvy.commands reaches; after the commands have their Actions.
        void wireCommands();

        // ---- ScriptCommandHost (curvy.commands) ----
        CommandRegistry& commandRegistry() override;
        KeyMap& keyMap() override;
        // Skips the busy gate: the script is the task that is busy.
        bool runCommand(const std::string& id) override;
        void keyMapChanged() override;
        // curvy.commands.register: adds (or refreshes) a script's command and its Action. "" when done, else why not.
        std::string addScriptCommand(const std::string& id, const std::string& title, const std::string& category, const std::string& context,
                                     const std::string& key) override;
        // curvy.commands.unregister: removes a command a script registered, with its Action and default keys. "" when done, else why not.
        std::string removeScriptCommand(const std::string& id) override;
        // The parts of the settings that concern scripts.
        void applySettings();

        // Cancels the script that runs; false when none does.
        bool cancelRunning();

        // The command line's `--run`: runs a Python file once nothing else is loading, as if Run was pressed in the editor (the console panel
        // shows it, `args` is `arguments`), then prints what it printed to stdout and its error to stderr. With `exitWhenDone` the window
        // closes when the script does. onExitCode: 0 the script ended normally, 1 it raised, 2 it was cancelled or timed out, 3 the file
        // could not be read, 4 Python is not available.
        void runFile(const std::string& path, std::vector<std::string> arguments, bool exitWhenDone);
        // The window is closing because a command-line run ended: no questions, and its placement is not saved.
        bool closingAfterRun() const { return closingAfterRun_; }
        // Runs every .py in the startup folder (next to settings.json5), in name order, one after the other. A script that fails is reported
        // in the console and the status bar and the rest still run. Does nothing without Python.
        void runStartupScripts();
        std::filesystem::path startupScriptsFolder() const;
        std::filesystem::path userScriptsFolder() const;
        // The lines of the Scripts button's menu as they are now: the recent scripts (Settings::recentScripts), the user's scripts folder
        // (next to the settings file) and the samples, then Run script..., Script editor and Console (ticked while shown) and Open scripts
        // folder, which are commands. A picked script runs like Run in the editor, shown in the console panel, and becomes the most recent.
        std::vector<PanelMenuEntry> menuEntries();
        // Asks for a .py file and runs it as a menu script does (script.run).
        void chooseAndRunScript();

        newui::Delegate<ScriptingController, int> onExitCode;
        // A script ran: whatever shows the selected node's values reads them again.
        newui::Delegate<ScriptingController> onScriptExecuted;
        // The Scripts button was used: the keyboard goes back to the canvas.
        newui::Delegate<ScriptingController> onFocusReleased;

    protected:
        void beforeDestruction() override;

    private:
        void releaseConsole();
        void connectPythonPanels();   // each one's events reach the other
        void showMenu(PanelsController& panels, const newui::Point& screen);
        void runMenuScript(const ScriptFile& file);
        void openScriptsFolder();
        void runNextStartupScript();
        // The status bar line of a running script: how long it has run (and its progress), refreshed every few seconds.
        void startStatus();
        void stopStatus();
        std::string statusText(bool finished = false) const;
        void finishCommandLineRun(int code);
        void flushCommandLineOutput(const std::string& text);
        void cancelCommandLineTimer();

        WorkspaceContext& context_;
        GraphView& graph_;
        CommandsController& commands_;
        CanvasInputController& input_;
        DocumentsController& documents_;
        AssetsController& assets_;
        const SettingsController& settings_;
        ScriptConsole* console_ = nullptr;
        PyConsolePanel* consolePanel_ = nullptr;   // owned by the root view, like the editor
        ScriptEditorPanel* editorPanel_ = nullptr;
        std::deque<ScriptFile> startupQueue_;
        bool startupRunning_ = false;   // the script that is running now came from the startup folder
        newui::RunLoop::TimerHandle statusTimer_ = newui::RunLoop::kInvalidTimerHandle;
        bool statusShown_ = false;
        std::chrono::steady_clock::time_point started_;
        bool commandLineRun_ = false;
        bool exitWhenDone_ = false;
        bool closingAfterRun_ = false;
        newui::RunLoop::TimerHandle commandLineTimer_ = newui::RunLoop::kInvalidTimerHandle;
        std::size_t commandLinePrinted_ = 0;
        std::set<std::string> commandIds_;   // the commands scripts registered (the only ones a script may replace)
        ScriptActivityHost activityHost_;    // what curvy.log, curvy.messages and curvy.tasks use
    };

}
