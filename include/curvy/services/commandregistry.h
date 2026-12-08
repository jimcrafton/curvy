#pragma once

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
    // @reflect ignore=true
    class CommandRegistry {
    public:
        // A default key: the context name ("global", "canvas", "graph", "trace", "textInput", "ring"), a virtual-key code and a newui key mask.
        // key2 / mask2 are the second stroke of a chord (key2 0 = an ordinary one-stroke key).
        struct Binding {
            std::string context;
            std::uint32_t key = 0;
            std::uint32_t mask = 0;
            std::uint32_t key2 = 0;
            std::uint32_t mask2 = 0;
        };

        struct Entry {
            std::string id;
            std::string title;
            std::string category;
            std::function<void()> handler;
            std::function<bool()> enabled;   // empty = always enabled
            bool allowedWhileBusy = false;   // runs while a background task is running (the rest are refused)
            std::vector<Binding> bindings;   // default keys
            bool planned = false;            // listed ahead of its implementation: always disabled, and the palette says it is not built yet
        };

        // Throws std::invalid_argument for an empty or repeated id, or an empty handler. The reference stays valid while the registry lives.
        Entry& add(std::string id, std::string title, std::string category, std::function<void()> handler);

        // Starts a registered entry over with a new title, category and handler (no keys, always enabled): a script that registers its command again.
        // Throws std::invalid_argument when the id is not registered. The Entry reference and its position stay.
        Entry& replace(const std::string& id, std::string title, std::string category, std::function<void()> handler);

        // Removes an entry (a script's command); false when there is none. Invalidates every Entry reference and pointer.
        bool remove(const std::string& id);

        bool has(const std::string& id) const;
        const Entry* find(const std::string& id) const;
        // True when the command exists and its enabled predicate (if any) says yes.
        bool enabled(const std::string& id) const;
        // Runs the handler; false when the command is unknown or disabled. Busy gating is the caller's (it needs the task label to say).
        bool run(const std::string& id) const;

        const std::deque<Entry>& all() const { return entries_; }
        // Entries whose id, title or category contains every word of `text` (case-insensitive), in registration order; all of them for empty text.
        std::vector<const Entry*> search(const std::string& text) const;

    private:
        std::deque<Entry> entries_;
        std::unordered_map<std::string, std::size_t> index_;
    };

}
