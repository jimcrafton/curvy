#pragma once

#include "curvy/services/commandregistry.h"
#include "curvy/services/keymap.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/frame.h>
#include <newui/rootview.h>

#include <functional>
#include <string>
#include <vector>

namespace curvy {

    // The command palette (Resources/commandPalette.newui, from docs/mockups/commandPalette.html): a search field over the list of every command with its
    // key, opened by Ctrl+Shift+P. Choosing a row closes it and hands back the command id; the caller runs it, so the palette itself stays out of the way of
    // whatever the command does (a dialog, a tool change). The id of the command the user chose, or "" when they closed it (Esc) or the file
    // cannot be loaded. `search` is already typed in the search field when it opens ("tools": the current tool button's "All tools...").
    std::string chooseCommand(newui::Frame& owner, const CommandRegistry& commands, const KeyMap& keys, const std::string& search = std::string());

    // One open palette: the controls and the rows, in a class of its own so the tests can drive it without showing a window.
    // @reflect ignore=true
    // @ui role=session: holds the command palette's list and search field for one opening of its window, on the stack beside it
    class CommandPaletteSession {
    public:
        // `close` is called when a command was chosen.
        CommandPaletteSession(newui::RootView& root, const CommandRegistry& commands, const KeyMap& keys, std::function<void()> close);

        void wire();
        void setSearch(const std::string& text);
        const std::vector<std::string>& listed() const { return listed_; }
        // The row that Enter would run ("" when the list is empty).
        const std::string& current() const;
        void move(int delta);
        void setCurrent(const std::string& command);
        // Enter: chooses the current command and closes, unless it cannot run now (then the hint says so and the palette stays).
        bool accept();
        const std::string& chosen() const { return chosen_; }

        // "Redo   Edit   Ctrl+Y", ending in "(unavailable)" for a command that cannot run now and "(not built yet)" for one that is only planned.
        std::string rowText(const std::string& command) const;

    private:
        void rebuild();
        void setHint(const std::string& text);

        newui::RootView& root_;
        const CommandRegistry& commands_;
        const KeyMap& keys_;
        std::function<void()> close_;
        newui::ListView* list_ = nullptr;
        newui::TextField* search_ = nullptr;
        std::vector<std::string> listed_;
        std::size_t index_ = 0;
        std::string searchText_;
        std::string chosen_;
        bool updating_ = false;
    };

}
