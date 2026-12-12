#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <string>
#include <vector>

namespace curvy {

    // The icon of a tool command ("tool.select": "icons/tool-select.svg"), "" for a tool without one (the trace tools).
    std::string toolIcon(const std::string& command);

    // The toolbox in the left dock (docs/shell-plan.md S4, docs/mockups/toolDock.html): one button per tool command, in two columns. A view: it
    // loads toolDock.newui as its own child and belongs to the view it is added to (the left dock's body). It runs nothing itself: a click
    // fires onChosen with the button's command.
    // @reflect ignore=true
    class Toolbox : public newui::SubView {
    public:
        Toolbox();

        // The commands of the buttons, column by column ("tool.select", ...).
        std::vector<std::string> commands() const;
        // The button of a command, null when the toolbox has none for it.
        newui::ToolbarButton* button(const std::string& command) const;
        // A tool that is not built is dimmed and takes no click; the pointer over it still fires onHover.
        void setBuilt(const std::string& command, bool built);
        // Marks the button of this command as the current tool, and no other; a command without a button marks none.
        void setCurrent(const std::string& command);
        const std::string& current() const { return current_; }
        // The width the buttons need: the dock is made exactly this wide. 0 when toolDock.newui did not load.
        float preferredWidth() const;
        // Whether toolDock.newui loaded (without it the toolbox is empty).
        bool loaded() const { return content_ != nullptr; }

        // A button was clicked: its command.
        newui::Delegate<Toolbox, const std::string&> onChosen;
        // The pointer came onto a button (its command) or left it ("").
        newui::Delegate<Toolbox, const std::string&> onHover;

    private:
        struct Slot {
            std::string command;
            newui::ToolbarButton* button = nullptr;
        };

        newui::SubView* content_ = nullptr;
        std::vector<Slot> slots_;
        std::string current_;
    };

}
