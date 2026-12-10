#include "curvy/ui/tools/tooloptionscard.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/fontmanager.h>

#include <algorithm>
#include <cmath>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kMinWidth = 236.0f;
        constexpr float kLineHeight = 17.0f;

        // The head, the foot, a control and a toggle row are each one control height of the UI font.
        float controlHeight(const View& view) {
            return controlRowHeight(view.effectiveControlSize());
        }

        template <typename T>
        T* find(View& root, const char* name) {
            return dynamic_cast<T*>(root.findView(name));
        }
    }

    ToolOptionsCard::ToolOptionsCard() {
        setName("toolOptionsCard");
        setVisible(false);   // shown by show()
        form_ = new ToolOptionsForm();
        connect(form_->onToggled, [this](ToolOptionsForm&) {
            onToggled.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        View* loaded = Bundle::instance().loadView("toolOptionsCard");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            addChild(form_);
            return;
        }
        content_->setName("toolOptionsCardContent");   // the card itself is toolOptionsCard, which automation finds by name
        content_->setVisible(true);
        addChild(content_);
        inner_ = find<SubView>(*content_, "optionsCard");
        body_ = find<SubView>(*content_, "optionsBody");
        foot_ = find<SubView>(*content_, "optionsFoot");
        title_ = find<Label>(*content_, "optionsTitle");
        note_ = find<Label>(*content_, "optionsNote");
        reset_ = find<Button>(*content_, "optionsReset");
        close_ = find<ToolbarButton>(*content_, "optionsClose");
        if (View* info = content_->findView("optionsInfo")) {
            info->setVisible(false);
        }
        if (body_ != nullptr) {
            for (const char* name : {"optionRow1", "optionRow2"}) {   // the mockup's slider rows: the rows are made from the tool's options
                if (auto* row = dynamic_cast<SubView*>(body_->findView(name))) {
                    row->free();
                }
            }
        }
        if (body_ != nullptr && foot_ != nullptr) {
            body_->removeChild(foot_);   // the rows stand above the foot
            body_->addChild(form_);
            body_->addChild(foot_);
        } else {
            addChild(form_);
        }
        if (close_ != nullptr) {
            close_->setIcon("icons/close.svg");
            close_->setIconSize(14.0f);
            connect(close_->onClick, [this](Control&) {
                close();
                onDismissed.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (reset_ != nullptr) {
            connect(reset_->onClick, [this](Control&) {
                form_->resetAll();
                return SyncReturn(SyncReturn::Handled);
            });
        }
        content_->themeChanged();
    }

    bool ToolOptionsCard::show(Tool& tool, const Point& at) {
        close();
        std::vector<ToolOption> options = tool.options();
        auto* host = dynamic_cast<SubView*>(parent());
        if (host == nullptr || content_ == nullptr || body_ == nullptr || foot_ == nullptr || options.empty()) {
            return false;
        }
        toolId_ = tool.id();
        if (title_ != nullptr) {
            title_->setText(tool.title());
        }
        if (note_ != nullptr) {
            note_->setText(tool.optionsNote());
        }

        const ToolOptionsForm::Built built = form_->build(std::move(options), kMinWidth);
        const float width = built.width;
        const float rowsHeight = built.rowsHeight + ToolOptionsForm::kSpacing;   // the body's spacing between the form and the foot
        const float inside = width - 2.0f * ToolOptionsForm::kPadding;
        // A long note wraps beside the Reset button, so the foot grows by a line for each extra line instead of clipping it.
        const float noteWidth = std::max(40.0f, inside - 60.0f - 20.0f);
        const std::size_t noteLines = std::max<std::size_t>(1, std::size_t(std::ceil(double(tool.optionsNote().size()) * 6.4 / double(noteWidth))));
        const float footHeight = std::max(controlHeight(*body_), float(noteLines) * kLineHeight + 6.0f);
        foot_->setDesiredSize(Size(inside, footHeight));

        open_ = true;
        content_->themeChanged();   // the rows are new: they take the theme's colours
        form_->refresh();

        const float bodyHeight = 2.0f * ToolOptionsForm::kPadding + rowsHeight + footHeight;
        const float height = controlHeight(*body_) + bodyHeight;
        const Rect client = host->getClientBounds();
        // Beside the anchor, never over it: to its right and a little above, or to its left when there is no room on the right; then pulled
        // back inside the parent (a tall card near the bottom slides up).
        constexpr float gap = 14.0f;
        float x = at.x + gap;
        if (x + width > client.width()) {
            x = at.x - gap - width;
        }
        x = std::clamp(x, 0.0f, std::max(0.0f, client.width() - width));
        const float y = std::clamp(at.y - 18.0f, 0.0f, std::max(0.0f, client.height() - height));
        setBounds(Rect(x, y, width, height));
        content_->setBounds(Rect(0.0f, 0.0f, width, height));
        if (inner_ != nullptr) {
            inner_->setBounds(Rect(0.0f, 0.0f, width, height));
            // The head and body are placed by hand: the frame's vertical layout keeps the body at the mockup's height, which clips the rows.
            inner_->setLayout(nullptr);
        }
        if (View* head = content_->findView("optionsHead")) {
            head->setBounds(Rect(0.0f, 0.0f, width, controlHeight(*body_)));
            head->setDesiredSize(Size(width, controlHeight(*body_)));
        }
        body_->setBounds(Rect(0.0f, controlHeight(*body_), width, bodyHeight));
        body_->setDesiredSize(Size(width, bodyHeight));
        setVisible(true);
        content_->updateLayout();
        body_->updateLayout();
        host->style().markDirty();
        return true;
    }

    void ToolOptionsCard::close() {
        if (!open_) {
            return;
        }
        open_ = false;
        toolId_.clear();
        form_->clear();
        setVisible(false);
        if (auto* host = dynamic_cast<SubView*>(parent())) {
            host->style().markDirty();
        }
    }

    bool ToolOptionsCard::contains(const Point& pt) const {
        return open_ && bounds().contains(pt);
    }

}
