#pragma once

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/services/commandregistry.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/services/keymap.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/action.h>
#include <newui/callback.h>
#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>
#include <newui/runloop.h>

#include <functional>
#include <list>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The workspace's commands: the registry, the key map, one Action per command on the run loop, and running a command by id. It does not
    // know what the commands do; whoever runs a feature adds its commands. Owned by the root view; whoever owns what it is given frees it
    // first. It is built before the WorkspaceContext, which refers to its registry.
    // @reflect ignore=true
    class CommandsController : public newui::Controller {
    public:
        // `settingsPath` is read at the time of use; keymap.json5 sits beside that file, and with an empty path there is no key map file.
        CommandsController(newui::Frame& frame, WorkspaceModel& model, newui::RunLoop& loop, const CanvasView& canvas, const GraphView& graph,
                           const std::string& settingsPath);

        // Like CommandRegistry::add: `owner` is the component whose handler it is, and its commands go when it is freed. Only for the
        // commands there when registerActions() is called; later ones go through define().
        CommandRegistry::Entry& add(newui::Component& owner, std::string id, std::string title, std::string category, std::function<void()> handler);
        // The commands the rings and docs list that are not built yet, as disabled entries (so the palette and the Keyboard page show them).
        // Ids already added are skipped, so this comes after every other command.
        void registerPlannedCommands();
        // Reads the key map and gives every command its Action; the command list is complete by now.
        void registerActions();

        // Adds a command, or starts an existing one over, with its default keys and Action, while the window is up.
        void define(newui::Component& owner, const std::string& id, const std::string& title, const std::string& category,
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
        // Makes `keys` the key map and gives every command Action its bindings; the Settings Keyboard page calls it after each edit.
        void applyKeyMap(const KeyMap& keys);
        void saveKeyMap() const;

        // The label of the task that is running, nothing when idle. Unset: idle.
        newui::Callback<std::optional<std::string>()> busyTask;
        // Which keys are live: the ring's own while one is open, the trace tools' on the canvas while one is current. Unset: no.
        newui::Callback<bool()> ringOpen;
        newui::Callback<bool()> traceActive;
        newui::Delegate<CommandsController> onCommandRun;

    protected:
        void beforeDestruction() override;

    private:
        newui::Action& makeCommandAction(const CommandRegistry::Entry& entry);
        // The Action of a command, null when there is none.
        newui::Action* actionFor(const std::string& command);
        std::string keyMapPath() const;
        std::vector<newui::ActionContext> activeContexts() const;

        newui::Frame& frame_;
        WorkspaceModel& model_;
        newui::RunLoop& loop_;
        const CanvasView& canvas_;
        const GraphView& graph_;
        const std::string& settingsPath_;
        CommandRegistry registry_;
        KeyMap keyMap_;
        std::list<newui::Action> actions_;   // one per registry entry (a list: removing one leaves the others where the run loop points)
        bool actionsRegistered_ = false;
    };

}
