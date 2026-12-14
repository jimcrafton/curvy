#pragma once

#include "curvy/document/noderef.h"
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

    class SelectionModel;
    class SketchDocument;

    // A layer, group or shape the palette can find by its name (paletteItems).
    struct PaletteItem {
        NodeRef node;
        std::string name;
        std::string kind;    // "Layer", "Group" or "Shape"
        std::string where;   // the layers and groups around it, outermost first ("Sky > Clouds"); "" for a layer
    };

    // The document's layers, groups and shapes as the Outline panel lists them (outlineDocumentRows), top first, each with the names around it.
    std::vector<PaletteItem> paletteItems(SketchDocument& document, const SelectionModel& selection);

    // What the palette's user chose: a command, an item, or neither (closed with Esc, or the file could not be loaded).
    struct PaletteChoice {
        std::string command;
        NodeRef node;
    };

    // The command palette (Resources/commandPalette.newui, from docs/mockups/commandPalette.html): a search field over the list of every command with its
    // key, opened by Ctrl+Shift+P. Once something is typed, the `items` whose name holds it are listed after the commands. Choosing a row closes it and
    // hands back the command or the item; the caller runs or selects it, so the palette itself stays out of the way of whatever the command does (a
    // dialog, a tool change). `search` is already typed in the search field when it opens ("tools": the current tool button's "All tools...").
    PaletteChoice chooseFromPalette(newui::Frame& owner, const CommandRegistry& commands, const KeyMap& keys, const std::string& search = std::string(),
                                    const std::vector<PaletteItem>& items = {});

    // One open palette: the controls and the rows, in a class of its own so the tests can drive it without showing a window.
    // @reflect ignore=true
    // @ui role=session: holds the command palette's list and search field for one opening of its window, on the stack beside it
    class CommandPaletteSession {
    public:
        // `close` is called when a row was chosen. `items` (layers, groups and shapes; none when null) must outlive the session.
        CommandPaletteSession(newui::RootView& root, const CommandRegistry& commands, const KeyMap& keys, std::function<void()> close,
                              const std::vector<PaletteItem>* items = nullptr);

        void wire();
        void setSearch(const std::string& text);
        // The commands listed, then the items found (indices into `items`); items only once something is typed.
        const std::vector<std::string>& listed() const { return listed_; }
        const std::vector<std::size_t>& found() const { return found_; }
        // The command row that Enter would run ("" when the list is empty or the current row is an item).
        const std::string& current() const;
        // The item row that Enter would choose, or nullptr when the current row is a command.
        const PaletteItem* currentItem() const;
        void move(int delta);
        void setCurrent(const std::string& command);
        // Enter: chooses the current row and closes, unless it is a command that cannot run now (then the hint says so and the palette stays).
        bool accept();
        const std::string& chosen() const { return choice_.command; }
        const PaletteChoice& choice() const { return choice_; }

        // "Redo   Edit   Ctrl+Y", ending in "(unavailable)" for a command that cannot run now and "(not built yet)" for one that is only planned.
        std::string rowText(const std::string& command) const;
        // "Clouds   Group   Sky": the item's name, kind and where it is.
        static std::string itemText(const PaletteItem& item);

    private:
        void rebuild();
        void setHint(const std::string& text);
        std::size_t rowCount() const { return listed_.size() + found_.size(); }

        newui::RootView& root_;
        const CommandRegistry& commands_;
        const KeyMap& keys_;
        std::function<void()> close_;
        const std::vector<PaletteItem>* items_ = nullptr;
        newui::ListView* list_ = nullptr;
        newui::TextField* search_ = nullptr;
        std::vector<std::string> listed_;
        std::vector<std::size_t> found_;
        std::size_t index_ = 0;
        std::string searchText_;
        PaletteChoice choice_;
        bool updating_ = false;
    };

}
