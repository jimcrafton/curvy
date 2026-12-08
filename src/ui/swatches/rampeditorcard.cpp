#include "curvy/ui/swatches/rampeditorcard.h"

#include <newui/bundle.h>
#include <newui/models.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>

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

    RampEditorCard::RampEditorCard() {
        setName("rampEditorCard");
        View* loaded = Bundle::instance().loadView("rampEditor");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("RampEditorCard: Resources/rampEditor.newui did not load");
        }
        const Size size = content_->bounds().size();
        addChild(content_);
        content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setVisible(false);   // shown by open()

        connect(model_.onChanged, [this](Model&) {
            refreshAll();
            return SyncReturn::Handled;
        });

        title_ = find<Label>(*content_, "rampTarget");
        pointLabel_ = find<Label>(*content_, "rampPointLabel");
        error_ = find<Label>(*content_, "rampError");
        position_ = find<TextField>(*content_, "rampPos");
        value_ = find<TextField>(*content_, "rampValue");
        text_ = find<TextField>(*content_, "rampText");
        interpolation_ = find<DropDownList>(*content_, "rampInterp");
        preset_ = find<DropDownList>(*content_, "rampPreset");

        if (auto* holder = find<SubView>(*content_, "rampCurve")) {
            curve_ = new RampCurveView(model_);
            curve_->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
            holder->addChild(curve_);
            connect(curve_->onDragStarted, [this](RampCurveView&) {
                onGestureStarted(*this);
                return SyncReturn::Handled;
            });
            connect(curve_->onChanged, [this](RampCurveView&) {
                announce();
                return SyncReturn::Handled;
            });
            connect(curve_->onDragFinished, [this](RampCurveView&) {
                onGestureFinished(*this);
                return SyncReturn::Handled;
            });
        }

        if (interpolation_ != nullptr) {
            auto* model = new StringListModel();
            for (const jitnodes::RampInterp interp : kInterps) {
                model->addItem(jitnodes::Ramp::interpName(interp));
            }
            interpolation_->setModel(model);
            connect(interpolation_->onSelectionChanged, [this](DropDownList& list) {
                if (!updating_ && list.selectedIndex().has_value()) {
                    chooseInterpolation(*list.selectedIndex());
                }
                return SyncReturn::Handled;
            });
        }
        if (preset_ != nullptr) {
            auto* model = new StringListModel();
            model->addItem("Choose...");
            for (const std::string& name : RampModel::presetNames()) {
                model->addItem(name);
            }
            preset_->setModel(model);
            preset_->setSelectedIndex(0);
            connect(preset_->onSelectionChanged, [this](DropDownList& list) {
                if (updating_ || !list.selectedIndex().has_value() || *list.selectedIndex() == 0) {
                    return SyncReturn(SyncReturn::Handled);
                }
                const std::vector<std::string> names = RampModel::presetNames();
                choosePreset(names.at(*list.selectedIndex() - 1));
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (position_ != nullptr) {
            connect(position_->onReturnPressed, [this](TextField&) {
                setPositionText(narrow(position_->text()));
                return SyncReturn::Handled;
            });
        }
        if (value_ != nullptr) {
            connect(value_->onReturnPressed, [this](TextField&) {
                setValueText(narrow(value_->text()));
                return SyncReturn::Handled;
            });
        }
        if (text_ != nullptr) {
            connect(text_->onReturnPressed, [this](TextField&) {
                setRampText(narrow(text_->text()));
                return SyncReturn::Handled;
            });
        }
        if (auto* add = find<Button>(*content_, "rampAdd")) {
            connect(add->onClick, [this](Control&) {
                addPoint();
                return SyncReturn::Handled;
            });
        }
        if (auto* del = find<Button>(*content_, "rampDelete")) {
            connect(del->onClick, [this](Control&) {
                deleteSelected();
                return SyncReturn::Handled;
            });
        }
        if (auto* resetButton = find<Button>(*content_, "rampReset")) {
            connect(resetButton->onClick, [this](Control&) {
                reset();
                return SyncReturn::Handled;
            });
        }
        if (auto* closeButton = find<ToolbarButton>(*content_, "rampClose")) {
            closeButton->setIcon("icons/close.svg");
            closeButton->setIconSize(14.0f);
            connect(closeButton->onClick, [this](Control&) {
                close();
                onDismissed(*this);
                return SyncReturn::Handled;
            });
        }
    }

    void RampEditorCard::open(const std::string& target, const std::string& text) {
        std::string problem;
        model_.load(text, &problem);
        opening_ = model_.text();
        if (title_ != nullptr) {
            title_->setText(target);
        }
        open_ = true;
        setVisible(true);
        if (error_ != nullptr && !problem.empty()) {
            error_->setText(problem);
        }
        content_->updateLayout();
        style().markDirty();
    }

    void RampEditorCard::close() {
        if (open_) {
            setVisible(false);
            if (View* host = parent()) {
                host->style().markDirty();
            }
        }
        open_ = false;
    }

    bool RampEditorCard::contains(const Point& pt) const {
        if (!open_) {
            return false;
        }
        const Rect r = bounds();
        return pt.x >= r.left() && pt.x <= r.left() + r.width() && pt.y >= r.top() && pt.y <= r.top() + r.height();
    }

    void RampEditorCard::setGhost(std::vector<double> positions) {
        if (curve_ != nullptr) {
            curve_->setGhost(std::move(positions));
        }
    }

    void RampEditorCard::moveTo(float x, float y) {
        const Size size = bounds().size();
        setBounds(Rect(x, y, size.width, size.height));
        if (View* host = parent()) {
            host->style().markDirty();
        }
    }

    void RampEditorCard::showText(const std::string& text) {
        if (!open_ || (curve_ != nullptr && curve_->isDragging())) {
            return;
        }
        model_.setText(text);
    }

    void RampEditorCard::refreshAll() {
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
        style().markDirty();
    }

    void RampEditorCard::announce() {
        onChanged(*this, model_.text());
    }

    void RampEditorCard::applyAsGesture(const std::function<void()>& change) {
        onGestureStarted(*this);
        change();
        announce();
        onGestureFinished(*this);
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
