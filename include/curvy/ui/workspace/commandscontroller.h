#pragma once

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/services/commandregistry.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/services/keymap.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/action.h>
#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>

#include <functional>
#include <list>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The workspace's commands: the registry, the key map, one Action per command registered with newui's UIInputManager for this
    // window only (its keys and contexts never reach another window's), and running a command by id. It does not
    // know what the commands do; whoever runs a feature adds its commands. Owned by the root view; whoever owns what it is given frees it
    // first. It is built before the WorkspaceContext, which refers to its registry.
    // @reflect ignore=true
    class CommandsController : public newui::Controller {
    public:
        // `settingsPath` is read at the time of use; keymap.json5 sits beside that file, and with an empty path there is no key map file.
        CommandsController(newui::Frame& frame, WorkspaceModel& model, const CanvasView& canvas, const GraphView& graph, const std::string& settingsPath);

        // Like CommandRegistry::add: `owner` is the component whose handler it is, and its commands go when it is freed. Only for the
        // commands there when registerActions() is called; later ones go through define().
        CommandRegistry::Entry& add(newui::Component& owner, std::string id, std::string title, std::string category, std::function<void()> handler);
        // The commands the rings and docs list that are not built yet, as disabled entries (so the palette and the Keyboard page show them).
        // Ids already added are skipped, so this comes after every other command.
        void registerPlannedCommands();
        // Reads the key map and gives every command its Action; the command list is complete by now.
        void registerActions();

        // Adds a command, or starts an existing one over, with its default keys and Action, while the window is up.
        CommandRegistry::Entry& define(newui::Component& owner, const std::string& id, const std::string& title, const std::string& category,
                    std::function<void()> handler, std::vector<CommandRegistry::Binding> bindings);
        // Removes a command with its Action and default keys; nothing when there is none.
        void undefine(const std::string& id);

        // Runs a command as a key, ring slot or button does: refused while busyTask names a task (unless the command allows it), and said in
        // the status bar when it is not wired or not built. onCommandRun fires afterwards, whatever happened.
        void run(const std::string& command);

        CommandRegistry& registry() { return registry_; }
        const CommandRegistry& registry() const { return registry_; }
        KeyMap& keyMap() { return keyMap_; }
        // The first key of a command in a context a ring user can reach, "" when it has none.
        std::string shortcutFor(const std::string& command) const;
        // A menu line that runs a registered command as run() does: `text` (the command's title when empty), its key, and a tick when the
        // command is a switch that is on. Grey while the command says why it cannot run (Entry::refusal).
        PanelMenuEntry menuEntry(const std::string& command, const std::string& text = std::string());
        // Makes `keys` the key map and gives every command Action its bindings; the Settings Keyboard page calls it after each edit.
        void applyKeyMap(const KeyMap& keys);
        void saveKeyMap() const;
        // A file of the user's beside settings.json5 (keymap.json5, rings.json5); "" for a window without a settings file (the tests).
        std::string userFilePath(const std::string& name) const;

        // The label of the task that is running. Every listener is asked; one that knows of a running task sets it, the others leave it.
        // Left empty: idle.
        newui::Delegate<CommandsController, std::optional<std::string>&> busyTask;
        // Which keys are live: the ring's own while one is open, the trace tools' on the canvas while one is current. Nobody answers: no.
        newui::Delegate<CommandsController, bool&> ringOpen;
        newui::Delegate<CommandsController, bool&> traceActive;
        // Whether the canvas takes this key (mask, key) from the key map, asked only while the canvas has the focus (with a trace tool too)
        // and no ring is open (the scrub chip's keys; Delete for a tool other than Select). Nobody answers: no.
        newui::Delegate<CommandsController, std::uint32_t, std::uint32_t, bool&> canvasClaimsKey;
        // Whether text is being typed on the canvas: its keys are text input then. Nobody answers: no.
        newui::Delegate<CommandsController, bool&> editingText;
        // Fired before a command's handler runs, with its id.
        newui::Delegate<CommandsController, const std::string&> onBeforeCommand;
        newui::Delegate<CommandsController> onCommandRun;

    protected:
        void beforeDestruction() override;

    private:
        newui::Action& makeCommandAction(const CommandRegistry::Entry& entry);
        // The Action of a command, null when there is none.
        newui::Action* actionFor(const std::string& command);
        std::string keyMapPath() const;
        // The contexts of a key sent to target, a view of the main window or of a window it owns.
        std::vector<newui::ActionContext> activeContexts(const newui::View* target);

        newui::Frame& frame_;
        WorkspaceModel& model_;
        const CanvasView& canvas_;
        const GraphView& graph_;
        const std::string& settingsPath_;
        CommandRegistry registry_;
        KeyMap keyMap_;
        std::list<newui::Action> actions_;   // one per registry entry (a list: removing one leaves the others where UIInputManager points)
    };

}
