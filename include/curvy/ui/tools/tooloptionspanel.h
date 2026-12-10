#pragma once

#include "curvy/ui/workspace/panel.h"
#include "curvy/ui/tools/tool.h"
#include "curvy/ui/tools/tooloptionsform.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <string>

namespace curvy {

    // The Tool Options panel of the right dock: the rows of the current tool's options (ToolOptionsForm, the same rows the floating
    // ToolOptionsCard shows) with the tool's note and a Reset button under them. While the panel is on show the controller sends the tool's options
    // here instead of opening the card, and follows the tool: a tool without options leaves the panel empty. Like the card, the panel only sets what
    // the tool will do next.
    // @reflect ignore=true
    class ToolOptionsPanel : public Panel {
    public:
        ToolOptionsPanel();

        // Shows `tool`'s options (the tool must outlive the panel's use of it); null, or a tool without options, empties the panel.
        void showTool(Tool* tool);
        const std::string& toolId() const { return toolId_; }

        // Reads every row's value from the tool again (a Text row being typed in keeps its text).
        void refresh() { form_->refresh(); }
        std::size_t rowCount() const { return form_->rowCount(); }
        double value(std::size_t row) const { return form_->value(row); }
        std::string textOf(std::size_t row) const { return form_->textOf(row); }
        void apply(std::size_t row, double value) { form_->apply(row, value); }
        newui::View* controlOf(std::size_t row) const { return form_->controlOf(row); }
        const std::string& note() const { return noteText_; }

        // A check box was toggled or a typed value committed with Enter: the host puts the key focus back on the canvas.
        newui::Delegate<ToolOptionsPanel> onToggled;

    private:
        void rebuild();

        newui::SubView* root_ = nullptr;
        newui::Label* note_ = nullptr;
        newui::Button* reset_ = nullptr;
        ToolOptionsForm* form_ = nullptr;   // a child of root_, made in the constructor
        Tool* tool_ = nullptr;
        std::string toolId_;
        std::string noteText_;
    };

}
