#pragma once

#include "curvy/ui/widgets/numberscrubber.h"
#include "curvy/ui/tools/tool.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/segmentedcontrol.h>
#include <newui/subview.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace curvy {

    // The rows of a tool's options (docs/tools.md): a choice is a SegmentedControl under its label, a toggle a check box with its text, a number a
    // slider and a field, a text a field, an action a row of buttons. A row whose `enabled` says no is greyed. Built from Tool::options(); the form
    // draws nothing else, so the floating ToolOptionsCard and the ToolOptionsPanel show the same rows.
    // @reflect ignore=true
    class ToolOptionsForm {
    public:
        static constexpr float kPadding = 7.0f;
        static constexpr float kSpacing = 4.0f;

        struct Built {
            float width = 0.0f;         // the width the rows were made for (at least the one asked, wider when a choice needs it)
            float rowsHeight = 0.0f;    // the rows with their padding and spacing
        };

        ToolOptionsForm() = default;
        ToolOptionsForm(const ToolOptionsForm&) = delete;
        ToolOptionsForm& operator=(const ToolOptionsForm&) = delete;

        // Makes the rows into `host` (each one a holder at (kPadding, kPadding) of its own height, for the host's layout to stack or for the
        // caller to place) and reads their values. Rows made earlier are removed first.
        Built build(newui::SubView& host, std::vector<ToolOption> options, float minWidth);
        void clear();
        bool empty() const { return rows_.empty(); }
        std::size_t rowCount() const { return rows_.size(); }
        // The holder of a row (what the host stacks), for placing by hand.
        newui::SubView* holder(std::size_t row) const { return row < rows_.size() ? rows_[row].holder : nullptr; }
        float height(std::size_t row) const { return row < rows_.size() ? rows_[row].height : 0.0f; }

        // What row `row` holds now.
        double value(std::size_t row) const;
        // What a Text row's field shows now.
        std::string textOf(std::size_t row) const;
        // Reads every row's value from the tool again (a Text row being typed in keeps its text).
        void refresh();
        // Sets row `row` as the user would (a click on the segment, the check box, a typed number); the tool's setter runs.
        void apply(std::size_t row, double value);
        // Puts every value back to its option's `reset` (actions and typed values are left).
        void resetAll();
        // The control of a row, for automation and tests.
        newui::View* controlOf(std::size_t row) const;

        // A check box was toggled or a typed value committed with Enter: the host gives the canvas the key focus back.
        newui::Delegate<ToolOptionsForm> onToggled;

    private:
        struct Row {
            ToolOption option;
            newui::SubView* holder = nullptr;
            float height = 0.0f;
            newui::Label* label = nullptr;
            newui::SegmentedControl* segments = nullptr;
            newui::Toggle* toggle = nullptr;
            newui::Slider* slider = nullptr;
            newui::TextField* field = nullptr;
            std::vector<newui::Button*> buttons;        // an Action row
            NumberScrubber* scrubber = nullptr;   // a Text row whose option scrubs; owned by the label
        };

        void commitText(std::size_t row, bool refocus);

        newui::SubView* host_ = nullptr;
        std::vector<Row> rows_;
        bool updating_ = false;
        bool committing_ = false;
        // The rows' handlers. Last, so that they go first: the rows outlive a form that is not cleared (it goes with its card).
        newui::Connections connections_;
    };

}
