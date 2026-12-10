#include "curvy/ui/tools/tooloptionspanel.h"

#include "curvy/ui/workspace/uifont.h"

#include <newui/fontmanager.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kMinWidth = 236.0f;   // the floating card's width
        constexpr float kLineHeight = 17.0f;
        constexpr float kResetWidth = 60.0f;

        float controlHeight(const View& view) {
            return controlRowHeight(view.effectiveControlSize());
        }
    }

    ToolOptionsPanel::ToolOptionsPanel() : Panel("toolOptions", "Tool Options") {
        root_ = new SubView();
        root_->setVisible(true);
        body().addChild(root_);
        root_->setLayout(nullptr);
        form_ = new ToolOptionsForm();
        form_->setBounds(Rect(ToolOptionsForm::kPadding, ToolOptionsForm::kPadding, 0.0f, 0.0f));
        root_->addChild(form_);
        note_ = new Label();
        note_->setTextAlignment(TextAlignment::Left);
        note_->setVisible(false);
        root_->addChild(note_);
        reset_ = new Button();
        reset_->setText("Reset");
        reset_->setName("toolOptionsReset");
        reset_->setVisible(false);
        root_->addChild(reset_);
        connect(reset_->onClick, [this](Control&) {
            form_->resetAll();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(form_->onToggled, [this](ToolOptionsForm&) {
            onToggled(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        setPreferredBodyHeight(kMinBodyHeight);
    }

    void ToolOptionsPanel::showTool(Tool* tool) {
        tool_ = tool;
        rebuild();
    }

    void ToolOptionsPanel::rebuild() {
        form_->clear();
        std::vector<ToolOption> options;
        if (tool_ != nullptr) {
            options = tool_->options();
        }
        if (options.empty()) {
            tool_ = nullptr;
            toolId_.clear();
            noteText_.clear();
            note_->setVisible(false);
            reset_->setVisible(false);
            root_->setBounds(Rect(0.0f, 0.0f, 0.0f, 0.0f));
            body().setContentSize(Size(0.0f, 0.0f));
            setPreferredBodyHeight(kMinBodyHeight);
            return;
        }
        toolId_ = tool_->id();
        noteText_ = tool_->optionsNote();
        // A fixed width, like the card's: rebuilding the rows when the panel's width changes deleted the control under a press (the first click
        // on a row was lost), and a wider choice scrolls sideways instead.
        const ToolOptionsForm::Built built = form_->build(std::move(options), kMinWidth);
        const float width = built.width;
        const float inside = width - 2.0f * ToolOptionsForm::kPadding;
        form_->setBounds(Rect(ToolOptionsForm::kPadding, ToolOptionsForm::kPadding, inside, built.rowsHeight));
        float y = ToolOptionsForm::kPadding + built.rowsHeight + ToolOptionsForm::kSpacing;
        const std::size_t noteLines = noteText_.empty() ? 0 : std::max<std::size_t>(1, std::size_t(std::ceil(double(noteText_.size()) * 6.4 / double(inside))));
        const float noteHeight = float(noteLines) * kLineHeight;
        note_->setText(noteText_);
        note_->setBounds(Rect(ToolOptionsForm::kPadding, y, inside, noteHeight));
        note_->setVisible(!noteText_.empty());
        y += noteHeight + (noteLines > 0 ? 4.0f : 0.0f);
        reset_->setBounds(Rect(ToolOptionsForm::kPadding, y, kResetWidth, controlHeight(*root_)));
        reset_->setVisible(true);
        const float height = y + controlHeight(*root_) + ToolOptionsForm::kPadding;
        root_->setBounds(Rect(0.0f, 0.0f, width, height));
        body().setContentSize(Size(width, height));
        setPreferredBodyHeight(std::max(kMinBodyHeight, height));
        form_->refresh();
        style().markDirty();
    }

}
