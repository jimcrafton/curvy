#include "curvy/ui/workspace/commandscontroller.h"

#include <newui/controls.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <filesystem>
#include <utility>

namespace curvy {

    using namespace newui;

    CommandsController::CommandsController(Frame& frame, WorkspaceModel& model, const CanvasView& canvas, const GraphView& graph,
                                           const std::string& settingsPath)
        : frame_(frame), model_(model), canvas_(canvas), graph_(graph), settingsPath_(settingsPath) {}

    CommandRegistry::Entry& CommandsController::add(Component& owner, std::string id, std::string title, std::string category,
                                                    std::function<void()> handler) {
        return registry_.add(owner, std::move(id), std::move(title), std::move(category), std::move(handler));
    }

    void CommandsController::registerPlannedCommands() {
        struct Planned {
            const char* id;
            const char* title;
            const char* category;
        };
        const Planned planned[] = {
            {"tool.polygon", "Polygon", "Tools"}, {"options.polygon", "Polygon options", "Tools"},
            {"tool.star", "Star", "Tools"}, {"options.star", "Star options", "Tools"}, {"tool.line", "Line", "Tools"}, {"tool.pencil", "Freehand", "Tools"},
            {"options.pencil", "Freehand options", "Tools"}, {"tool.text", "Text", "Tools"}, {"dialog.shape", "Shape options...", "Tools"},
            {"tool.directSelect", "Direct select", "Tools"}, {"tool.pen", "Pen", "Tools"}, {"tool.scissors", "Scissors", "Tools"},
            {"tool.eraser", "Eraser", "Tools"}, {"tool.shapeBuilder", "Shape builder", "Tools"}, {"tool.eyedropper", "Eyedropper", "Tools"},
            {"tool.lasso", "Lasso", "Tools"}, {"tool.artboard", "Artboard", "Tools"}, {"tool.rotate", "Rotate", "Tools"}, {"tool.scale", "Scale", "Tools"},
            {"tool.reflect", "Reflect", "Tools"}, {"tool.hand", "Hand", "Tools"}, {"tool.zoom", "Zoom", "Tools"},
            {"file.importPdf", "Import PDF / AI", "File"}, {"file.placeImage", "Place a picture", "File"}, {"file.traceImage", "Trace a picture", "File"},
            {"file.exportImage", "Export image", "File"}, {"file.exportPdf", "Export PDF", "File"}, {"file.exportEps", "Export EPS", "File"},
            {"file.exportArtboards", "Export artboards", "File"}, {"doc.newArtboard", "New artboard", "File"},
            {"dialog.object", "Object properties...", "Object"},
            {"object.flipHorizontal", "Flip horizontally", "Object"}, {"object.lock", "Lock the selection", "Object"},
            {"edit.duplicate", "Duplicate", "Edit"}, {"edit.delete", "Delete", "Edit"},
            {"arrange.bringToFront", "Bring to front", "Arrange"}, {"arrange.bringForward", "Bring forward", "Arrange"},
            {"arrange.sendBackward", "Send backward", "Arrange"}, {"arrange.sendToBack", "Send to back", "Arrange"},
            {"graph.browseNodes", "Browse the node types...", "Add node"}};
        for (const Planned& entry : planned) {
            if (registry_.has(entry.id)) {
                continue;
            }
            const std::string title = entry.title;
            CommandRegistry::Entry& added = registry_.add(*this, entry.id, entry.title, entry.category, [this, title] { model_.say(title + " is not built yet"); });
            added.enabled = [] { return false; };
            added.planned = true;
        }
    }

    // One Action per command, scoped to this window; UIInputManager matches the ones with keys, per context, before any view sees the key.
    void CommandsController::registerActions() {
        UIInputManager& input = UIInputManager::instance();
        const ActionContext global = ActionContext::global();
        input.setContextParent(ActionContext("canvas"), global);
        input.setContextParent(ActionContext("graph"), global);
        input.setContextParent(ActionContext("trace"), ActionContext("canvas"));
        input.setContextParent(ActionContext("textInput"), global);
        input.setContextParent(ActionContext("ring"), global);
        connect(input.activeContexts, [this](UIInputManager&, const View* target, std::vector<ActionContext>& contexts) {
            if (!UIInputManager::inWindowOf(target, frame_.rootView())) {
                return SyncReturn(SyncReturn::Ignored);
            }
            contexts = activeContexts(target);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(input.keyClaimed, [this](UIInputManager&, const View* target, std::uint32_t mask, std::uint32_t key, bool& claimed) {
            if (!UIInputManager::inWindowOf(target, frame_.rootView())) {
                return SyncReturn(SyncReturn::Ignored);
            }
            const std::vector<ActionContext> contexts = activeContexts(target);
            if (contexts.size() == 1 && (contexts.front() == ActionContext("canvas") || contexts.front() == ActionContext("trace"))) {
                canvasClaimsKey.syncCallFirst(*this, mask, key, claimed);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(input.onWaitingForSecondKey,[this](UIInputManager&, bool waiting, std::uint32_t key, std::uint32_t mask) {
            model_.say(waiting ?KeyMap::formatKey(KeyMap::Key{key, mask}) + ", ... (Esc cancels)" : std::string());
            return SyncReturn(SyncReturn::Handled);
        });
        keyMap_.setDefaults(registry_);
        if (!settingsPath_.empty()) {   // a window without a settings file (the tests) never reads the user's keymap
            keyMap_.load(keyMapPath());
        }
        for (const CommandRegistry::Entry& entry : registry_.all()) {
            makeCommandAction(entry);
        }
    }

    Action& CommandsController::makeCommandAction(const CommandRegistry::Entry& entry) {
        Action& action = actions_.emplace_back(CommandId(entry.id), entry.title);
        keyMap_.applyTo(action, entry.id);
        action.onActionPerformed.add([this, id = entry.id](Action&) {
            run(id);
            return SyncReturn::Handled;
        });
        UIInputManager::instance().registerAction(&action, &frame_.rootView());   // a user key can be added to any command later
        return action;
    }

    CommandRegistry::Entry& CommandsController::define(Component& owner, const std::string& id, const std::string& title, const std::string& category,
                                                       std::function<void()> handler, std::vector<CommandRegistry::Binding> bindings) {
        CommandRegistry::Entry& entry = registry_.has(id) ? registry_.replace(owner, id, title, category, std::move(handler))
                                                          : registry_.add(owner, id, title, category, std::move(handler));
        entry.bindings = std::move(bindings);
        keyMap_.addDefaults(entry);
        if (Action* action = actionFor(id)) {
            action->text = title;
            keyMap_.applyTo(*action, id);
        } else {
            makeCommandAction(entry);
        }
        return entry;
    }

    void CommandsController::undefine(const std::string& id) {
        if (!registry_.has(id)) {
            return;
        }
        for (auto it = actions_.begin(); it != actions_.end(); ++it) {
            if (it->commandId().has_value() && it->commandId()->toString() == id) {
                UIInputManager::instance().unregisterAction(&*it);
                actions_.erase(it);
                break;
            }
        }
        keyMap_.removeDefaults(id);
        registry_.remove(id);
    }

    void CommandsController::run(const std::string& command) {
        struct Ran {
            CommandsController& self;
            ~Ran() { self.onCommandRun(self); }
        } ran{*this};
        const CommandRegistry::Entry* entry = registry_.find(command);
        std::optional<std::string> task;
        busyTask.syncCall(*this, task);
        if (task.has_value() && (entry == nullptr || !entry->allowedWhileBusy)) {
            model_.say(*task + " - wait for it to finish, or press Esc to cancel");
            return;
        }
        if (entry == nullptr) {
            model_.say("(" + command + " is not wired yet)");
            return;
        }
        if (entry->planned) {
            model_.say(command.compare(0, 5, "tool.") == 0 ? "The " + command.substr(5) + " tool is not built yet" : entry->title + " is not built yet");
            return;
        }
        registry_.run(command);
    }

    Action* CommandsController::actionFor(const std::string& command) {
        for (Action& action : actions_) {
            if (action.commandId().has_value() && action.commandId()->toString() == command) {
                return &action;
            }
        }
        return nullptr;
    }

    // Not the ring's own or a text field's: this is the hint under a ring slot.
    std::string CommandsController::shortcutFor(const std::string& command) const {
        for (const KeyMap::Binding& binding : keyMap_.bindingsFor(command)) {
            if (binding.context != "ring" && binding.context != "textInput") {
                return KeyMap::formatKey(binding.key);
            }
        }
        return std::string();
    }

    PanelMenuEntry CommandsController::menuEntry(const std::string& command, const std::string& text) {
        PanelMenuEntry entry;
        const CommandRegistry::Entry* found = registry_.find(command);
        entry.text = !text.empty() ? text : found != nullptr ? found->title : command;
        entry.command = command;
        entry.shortcut = shortcutFor(command);
        entry.checked = found != nullptr && found->checked && found->checked();
        entry.run = [this, command]() { run(command); };
        return entry;
    }

    void CommandsController::applyKeyMap(const KeyMap& keys) {
        keyMap_ = keys;
        for (Action& action : actions_) {
            if (action.commandId().has_value()) {
                keyMap_.applyTo(action, action.commandId()->toString());
            }
        }
    }

    void CommandsController::saveKeyMap() const {
        if (!settingsPath_.empty()) {
            keyMap_.save(keyMapPath());
        }
    }

    std::string CommandsController::keyMapPath() const {
        return userFilePath("keymap.json5");
    }

    std::string CommandsController::userFilePath(const std::string& name) const {
        if (settingsPath_.empty()) {
            return std::string();
        }
        return (std::filesystem::u8path(settingsPath_).parent_path() / std::filesystem::u8path(name)).u8string();
    }

    // The most specific contexts the key goes to. A text control with the focus gets its own undo (single-line panel fields commit to the document as
    // they change, but they are text controls too and keep their own undo); the canvas and graph only count while they have the focus.
    std::vector<ActionContext> CommandsController::activeContexts(const View* target) {
        const RootView* root = target == nullptr ? nullptr : dynamic_cast<const RootView*>(target);
        if (target != nullptr && root == nullptr) {
            root = target->rootView();
        }
        if (root != nullptr && root != &frame_.rootView()) {   // a window the main one owns: only its own focus counts
            if (dynamic_cast<const TextControl*>(root->focusedSubView()) != nullptr) {
                return {ActionContext("textInput")};
            }
            return {};
        }
        bool ring = false;
        ringOpen.syncCallFirst(*this, ring);
        if (ring) {
            return {ActionContext("ring")};
        }
        const View* focused = frame_.rootView().focusedSubView();
        if (dynamic_cast<const TextControl*>(focused) != nullptr) {
            return {ActionContext("textInput")};
        }
        if (focused == static_cast<const View*>(&canvas_)) {
            bool trace = false;
            traceActive.syncCallFirst(*this, trace);
            return {ActionContext(trace ? "trace" : "canvas")};
        }
        if (focused == static_cast<const View*>(&graph_)) {
            return {ActionContext("graph")};
        }
        return {};
    }

    void CommandsController::beforeDestruction() {
        for (Action& action : actions_) {
            UIInputManager::instance().unregisterAction(&action);
        }
    }

}
