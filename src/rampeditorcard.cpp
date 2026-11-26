#include "curvy/rampeditorcard.h"

#include <newui/bundle.h>
#include <newui/models.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* find(View& root, const std::string& name) {
            return dynamic_cast<T*>(root.findView(name));
        }

        std::wstring widen(const std::string& text) {
            return std::wstring(text.begin(), text.end());
        }

        std::string narrow(const std::wstring& text) {
            std::string out;
            out.reserve(text.size());
            for (const wchar_t c : text) {
                out.push_back(c < 128 ? char(c) : '?');
            }
            return out;
        }

        std::string number(float value) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.4g", double(value));
            return buffer;
        }

        bool parseNumber(const std::string& text, float& out) {
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            while (end != nullptr && *end == ' ') {
                ++end;
            }
            if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
                return false;
            }
            out = float(value);
            return true;
        }

        const jitnodes::RampInterp kInterps[] = {jitnodes::RampInterp::constant, jitnodes::RampInterp::linear, jitnodes::RampInterp::smooth,
                                                 jitnodes::RampInterp::catmullRom, jitnodes::RampInterp::monotone};

    }

    RampEditorCard::RampEditorCard(SubView& parent) : parent_(parent) {
        card_ = dynamic_cast<SubView*>(Bundle::instance().loadView("rampEditor"));
        if (card_ == nullptr) {
            return;
        }
        card_->setVisible(false);
        parent_.addChild(card_);

        title_ = find<Label>(*card_, "rampTarget");
        pointLabel_ = find<Label>(*card_, "rampPointLabel");
        error_ = find<Label>(*card_, "rampError");
        position_ = find<TextField>(*card_, "rampPos");
        value_ = find<TextField>(*card_, "rampValue");
        text_ = find<TextField>(*card_, "rampText");
        interpolation_ = find<DropDownList>(*card_, "rampInterp");
        preset_ = find<DropDownList>(*card_, "rampPreset");

        if (auto* holder = find<SubView>(*card_, "rampCurve")) {
            curve_ = new RampCurveView();
            curve_->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
            curve_->setModel(&model_);
            holder->addChild(curve_);
            curve_->onDragStarted += [this](RampCurveView&) {
                if (onGestureStarted) {
                    onGestureStarted();
                }
                return SyncReturn::Handled;
            };
            curve_->onChanged += [this](RampCurveView&) {
                refreshAll();
                announce();
                return SyncReturn::Handled;
            };
            curve_->onDragFinished += [this](RampCurveView&) {
                if (onGestureFinished) {
                    onGestureFinished();
                }
                return SyncReturn::Handled;
            };
            curve_->onSelectionChanged += [this](RampCurveView&) {
                refreshAll();
                return SyncReturn::Handled;
            };
        }

        if (interpolation_ != nullptr) {
            auto model = std::make_unique<StringListModel>();
            for (const jitnodes::RampInterp interp : kInterps) {
                model->addItem(jitnodes::Ramp::interpName(interp));
            }
            interpolation_->setModel(std::move(model));
            interpolation_->onSelectionChanged += [this](DropDownList& list) {
                if (!updating_ && list.selectedIndex().has_value()) {
                    chooseInterpolation(*list.selectedIndex());
                }
                return SyncReturn::Handled;
            };
        }
        if (preset_ != nullptr) {
            auto model = std::make_unique<StringListModel>();
            model->addItem("Choose...");
            for (const std::string& name : RampModel::presetNames()) {
                model->addItem(name);
            }
            preset_->setModel(std::move(model));
            preset_->setSelectedIndex(0);
            preset_->onSelectionChanged += [this](DropDownList& list) {
                if (updating_ || !list.selectedIndex().has_value() || *list.selectedIndex() == 0) {
                    return SyncReturn(SyncReturn::Handled);
                }
                const std::vector<std::string> names = RampModel::presetNames();
                choosePreset(names.at(*list.selectedIndex() - 1));
                return SyncReturn(SyncReturn::Handled);
            };
        }
        if (position_ != nullptr) {
            position_->onReturnPressed += [this](TextField&) {
                setPositionText(narrow(position_->text()));
                return SyncReturn::Handled;
            };
        }
        if (value_ != nullptr) {
            value_->onReturnPressed += [this](TextField&) {
                setValueText(narrow(value_->text()));
                return SyncReturn::Handled;
            };
        }
        if (text_ != nullptr) {
            text_->onReturnPressed += [this](TextField&) {
                setRampText(narrow(text_->text()));
                return SyncReturn::Handled;
            };
        }
        if (auto* add = find<Button>(*card_, "rampAdd")) {
            add->onClick += [this](Control&) {
                addPoint();
                return SyncReturn::Handled;
            };
        }
        if (auto* del = find<Button>(*card_, "rampDelete")) {
            del->onClick += [this](Control&) {
                deleteSelected();
                return SyncReturn::Handled;
            };
        }
        if (auto* resetButton = find<Button>(*card_, "rampReset")) {
            resetButton->onClick += [this](Control&) {
                reset();
                return SyncReturn::Handled;
            };
        }
        if (auto* closeButton = find<ToolbarButton>(*card_, "rampClose")) {
            closeButton->setIcon("icons/close.svg");
            closeButton->setIconSize(14.0f);
            closeButton->onClick += [this](Control&) {
                close();
                if (onDismissed) {
                    onDismissed();
                }
                return SyncReturn::Handled;
            };
        }
    }

    void RampEditorCard::open(const std::string& target, const std::string& text) {
        if (card_ == nullptr) {
            return;
        }
        std::string problem;
        model_ = RampModel::fromText(text, &problem);
        opening_ = model_.text();
        if (title_ != nullptr) {
            title_->setText(target);
        }
        open_ = true;
        card_->setVisible(true);
        refreshAll();
        if (error_ != nullptr && !problem.empty()) {
            error_->setText(problem);
        }
        card_->updateLayout();
        parent_.style().markDirty();
    }

    void RampEditorCard::close() {
        if (card_ != nullptr && open_) {
            card_->setVisible(false);
            parent_.style().markDirty();
        }
        open_ = false;
    }

    bool RampEditorCard::contains(const Point& pt) const {
        if (card_ == nullptr || !open_) {
            return false;
        }
        const Rect r = card_->bounds();
        return pt.x >= r.left() && pt.x <= r.left() + r.width() && pt.y >= r.top() && pt.y <= r.top() + r.height();
    }

    void RampEditorCard::setGhost(std::vector<double> positions) {
        if (curve_ != nullptr) {
            curve_->setGhost(std::move(positions));
        }
    }

    void RampEditorCard::moveTo(float x, float y) {
        if (card_ == nullptr) {
            return;
        }
        const Size size = card_->bounds().size();
        card_->setBounds(Rect(x, y, size.width, size.height));
        parent_.style().markDirty();
    }

    void RampEditorCard::showText(const std::string& text) {
        if (!open_ || (curve_ != nullptr && curve_->isDragging())) {
            return;
        }
        if (model_.setText(text).empty()) {
            refreshAll();
        }
    }

    void RampEditorCard::refreshAll() {
        if (card_ == nullptr) {
            return;
        }
        updating_ = true;
        const std::size_t selected = model_.selected();
        const jitnodes::RampPoint& point = model_.points()[selected];
        if (pointLabel_ != nullptr) {
            pointLabel_->setText("Point " + std::to_string(selected + 1) + " of " + std::to_string(model_.size()));
        }
        if (position_ != nullptr && !position_->isFocused()) {
            position_->setText(widen(number(point.pos)));
        }
        if (value_ != nullptr && !value_->isFocused()) {
            value_->setText(widen(number(point.value)));
        }
        if (interpolation_ != nullptr) {
            for (std::size_t i = 0; i < std::size(kInterps); ++i) {
                if (kInterps[i] == point.interp) {
                    interpolation_->setSelectedIndex(i);
                }
            }
        }
        if (text_ != nullptr && !text_->isFocused()) {
            text_->setText(widen(model_.text()));
        }
        if (error_ != nullptr) {
            error_->setText("");
        }
        updating_ = false;
        card_->style().markDirty();
    }

    void RampEditorCard::announce() {
        if (onChanged) {
            onChanged(model_.text());
        }
    }

    void RampEditorCard::applyAsGesture(const std::function<void()>& change) {
        if (onGestureStarted) {
            onGestureStarted();
        }
        change();
        refreshAll();
        announce();
        if (onGestureFinished) {
            onGestureFinished();
        }
        if (curve_ != nullptr) {
            curve_->style().markDirty();
        }
    }

    void RampEditorCard::addPoint() {
        applyAsGesture([this]() {
            const std::size_t at = model_.selected();
            const auto& points = model_.points();
            float position = 0.5f;
            if (at + 1 < points.size()) {
                position = 0.5f * (points[at].pos + points[at + 1].pos);
            } else if (at > 0) {
                position = 0.5f * (points[at - 1].pos + points[at].pos);
            }
            model_.addPoint(position);
        });
    }

    void RampEditorCard::deleteSelected() {
        if (model_.size() <= 2) {
            return;
        }
        applyAsGesture([this]() { model_.removePoint(model_.selected()); });
    }

    bool RampEditorCard::setPositionText(const std::string& text) {
        float value = 0.0f;
        if (!parseNumber(text, value)) {
            refreshAll();
            return false;
        }
        applyAsGesture([this, value]() { model_.setPosition(model_.selected(), value); });
        return true;
    }

    bool RampEditorCard::setValueText(const std::string& text) {
        float value = 0.0f;
        if (!parseNumber(text, value)) {
            refreshAll();
            return false;
        }
        applyAsGesture([this, value]() { model_.setValue(model_.selected(), value); });
        return true;
    }

    bool RampEditorCard::setRampText(const std::string& text) {
        const std::string problem = jitnodes::Ramp::check(text);
        if (!problem.empty()) {
            if (error_ != nullptr) {
                error_->setText(problem);
            }
            return false;
        }
        applyAsGesture([this, &text]() { model_.setText(text); });
        return true;
    }

    void RampEditorCard::chooseInterpolation(std::size_t index) {
        if (index >= std::size(kInterps)) {
            return;
        }
        applyAsGesture([this, index]() { model_.setInterp(model_.selected(), kInterps[index]); });
    }

    bool RampEditorCard::choosePreset(const std::string& name) {
        const std::vector<std::string> names = RampModel::presetNames();
        if (std::find(names.begin(), names.end(), name) == names.end()) {
            return false;
        }
        applyAsGesture([this, &name]() { model_.applyPreset(name); });
        if (preset_ != nullptr) {
            updating_ = true;
            preset_->setSelectedIndex(0);
            updating_ = false;
        }
        return true;
    }

    void RampEditorCard::reset() {
        applyAsGesture([this]() { model_.setText(opening_); });
    }

    std::string RampEditorCard::errorText() const {
        return error_ != nullptr ? error_->text() : std::string();
    }

    std::string RampEditorCard::pointLabel() const {
        return pointLabel_ != nullptr ? pointLabel_->text() : std::string();
    }

    std::string RampEditorCard::positionText() const {
        return position_ != nullptr ? narrow(position_->text()) : std::string();
    }

    std::string RampEditorCard::valueText() const {
        return value_ != nullptr ? narrow(value_->text()) : std::string();
    }

    std::size_t RampEditorCard::interpolationIndex() const {
        return interpolation_ != nullptr && interpolation_->selectedIndex().has_value() ? *interpolation_->selectedIndex() : 0;
    }

}
