#include "curvy/ui/panels/fontstab.h"

#include "curvy/document/textlayout.h"

#include <algorithm>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPad = 10.0f;
        constexpr float kTitleHeight = 24.0f;
        constexpr float kNameHeight = 22.0f;
        constexpr float kNoteHeight = 16.0f;
        constexpr float kButtonWidth = 84.0f;

        std::string counted(std::size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

    }

    FontsTab::FontsTab(SketchDocument& document) : document_(document) {
        setName("fontsTab");
        setVisible(true);
        title_ = new Label();
        title_->setName("fontsTabTitle");
        title_->setTextAlignment(TextAlignment::Left);
        title_->setTextRole("MutedText");
        addChild(title_);
        rowsBox_ = new ScrollView();
        rowsBox_->setName("fontsTabRows");
        addChild(rowsBox_);
        connect(document_.afterEdit, [this](GraphDocument&, const std::string&) {
            if (parent() != nullptr && parent()->isVisible()) {   // the page of the tab control
                refresh();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    void FontsTab::addRow() {
        const std::size_t index = rows_.size();
        const std::string number = std::to_string(index);
        Row row;
        row.holder = new SubView();
        row.holder->setName("fontsTabRow" + number);
        rowsBox_->addChild(row.holder);
        row.name = new Label();
        row.name->setName("fontsTabName" + number);
        row.name->setTextAlignment(TextAlignment::Left);
        row.name->setTextRole("ControlText");
        row.holder->addChild(row.name);
        row.note = new Label();
        row.note->setName("fontsTabNote" + number);
        row.note->setTextAlignment(TextAlignment::Left);
        row.note->setTextRole("MutedText");
        row.holder->addChild(row.note);
        row.replace = new Button();
        row.replace->setName("fontsTabReplace" + number);
        row.replace->setText("Replace...");
        row.holder->addChild(row.replace);
        connect(row.replace->onClick, [this, index](Control&) {
            const std::string font = fontOf(index);
            onReplace(*this, font);
            return SyncReturn(SyncReturn::Handled);
        });
        rows_.push_back(row);
    }

    void FontsTab::refresh() {
        const float height = contentHeight();
        const std::vector<SketchDocument::UsedFont> fonts = document_.usedFonts();
        while (rows_.size() < fonts.size()) {
            addRow();
        }
        shown_ = fonts.size();
        title_->setText(fonts.empty() ? "No text in this document" : counted(fonts.size(), "font", "fonts") + " used");
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            Row& row = rows_[i];
            row.holder->setVisible(i < shown_);
            if (i >= shown_) {
                continue;
            }
            const SketchDocument::UsedFont& font = fonts[i];
            row.name->setText(font.name);
            std::string note = font.installed ? std::string() : "not installed, ";
            if (font.texts > 0 || font.inAssets == 0) {
                note += counted(font.texts, "text", "texts");
            }
            if (font.inAssets > 0) {
                note += (font.texts > 0 ? ", " : "") + std::to_string(font.inAssets) + " in assets";
            }
            row.note->setText(note);
            row.note->setTextRole(font.installed ? "MutedText" : "HighlightBackground");
            row.replace->setVisible(!font.installed && font.texts > 0);
        }
        layoutRows();
        if (contentHeight() != height) {
            onContentHeightChanged(*this);
        }
    }

    Button* FontsTab::replaceButton(std::size_t row) const {
        return row < shown_ && rows_[row].replace->isVisible() ? rows_[row].replace : nullptr;
    }

    float FontsTab::contentHeight() const { return kTitleHeight + kRowHeight * float(shown_) + kPad; }

    void FontsTab::layoutFor(float width, float height) {
        setBounds(Rect(0.0f, 0.0f, width, height));
        layoutRows();
    }

    void FontsTab::layoutRows() {
        const Rect own = bounds();
        title_->setBounds(Rect(kPad, 0.0f, (std::max)(0.0f, own.width() - 2.0f * kPad), kTitleHeight));
        const float room = (std::max)(0.0f, own.height() - kTitleHeight);
        const float content = kRowHeight * float(shown_);
        rowsBox_->setBounds(Rect(0.0f, kTitleHeight, own.width(), room));
        rowsBox_->setContentSize(Size(own.width(), content));
        const float width = own.width() - (content > room && rowsBox_->vBar() != nullptr ? rowsBox_->vBar()->bounds().width() : 0.0f);
        for (std::size_t i = 0; i < shown_; ++i) {
            const Row& row = rows_[i];
            row.holder->setBounds(Rect(0.0f, kRowHeight * float(i), width, kRowHeight));
            const float right = width - kPad - (row.replace->isVisible() ? kButtonWidth + 6.0f : 0.0f);
            row.name->setBounds(Rect(kPad, 0.0f, (std::max)(0.0f, right - kPad), kNameHeight));
            row.note->setBounds(Rect(kPad, kNameHeight, (std::max)(0.0f, right - kPad), kNoteHeight));
            const float high = row.replace->desiredSize().height;
            row.replace->setBounds(Rect(width - kPad - kButtonWidth, (kRowHeight - high) * 0.5f, kButtonWidth, high));
        }
        style().markDirty();
    }

}
