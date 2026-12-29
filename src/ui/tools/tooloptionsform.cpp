#include "curvy/ui/tools/tooloptionsform.h"

#include "curvy/base/utf8.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/fontmanager.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kLineHeight = 17.0f;
        constexpr float kToggleSize = 18.0f;     // the check box size the Settings and palette dialogs use

        // A control row and a toggle row are each one control height at the host's control size (Small in the dock panel).
        float controlHeight(const View& host) {
            return controlRowHeight(host.effectiveControlSize());
        }

        Label* makeLabel(const std::string& text) {
            auto* label = new Label();
            label->setText(text);
            label->setTextAlignment(TextAlignment::Left);
            return label;
        }
    }

    ToolOptionsForm::ToolOptionsForm() {
        setName("toolOptionsForm");
        setLayout(nullptr);
        setVisible(true);
    }

    void ToolOptionsForm::clear() {
        updating_ = true;   // a field losing the focus as it goes must not commit
        for (Row& row : rows_) {
            if (row.holder != nullptr) {
                row.holder->free();
            }
        }
        rows_.clear();
        setDesiredSize(Size(0.0f, 0.0f));
        updating_ = false;
    }

    ToolOptionsForm::Built ToolOptionsForm::build(std::vector<ToolOption> options, float minWidth) {
        clear();
        Built built;
        built.width = minWidth;
        for (ToolOption& option : options) {
            Row row;
            row.option = std::move(option);
            rows_.push_back(std::move(row));
        }
        for (Row& row : rows_) {
            if (row.option.kind == ToolOption::Kind::Choice) {
                row.segments = new SegmentedControl();
                row.segments->setSegments(row.option.choices);
                built.width = std::max(built.width, row.segments->naturalSize().width + 2.0f * kPadding);
            }
        }
        const float inside = built.width - 2.0f * kPadding;
        for (std::size_t index = 0; index < rows_.size(); ++index) {
            Row& row = rows_[index];
            auto* holder = new SubView();
            float height = controlHeight(*this);
            row.label = makeLabel(row.option.label);
            switch (row.option.kind) {
                case ToolOption::Kind::Choice: {
                    height = kLineHeight + 3.0f + controlHeight(*this);
                    row.label->setBounds(Rect(0.0f, 0.0f, inside, kLineHeight));
                    const Size natural = row.segments->naturalSize();
                    row.segments->setBounds(Rect(0.0f, kLineHeight + 3.0f, natural.width, controlHeight(*this)));
                    holder->addChild(row.label);
                    holder->addChild(row.segments);
                    connect(row.segments->onSelectionChanged, [this, index](SegmentedControl& changed) {
                        if (!updating_) {
                            apply(index, double(changed.selectedIndex()));
                        }
                        return SyncReturn::Handled;
                    });
                    break;
                }
                case ToolOption::Kind::Toggle: {
                    height = controlHeight(*this);
                    row.toggle = new Toggle();
                    row.toggle->setBounds(Rect(0.0f, (controlHeight(*this) - kToggleSize) * 0.5f, kToggleSize, kToggleSize));
                    row.label->setBounds(Rect(kToggleSize + 6.0f, 0.0f, inside - kToggleSize - 6.0f, controlHeight(*this)));
                    holder->addChild(row.toggle);
                    holder->addChild(row.label);
                    connect(row.toggle->onCheckedChanged, [this, index](Toggle& changed) {
                        if (!updating_) {
                            apply(index, changed.isChecked() ? 1.0 : 0.0);
                            onToggled(*this);
                        }
                        return SyncReturn::Handled;
                    });
                    break;
                }
                case ToolOption::Kind::Action: {
                    height = kLineHeight + 3.0f + controlHeight(*this);
                    row.label->setBounds(Rect(0.0f, 0.0f, inside, kLineHeight));
                    holder->addChild(row.label);
                    const std::size_t count = std::max<std::size_t>(1, row.option.choices.size());
                    const float gap = 6.0f;
                    const float each = (inside - gap * float(count - 1)) / float(count);
                    for (std::size_t i = 0; i < row.option.choices.size(); ++i) {
                        auto* button = new Button();
                        button->setText(row.option.choices[i]);
                        button->setName("option_" + row.option.id + "_" + std::to_string(i));
                        button->setBounds(Rect(float(i) * (each + gap), kLineHeight + 3.0f, each, controlHeight(*this)));
                        button->setVisible(true);
                        connect(button->onClick, [this, index, i](Control&) {
                            const ToolOption& option = rows_[index].option;
                            if (option.set) {
                                option.set(double(i));
                            }
                            return SyncReturn::Handled;
                        });
                        holder->addChild(button);
                        row.buttons.push_back(button);
                    }
                    break;
                }
                case ToolOption::Kind::Text: {
                    row.label->setBounds(Rect(0.0f, 3.0f, 90.0f, kLineHeight));
                    row.field = new TextField();
                    row.field->setBounds(Rect(96.0f, 2.0f, inside - 96.0f, 20.0f));
                    holder->addChild(row.label);
                    holder->addChild(row.field);
                    connect(row.field->onReturnPressed, [this, index](TextField&) {
                        commitText(index, true);
                        return SyncReturn::Handled;
                    });
                    connect(row.field->onLostFocus, [this, index](View&) {
                        commitText(index, false);
                        return SyncReturn::Handled;
                    });
                    if (row.option.scrubUnit > 0.0 && row.option.scrubBegin && row.option.scrubChange) {
                        row.scrubber = NumberScrubber::attach(*row.label, row.option.scrubUnit, -1e9, 1e9);
                        connect(row.scrubber->onBegin, [this, index](NumberScrubber&, double& value) {
                            const ToolOption& option = rows_[index].option;
                            if ((option.enabled && !option.enabled()) || !option.scrubBegin(value)) {
                                return SyncReturn(SyncReturn::Ignored);
                            }
                            return SyncReturn(SyncReturn::Handled);
                        });
                        connect(row.scrubber->onChange, [this, index](NumberScrubber&, double value) {
                            rows_[index].option.scrubChange(value);
                            refresh();
                            return SyncReturn::Handled;
                        });
                        connect(row.scrubber->onEnd, [this, index](NumberScrubber&, bool changed) {
                            if (rows_[index].option.scrubEnd) {
                                rows_[index].option.scrubEnd(changed);
                            }
                            refresh();
                            return SyncReturn::Handled;
                        });
                    }
                    break;
                }
                case ToolOption::Kind::Number: {
                    row.label->setBounds(Rect(0.0f, 3.0f, 90.0f, kLineHeight));
                    row.slider = new Slider();
                    row.slider->setRange(float(row.option.min), float(row.option.max));
                    row.slider->setBounds(Rect(96.0f, 0.0f, std::max(40.0f, inside - 96.0f - 50.0f), controlHeight(*this)));
                    row.field = new TextField();
                    row.field->setBounds(Rect(inside - 44.0f, 2.0f, 44.0f, 20.0f));
                    holder->addChild(row.label);
                    holder->addChild(row.slider);
                    holder->addChild(row.field);
                    connect(row.slider->onValueChanged, [this, index](Slider& changed) {
                        if (!updating_) {
                            apply(index, double(changed.value()));
                        }
                        return SyncReturn::Handled;
                    });
                    connect(row.field->onReturnPressed, [this, index](TextField& field) {
                        char* end = nullptr;
                        const std::string text = utf16ToUtf8(field.text());
                        const double parsed = std::strtod(text.c_str(), &end);
                        if (end != text.c_str()) {
                            apply(index, parsed);
                        }
                        refresh();   // a refused value goes back to the kept one
                        return SyncReturn::Handled;
                    });
                    break;
                }
            }
            if (View* control = controlOf(index)) {
                control->setName("option_" + row.option.id);   // a GUI test finds the control by it
            }
            if (index > 0) {
                built.rowsHeight += kSpacing;
            }
            holder->setDesiredSize(Size(inside, height));
            holder->setBounds(Rect(0.0f, built.rowsHeight, inside, height));
            for (View* view : std::initializer_list<View*>{holder, row.label, row.segments, row.toggle, row.slider, row.field}) {
                if (view != nullptr) {
                    view->setVisible(true);   // a view made in code starts hidden
                }
            }
            row.holder = holder;
            addChild(holder);
            built.rowsHeight += height;
        }
        setDesiredSize(Size(inside, built.rowsHeight));
        setBounds(Rect(bounds().left(), bounds().top(), inside, built.rowsHeight));
        refresh();
        return built;
    }

    double ToolOptionsForm::value(std::size_t row) const {
        return row < rows_.size() && rows_[row].option.get ? rows_[row].option.get() : 0.0;
    }

    std::string ToolOptionsForm::textOf(std::size_t row) const {
        return row < rows_.size() && rows_[row].field != nullptr ? utf16ToUtf8(rows_[row].field->text()) : std::string();
    }

    void ToolOptionsForm::commitText(std::size_t row, bool refocus) {
        if (updating_ || committing_ || row >= rows_.size() || rows_[row].field == nullptr) {
            return;
        }
        committing_ = true;
        const ToolOption& option = rows_[row].option;
        const std::string typed = utf16ToUtf8(rows_[row].field->text());
        const bool enabled = !option.enabled || option.enabled();
        if (enabled && typed != option.text()) {
            option.setText(typed);
        }
        refresh();
        rows_[row].field->setText(utf8ToUtf16(option.text()));   // the field being typed in is skipped by refresh: a refused value goes back to the kept one
        committing_ = false;
        if (refocus) {   // gives the canvas the focus back; only Enter does, because the field losing the focus commits again and must not come back here
            onToggled(*this);
        }
    }

    View* ToolOptionsForm::controlOf(std::size_t row) const {
        if (row >= rows_.size()) {
            return nullptr;
        }
        const Row& r = rows_[row];
        if (r.option.kind == ToolOption::Kind::Text) {
            return r.field;
        }
        if (r.segments != nullptr) {
            return r.segments;
        }
        if (r.toggle != nullptr) {
            return r.toggle;
        }
        if (!r.buttons.empty()) {
            return r.buttons.front();
        }
        return r.slider;
    }

    void ToolOptionsForm::apply(std::size_t row, double value) {
        if (row >= rows_.size()) {
            return;
        }
        const ToolOption& option = rows_[row].option;
        if (option.enabled && !option.enabled()) {
            refresh();
            return;
        }
        option.set(std::clamp(value, option.min, option.kind == ToolOption::Kind::Choice ? double(option.choices.size()) - 1.0 : option.max));
        refresh();
    }

    void ToolOptionsForm::resetAll() {
        // Twice: a row that was greyed on the first pass may be enabled by the reset of a later one.
        for (int pass = 0; pass < 2; ++pass) {
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                if (rows_[i].option.resets && rows_[i].option.kind != ToolOption::Kind::Action && rows_[i].option.kind != ToolOption::Kind::Text) {
                    apply(i, rows_[i].option.reset);
                }
            }
        }
    }

    void ToolOptionsForm::refresh() {
        updating_ = true;
        for (Row& row : rows_) {
            const bool enabled = !row.option.enabled || row.option.enabled();
            if (row.option.kind == ToolOption::Kind::Action) {
                for (Button* button : row.buttons) {
                    button->setEnabled(enabled);
                }
                continue;
            }
            if (row.option.kind == ToolOption::Kind::Text) {
                if (row.field != nullptr) {
                    if (!row.field->isFocused()) {   // never rewrite what is being typed
                        row.field->setText(utf8ToUtf16(row.option.text()));
                    }
                    row.field->setEnabled(enabled);
                }
                if (row.label != nullptr) {
                    row.label->setEnabled(enabled);
                }
                continue;
            }
            const double v = row.option.get();
            if (row.segments != nullptr) {
                for (std::size_t i = 0; i < row.option.choices.size(); ++i) {
                    row.segments->setSegmentEnabled(i, true);   // a disabled segment cannot be selected
                }
                row.segments->setSelectedIndex(std::size_t(std::max(0.0, v)));
            }
            if (row.toggle != nullptr) {
                row.toggle->setChecked(v >= 0.5);
                row.toggle->setEnabled(enabled);
            }
            if (row.slider != nullptr) {
                row.slider->setValue(float(v));
                row.slider->setEnabled(enabled);
            }
            if (row.field != nullptr) {
                row.field->setText(utf8ToUtf16(std::to_string(int(std::lround(v)))));
                row.field->setEnabled(enabled);
            }
            if (row.segments != nullptr) {
                for (std::size_t i = 0; i < row.option.choices.size(); ++i) {
                    row.segments->setSegmentEnabled(i, enabled || i == std::size_t(std::max(0.0, v)));
                }
            }
            if (row.label != nullptr) {
                row.label->setEnabled(enabled);
            }
        }
        updating_ = false;
    }

}
