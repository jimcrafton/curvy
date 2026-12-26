#pragma once

// Private to the export options dialog (exportoptionsdialog.cpp) and its tests: one run of the dialog, which builds a row per FormatOption
// and reads the chosen values back. It lives in a header so the tests can drive it without showing a window.

#include "curvy/base/utf8.h"
#include "curvy/io/fileformat.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/models.h>
#include <newui/rootview.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace curvy::exportoptionsdialog {

    using namespace newui;

    // @reflect ignore=true
    // @ui role=session: holds the export options dialog's controls for one run of the modal dialog, on the stack beside it
    class Session {
    public:
        static constexpr float kLabelWidth = 110.0f;
        static constexpr float kGap = 6.0f;
        static constexpr float kToggleSize = 18.0f;

        // `start` holds the values to show first; an option it has no value for shows its default.
        Session(RootView& root, std::vector<FormatOption> options, const FormatOptions& start)
            : root_(root), options_(std::move(options)), values_(start) {
            title_ = find<Label>("dialogTitle");
            target_ = find<Label>("target");
            area_ = find<SubView>("options");
            ok_ = find<Button>("ok");
            cancel_ = find<Button>("cancel");
        }

        // Hooks the buttons; `closeWith` ends the dialog. Export closes it only when every row reads.
        void wire(const std::function<void(DialogResult)>& closeWith) {
            if (ok_ != nullptr) {
                ok_->onClick += [this, closeWith](Control&) {
                    if (accept()) {
                        closeWith(DialogResult::Ok);
                    }
                    return SyncReturn::Handled;
                };
            }
            if (cancel_ != nullptr) {
                cancel_->onClick += [closeWith](Control&) {
                    closeWith(DialogResult::Cancel);
                    return SyncReturn::Handled;
                };
            }
        }

        // Replaces the mockup's sample rows with a row per option and shows `heading` ("SVG options") and `target` (the file's name).
        void start(const std::string& heading, const std::string& target) {
            targetText_ = target;
            if (title_ != nullptr) {
                title_->setText(heading);
            }
            if (target_ != nullptr) {
                target_->setText(target);
            }
            if (area_ == nullptr) {
                return;
            }
            area_->setLayout(nullptr);
            for (SubView* sample : std::vector<SubView*>(area_->childViews())) {
                sample->free();
            }
            const float width = (std::max)(area_->bounds().width(), 200.0f);
            const float height = controlRowHeight(area_->effectiveControlSize());
            float y = 0.0f;
            for (const FormatOption& option : options_) {
                Row row;
                row.holder = new SubView();
                row.holder->setBounds(Rect(0.0f, y, width, height));
                row.label = new Label();
                row.label->setText(option.label);
                row.label->setTextAlignment(TextAlignment::Left);
                const OptionValue value = valueOf(option);
                if (option.defaultValue.index() == 0) {
                    row.toggle = new Toggle();
                    row.toggle->setName("option_" + option.key);
                    row.toggle->setBounds(Rect(0.0f, (height - kToggleSize) * 0.5f, kToggleSize, kToggleSize));
                    row.toggle->setChecked(std::get<bool>(value));
                    row.label->setBounds(Rect(kToggleSize + kGap, 0.0f, width - kToggleSize - kGap, height));
                    row.holder->addChild(row.toggle);
                } else if (!option.choices.empty()) {
                    row.choices = new DropDownList();
                    row.choices->setName("option_" + option.key);
                    auto* items = new StringListModel();
                    for (const std::string& choice : option.choices) {
                        items->addItem(choiceLabel(option, choice));
                    }
                    row.choices->setModel(items);
                    const std::string* chosen = std::get_if<std::string>(&value);
                    const auto at = chosen != nullptr ? std::find(option.choices.begin(), option.choices.end(), *chosen) : option.choices.end();
                    row.choices->setSelectedIndex(at != option.choices.end() ? std::size_t(at - option.choices.begin()) : std::size_t(0));
                    row.choices->setBounds(Rect(kLabelWidth + kGap, 0.0f, width - kLabelWidth - kGap, height));
                    row.label->setBounds(Rect(0.0f, 0.0f, kLabelWidth, height));
                    row.holder->addChild(row.choices);
                } else {
                    row.field = new TextField();
                    row.field->setName("option_" + option.key);
                    row.field->setText(utf8ToUtf16(optionValueText(value)));
                    row.field->setBounds(Rect(kLabelWidth + kGap, 0.0f, width - kLabelWidth - kGap, height));
                    row.label->setBounds(Rect(0.0f, 0.0f, kLabelWidth, height));
                    row.holder->addChild(row.field);
                }
                row.holder->addChild(row.label);
                for (View* view : std::initializer_list<View*>{row.holder, row.label, row.toggle, row.choices, row.field}) {
                    if (view != nullptr) {
                        view->setVisible(true);   // a view made in code starts hidden
                    }
                }
                area_->addChild(row.holder);
                rows_.push_back(row);
                y += height + kGap;
            }
            rowsHeight_ = rows_.empty() ? 0.0f : y - kGap;
        }

        // Reads every row into values(). False, with what is wrong said under the title, when a field does not read as its option's kind.
        bool accept() {
            FormatOptions read;
            for (std::size_t i = 0; i < rows_.size() && i < options_.size(); ++i) {
                const FormatOption& option = options_[i];
                const Row& row = rows_[i];
                OptionValue value = option.defaultValue;
                if (row.toggle != nullptr) {
                    value = row.toggle->isChecked();
                } else if (row.choices != nullptr) {
                    const std::size_t index = row.choices->selectedIndex().value_or(0);
                    value = option.choices[(std::min)(index, option.choices.size() - 1)];
                } else if (row.field != nullptr && !parseOptionValue(option, utf16ToUtf8(row.field->text()), value)) {
                    problem_ = option.label + ": " + expected(option);
                    if (target_ != nullptr) {
                        target_->setText(targetText_ + " - " + problem_);
                    }
                    return false;
                }
                read.set(option.key, value);
            }
            values_ = read;
            problem_.clear();
            return true;
        }

        const FormatOptions& values() const { return values_; }
        const std::string& problem() const { return problem_; }
        std::size_t rowCount() const { return rows_.size(); }
        // How much taller than its place in the dialog the rows are (0 when they fit): what the dialog grows by. `chrome` is what the title
        // bar and borders will take from that place.
        float overflow(float chrome = 0.0f) const {
            return area_ != nullptr ? (std::max)(0.0f, rowsHeight_ + chrome - area_->bounds().height()) : 0.0f;
        }
        // The control of the option called `key`, for tests.
        Toggle* toggle(const std::string& key) const { return rowOf(key) != nullptr ? rowOf(key)->toggle : nullptr; }
        DropDownList* choices(const std::string& key) const { return rowOf(key) != nullptr ? rowOf(key)->choices : nullptr; }
        TextField* field(const std::string& key) const { return rowOf(key) != nullptr ? rowOf(key)->field : nullptr; }

    private:
        struct Row {
            SubView* holder = nullptr;
            Label* label = nullptr;
            Toggle* toggle = nullptr;
            DropDownList* choices = nullptr;
            TextField* field = nullptr;
        };

        template <typename T>
        T* find(const char* name) const {
            return dynamic_cast<T*>(root_.findView(name));
        }

        const Row* rowOf(const std::string& key) const {
            for (std::size_t i = 0; i < options_.size() && i < rows_.size(); ++i) {
                if (options_[i].key == key) {
                    return &rows_[i];
                }
            }
            return nullptr;
        }

        OptionValue valueOf(const FormatOption& option) const {
            const auto found = values_.values().find(option.key);
            if (found != values_.values().end() && found->second.index() == option.defaultValue.index()) {
                return found->second;
            }
            return option.defaultValue;
        }

        static std::string expected(const FormatOption& option) {
            switch (option.defaultValue.index()) {
                case 1:
                    return "needs a whole number";
                case 2:
                    return "needs a number";
                case 4:
                    return "needs page numbers, such as 1, 3, 4";
                default:
                    break;
            }
            return "cannot be read";
        }

        RootView& root_;
        std::vector<FormatOption> options_;
        FormatOptions values_;
        Label* title_ = nullptr;
        Label* target_ = nullptr;
        SubView* area_ = nullptr;
        Button* ok_ = nullptr;
        Button* cancel_ = nullptr;
        std::vector<Row> rows_;
        float rowsHeight_ = 0.0f;
        std::string targetText_;
        std::string problem_;
    };

}
