#pragma once

#include <newui/component.h>
#include <newui/delegate.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace curvy {

    // The one list of what the editor can do. A command is a stable id ("tool.traceArc"), a title and category for menus, the palette and the
    // Keyboard settings page, and a handler. A command that is not registered does not exist: rings dim its slot and runCommand ignores it.
    // Plain values only (strings, std::function), so the Python module can list and run entries the same way (docs/actions-plan.md).
    // Every entry has an owner, the component whose handler it is: when the owner is freed, its entries go.
    // @reflect ignore=true
    class CommandRegistry {
    public:
        // A default key: the context name ("global", "canvas", "graph", "trace", "textInput", "ring"), a virtual-key code and a newui key mask.
        // secondKey / secondMask are the second key of a key sequence (secondKey 0 = a key combination).
        struct Binding {
            std::string context;
            std::uint32_t key = 0;
            std::uint32_t mask = 0;
            std::uint32_t secondKey = 0;
            std::uint32_t secondMask = 0;
        };

        struct Entry {
            std::string id;
            std::string title;
            std::string category;
            std::function<void()> handler;
            std::function<bool()> enabled;   // empty = always enabled
            std::function<std::string()> refusal;   // why it cannot run now, "" when it can: a command with one is disabled while it says why
            std::function<std::string()> label;   // the command's short name as it is now ("Keys" / "Curves"); empty = each place's own
            std::function<bool()> checked;        // a switch: whether it is on now (a ring draws it green with a tick); empty = not a switch
            bool allowedWhileBusy = false;   // runs while a background task is running (the rest are refused)
            std::vector<Binding> bindings;   // default keys
            bool planned = false;            // listed ahead of its implementation: always disabled, and the palette says it is not built yet
            const newui::Component* owner = nullptr;
        };

        CommandRegistry() = default;
        CommandRegistry(const CommandRegistry&) = delete;
        CommandRegistry& operator=(const CommandRegistry&) = delete;

        // Throws std::invalid_argument for an empty or repeated id, or an empty handler. The reference stays valid until an entry is removed
        // (remove(), or an owner freed).
        Entry& add(newui::Component& owner, std::string id, std::string title, std::string category, std::function<void()> handler);

        // Starts a registered entry over with a new owner, title, category and handler (no keys, always enabled): a script that registers its
        // command again, or one built where a planned one stood (it is no longer planned). Throws std::invalid_argument when the id is not
        // registered. The Entry reference and its position stay.
        Entry& replace(newui::Component& owner, const std::string& id, std::string title, std::string category, std::function<void()> handler);

        // Removes an entry (a script's command); false when there is none. Invalidates every Entry reference and pointer.
        bool remove(const std::string& id);

        bool has(const std::string& id) const;
        const Entry* find(const std::string& id) const;
        // True when the command exists, its enabled predicate (if any) says yes and it has no refusal.
        bool enabled(const std::string& id) const;
        // Why the command cannot run now, for the hint bar; "" for one that can, or that does not say.
        std::string refusal(const std::string& id) const;
        // Runs the handler; false when the command is unknown or disabled. Busy gating is the caller's (it needs the task label to say).
        bool run(const std::string& id) const;

        const std::deque<Entry>& all() const { return entries_; }

        // After an entry was added, replaced or removed (also when its owner went). For add() and replace() it fires before they return, so
        // fields the caller sets on the returned Entry (planned, enabled, keys) are not there yet.
        newui::Delegate<CommandRegistry> onChanged;
        // Entries whose id, title or category contains every word of `text` (case-insensitive), in registration order; all of them for empty text.
        std::vector<const Entry*> search(const std::string& text) const;

    private:
        void watch(newui::Component& owner);
        void removeOwnedBy(const newui::Component* owner);
        void reindex();

        std::deque<Entry> entries_;
        std::unordered_map<std::string, std::size_t> index_;
        std::unordered_map<const newui::Component*, newui::ScopedConnection> owners_;   // each owner's onFreeing, until it goes or this does
    };

}
