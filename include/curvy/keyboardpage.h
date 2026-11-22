#pragma once

#include "curvy/commandregistry.h"
#include "curvy/keymap.h"

#include <newui/actioncontext.h>
#include <newui/controls.h>
#include <newui/rootview.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Keyboard page of the Settings dialog (docs/mockups/settingsKeyboard.html, pageKeyboard in Resources/settings.newui): the command list with each
    // command's keys, and the editor for the selected command. It edits the KeyMap it is given (the dialog's working copy) and calls `changed` after
    // every edit so the app can re-bind its Actions live, like the rest of the dialog.
    // @reflect ignore=true
    class KeyboardPage {
    public:
        KeyboardPage(newui::RootView& root, const CommandRegistry& commands, KeyMap& keys, const newui::ActionContextTree& tree, std::function<void()> changed);

        // Finds the page's controls and hooks their events; a dialog without the page is left alone.
        void wire();
        // Rebuilds the list (search text and context filter applied) and the editor from the key map.
        void refresh();

        const std::vector<std::string>& listedCommands() const { return listed_; }
        const std::string& selected() const { return selected_; }
        void select(const std::string& command);
        // The context the editor works in ("global", "canvas", ...).
        void setContext(const std::string& context);
        const std::string& context() const { return context_; }
        // "" = all contexts, else only commands with a key in that context.
        void setFilterContext(const std::string& context);
        void setSearch(const std::string& text);

        // The key the user pressed in the capture field. False for a key that cannot be assigned (the note says why); modifiers alone are ignored.
        bool capture(std::uint32_t key, std::uint32_t mask);
        // The captured key, or none.
        const std::optional<KeyMap::Key>& pending() const { return pending_; }
        // Makes the next captured key the second stroke of a chord that starts with the captured key. False when no one-stroke key is captured.
        bool startChord();
        bool waitingForSecondKey() const { return chordNext_; }
        // Adds the captured key to the selected command in the editor's context.
        bool addPending();
        // Removes every key of the selected command in the editor's context.
        bool unbind();
        void resetCommand();
        void resetAll();

        // One list row: "Redo   [Ctrl+Y, Ctrl+Shift+Z]". Keys outside the global context carry the context name.
        std::string rowText(const std::string& command) const;
        // The line under the capture field: empty, or who already uses the pending key where it would clash.
        std::string conflictText() const;

        static const std::vector<std::string>& contexts();
        static std::string contextTitle(const std::string& context);

    private:
        void rebuildList();
        void refreshDetail();
        void edited();

        newui::RootView& root_;
        const CommandRegistry& commands_;
        KeyMap& keys_;
        const newui::ActionContextTree& tree_;
        std::function<void()> changed_;

        newui::ListView* list_ = nullptr;
        newui::TextField* search_ = nullptr;
        newui::TextField* capture_ = nullptr;
        newui::DropDownList* filter_ = nullptr;
        newui::DropDownList* contextBox_ = nullptr;

        std::vector<std::string> listed_;
        std::string selected_;
        std::string context_ = "global";
        std::string filterContext_;
        std::string searchText_;
        std::optional<KeyMap::Key> pending_;
        bool chordNext_ = false;
        std::string note_;
        bool updating_ = false;
    };

}
