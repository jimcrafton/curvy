#include "curvy/ui/panels/symbolsection.h"

#include "curvy/base/units.h"
#include "curvy/base/utf8.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <exception>
#include <map>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPad = 4.0f;
        constexpr float kCaption = 84.0f;
        constexpr float kLastKey = 58.0f;
        constexpr float kReset = 24.0f;
        constexpr float kTick = 18.0f;
        constexpr float kSwatch = 18.0f;
        constexpr float kGap = 6.0f;

        template <typename T>
        T* need(SubView& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("the symbol section has no view named \"") + name + "\"");
            }
            return found;
        }

    }

    SymbolSection::SymbolSection(SketchDocument& document) : document_(document) {
        setName("nodePanelSymbolSection");
        View* loaded = Bundle::instance().loadView("nodePanelSymbol");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/nodePanelSymbol.newui did not load");
        }
        addChild(content_);
        content_->setLayout(nullptr);
        titleRow_ = need<View>(*content_, "symbolTitleRow");
        title_ = need<Label>(*content_, "symbolTitle");
        edit_ = need<Button>(*content_, "symbolEdit");
        rowsBox_ = need<SubView>(*content_, "symbolParams");
        rowsBox_->setLayout(nullptr);
        buildTime();
        connect(edit_->onClick, [this](Control&) {
            onEditRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onSizeChanged, [this](View&, const Size&) {
            layoutRows();
            return SyncReturn(SyncReturn::Ignored);
        });
        show(kNoNode);
    }

    void SymbolSection::buildTime() {
        timeBox_ = need<SubView>(*content_, "symbolTime");
        timeBox_->setLayout(nullptr);
        modeRow_ = need<SubView>(*content_, "symbolModeRow");
        modeRow_->setLayout(nullptr);
        modeCaption_ = need<Label>(*content_, "symbolModeName");
        mode_ = need<DropDownList>(*content_, "symbolMode");
        updating_ = true;
        auto* names = new StringListModel();
        for (const char* name : {"Loop", "Play once", "One frame"}) {
            names->addItem(name);
        }
        mode_->setModel(names);
        updating_ = false;
        connect(mode_->onSelectionChanged, [this](DropDownList& list) {
            if (!updating_ && list.selectedIndex().has_value()) {
                setMode(static_cast<jitnodes::InstanceTime>(*list.selectedIndex()));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        const std::pair<const char*, const char*> rows[] = {{"symbolOffset", "timeOffset"}, {"symbolSpeed", "timeSpeed"}, {"symbolFrame", "timeFrame"}, {"symbolLength", ""}};
        for (std::size_t i = 0; i < std::size(rows); ++i) {
            const Time which = static_cast<Time>(i);
            const std::string name = rows[i].first;
            TimeRow& row = time_[i];
            row.param = rows[i].second;
            row.holder = need<SubView>(*content_, (name + "Row").c_str());
            row.holder->setLayout(nullptr);
            row.caption = need<Label>(*content_, (name + "Name").c_str());
            row.field = need<TextField>(*content_, name.c_str());
            connect(row.field->onReturnPressed, [this, which](TextField& field) {
                setTime(which, utf16ToUtf8(field.text()));
                return SyncReturn(SyncReturn::Handled);
            });
            if (row.param.empty()) {
                continue;
            }
            row.key = new KeyDiamond();
            row.key->setName(name + "Key");
            row.holder->addChild(row.key);
            connect(row.key->onClicked, [this, which](KeyDiamond&) {
                toggleTimeKey(which);
                return SyncReturn(SyncReturn::Handled);
            });
            makeScrub(*row.caption, [this, param = row.param](NodeRef& node, std::string& name) {
                node = instance_ ? document_.instanceNodeOf(node_) : kNoNode;
                name = param;
                return node.valid();
            }, which == Time::Speed ? 0.01 : 1.0);
        }
        lastKey_ = need<Button>(*content_, "symbolLengthReset");
        connect(lastKey_->onClick, [this](Control&) {
            setTime(Time::Length, "0");
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void SymbolSection::makeScrub(Label& caption, const std::function<bool(NodeRef&, std::string&)>& target, double unit) {
        NumberScrubber* scrubber = NumberScrubber::attach(caption, unit, -1e9, 1e9);
        connect(scrubber->onBegin, [this, target](NumberScrubber&, double& value) {
            NodeRef node;
            std::string param;
            if (!target(node, param)) {
                return SyncReturn(SyncReturn::Ignored);
            }
            scrubBefore_ = document_.snapshotGraph();
            value = double(document_.networkOf(node.scope).paramValueQuiet(node.id, param));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(scrubber->onChange, [this, target](NumberScrubber&, double value) {
            NodeRef node;
            std::string param;
            if (target(node, param)) {
                document_.setGraphFloatLive(node, param, float(param == "timeFrame" ? (std::max)(0.0, value) : value));
                show(node_);
                onEdited(*this);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(scrubber->onEnd, [this](NumberScrubber&, bool changed) {
            if (changed && scrubBefore_) {
                document_.commitGraphEdit(*scrubBefore_, "Change Instance");
            }
            scrubBefore_.reset();
            show(node_);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void SymbolSection::addRow() {
        const std::size_t index = rows_.size();
        const std::string number = std::to_string(index);
        Row row;
        row.holder = new SubView();
        row.holder->setName("symbolParam" + number);
        rowsBox_->addChild(row.holder);
        row.expose = new Toggle();
        row.expose->setName("symbolExpose" + number);
        row.holder->addChild(row.expose);
        row.key = new KeyDiamond();
        row.key->setName("symbolParamKey" + number);
        row.holder->addChild(row.key);
        connect(row.key->onClicked, [this, index](KeyDiamond&) {
            toggleKey(index);
            return SyncReturn(SyncReturn::Handled);
        });
        row.swatch = new SubView();
        row.swatch->setName("symbolParamSwatch" + number);
        row.swatch->setCursor(Cursor(CursorKind::Hand));
        row.holder->addChild(row.swatch);
        connect(row.swatch->onMouseDown, [this, index](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0 || index >= shown_.size()) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onColourRequested(*this, shown_[index].own);
            return SyncReturn(SyncReturn::Handled);
        });
        row.caption = new Label();
        row.caption->setName("symbolParamName" + number);
        row.caption->setTextAlignment(TextAlignment::Left);
        row.caption->setTextRole("ControlText");
        row.holder->addChild(row.caption);
        row.field = new TextField();
        row.field->setName("symbolParamValue" + number);
        row.field->setTextRole("ControlText");
        row.holder->addChild(row.field);
        row.reset = new Button();
        row.reset->setName("symbolReset" + number);
        row.reset->setText("\xE2\x86\xBA");   // an arrow turning back
        row.holder->addChild(row.reset);
        makeScrub(*row.caption, [this, index](NodeRef& node, std::string& param) { return numberAt(index, node, param); }, 1.0);
        connect(row.expose->onCheckedChanged, [this, index](Toggle& toggle) {
            if (!updating_) {
                setExposed(index, toggle.isChecked());
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.field->onReturnPressed, [this, index](TextField& field) {
            setValue(index, utf16ToUtf8(field.text()));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(row.reset->onClick, [this, index](Control&) {
            reset(index);
            return SyncReturn(SyncReturn::Handled);
        });
        rows_.push_back(row);
    }

    void SymbolSection::show(const NodeRef& node) {
        const bool same = node == node_;
        node_ = node.valid() && document_.hasNode(node) ? node : kNoNode;
        const NodeRef symbol = node_.valid() ? document_.definitionOf(node_) : kNoNode;
        instance_ = symbol.valid();
        shown_.clear();
        if (instance_) {
            for (SketchDocument::InstanceParam& param : document_.instanceParams(node_)) {
                shown_.push_back({std::move(param), {}});
            }
        } else if (node_.valid()) {
            for (SketchDocument::ExposableParam& param : document_.exposableParams(node_)) {
                shown_.push_back({{}, std::move(param)});
            }
        }
        while (rows_.size() < shown_.size()) {
            addRow();
        }
        setVisible(instance_ || !shown_.empty());   // lays the rows out
        if (!isVisible()) {
            return;
        }
        title_->setText(instance_ ? "Instance of " + objectLabel(document_.node(symbol)) : std::string("Expose on instances"));
        edit_->setVisible(instance_);
        showTime();
        updating_ = true;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            Row& row = rows_[i];
            row.holder->setVisible(i < shown_.size());
            if (i >= shown_.size()) {
                continue;
            }
            row.expose->setVisible(!instance_);
            row.field->setVisible(instance_);
            row.reset->setVisible(instance_);
            row.key->setVisible(false);
            row.swatch->setVisible(instance_ && shown_[i].own.colour);
            NodeRef number;
            std::string unused;
            row.caption->setCursor(Cursor(numberAt(i, number, unused) ? CursorKind::SizeWE : CursorKind::Arrow));
            if (instance_) {
                const SketchDocument::InstanceParam& param = shown_[i].own;
                row.caption->setText(param.name);
                if (!same || !row.field->isFocused()) {
                    fillRow(i);
                }
                row.reset->setEnabled(param.own);
            } else {
                const SketchDocument::ExposableParam& param = shown_[i].inside;
                const std::string name = document_.exposedAs(param.node, param.param);
                row.caption->setText(name.empty() ? param.caption : param.caption + " (" + name + ")");
                row.expose->setChecked(!name.empty());
            }
        }
        updating_ = false;
        std::size_t timeRows = instance_ ? 1 : 0;
        for (const TimeRow& row : time_) {
            timeRows += instance_ && row.holder->isVisible() ? 1 : 0;
        }
        setDesiredSize(Size(content_->desiredSize().width, kRowHeight * float(1 + timeRows + shown_.size())));
        layoutRows();
    }

    void SymbolSection::layoutRows() {
        const float width = bounds().width();
        content_->setBounds(Rect(0.0f, 0.0f, width, bounds().height()));
        titleRow_->setBounds(Rect(0.0f, 0.0f, width, kRowHeight));
        if (auto* row = dynamic_cast<SubView*>(titleRow_)) {
            row->updateLayout();
        }
        const float fieldLeft = kPad + KeyDiamond::kWidth + kCaption + kGap;
        float top = 0.0f;
        const auto place = [&](SubView& holder, Label& caption, View& value, KeyDiamond* key, float right) {
            holder.setBounds(Rect(0.0f, top, width, kRowHeight));
            const float high = (std::min)(kRowHeight, value.desiredSize().height);
            if (key != nullptr) {
                key->setBounds(Rect(kPad, 0.0f, KeyDiamond::kWidth, kRowHeight));
            }
            caption.setBounds(Rect(kPad + KeyDiamond::kWidth, 0.0f, kCaption, kRowHeight));
            value.setBounds(Rect(fieldLeft, (kRowHeight - high) * 0.5f, (std::max)(0.0f, right - fieldLeft), high));
            top += kRowHeight;
        };
        timeBox_->setVisible(instance_);
        if (instance_) {
            place(*modeRow_, *modeCaption_, *mode_, nullptr, width - kPad);
            for (const TimeRow& row : time_) {
                if (!row.holder->isVisible()) {
                    continue;
                }
                const bool length = row.param.empty();
                place(*row.holder, *row.caption, *row.field, row.key, width - kPad - (length ? kLastKey + kGap : 0.0f));
                if (length) {
                    const Rect& field = row.field->bounds();
                    lastKey_->setBounds(Rect(width - kPad - kLastKey, field.pos().y, kLastKey, field.height()));
                }
            }
        }
        timeBox_->setBounds(Rect(0.0f, kRowHeight, width, top));
        rowsBox_->setBounds(Rect(0.0f, kRowHeight + top, width, kRowHeight * float(shown_.size())));
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const Row& row = rows_[i];
            row.holder->setBounds(Rect(0.0f, kRowHeight * float(i), width, kRowHeight));
            row.expose->setBounds(Rect(kPad, (kRowHeight - kTick) * 0.5f, kTick, kTick));
            row.key->setBounds(Rect(kPad, 0.0f, KeyDiamond::kWidth, kRowHeight));
            const float left = kPad + (instance_ ? KeyDiamond::kWidth : kTick + kGap);
            row.caption->setBounds(Rect(left, 0.0f, instance_ ? kCaption : (std::max)(0.0f, width - left - kPad), kRowHeight));
            float field = fieldLeft;
            const float reset = width - kPad - kReset;
            if (row.swatch->isVisible()) {
                row.swatch->setBounds(Rect(field, (kRowHeight - kSwatch) * 0.5f, kSwatch, kSwatch));
                field += kSwatch + kGap;
            }
            const float high = (std::min)(kRowHeight, row.field->desiredSize().height);
            row.field->setBounds(Rect(field, (kRowHeight - high) * 0.5f, (std::max)(0.0f, reset - kGap - field), high));
            row.reset->setBounds(Rect(reset, (kRowHeight - high) * 0.5f, kReset, high));
        }
        style().markDirty();
    }

    std::string SymbolSection::valueText(const SketchDocument::InstanceParam& param) const {
        const jitnodes::Node& node = document_.node(param.node);
        if (param.text) {
            return node.getString(param.params.front());
        }
        const auto value = [&](std::size_t i) { return document_.networkOf(param.node.scope).paramValueQuiet(param.node.id, param.params.at(i)); };
        if (param.colour) {
            return param.params.size() > 3 ? NodePanel::colorText(value(0), value(1), value(2), value(3)) : NodePanel::colorText(value(0), value(1), value(2));
        }
        return numberText(param.node, param.params.front(), true);
    }

    std::string SymbolSection::numberText(const NodeRef& node, const std::string& param, bool length) const {
        const LengthUnit unit = document_.units().length;
        return paramFieldText(document_, node, param, [&](double value) {
            return length ? units::number(units::fromPoints(value, unit, double(document_.ppi()))) + " " + units::name(unit) : units::number(value);
        });
    }

    bool SymbolSection::numberAt(std::size_t row, NodeRef& node, std::string& param) const {
        if (!instance_ || row >= shown_.size() || shown_[row].own.text || shown_[row].own.colour) {
            return false;
        }
        node = shown_[row].own.node;
        param = shown_[row].own.params.front();
        return true;
    }

    void SymbolSection::fillRow(std::size_t index) {
        const Row& row = rows_[index];
        const SketchDocument::InstanceParam& param = shown_[index].own;
        NodeRef node;
        std::string name;
        ParamDrive drive = ParamDrive::Plain;
        std::string text = valueText(param);
        if (numberAt(index, node, name)) {
            showKeyState(*row.key, document_, node, name);
            showEditTarget(*row.key, nullptr, document_, node, name);
            if (param.own) {
                drive = driveOf(document_, node, name);
            } else {
                const LengthUnit unit = document_.units().length;   // what it follows, not the link's text
                text = units::number(units::fromPoints(double(document_.networkOf(node.scope).paramValueQuiet(node.id, name)), unit, double(document_.ppi()))) +
                       " " + units::name(unit);
            }
        } else if (param.colour) {
            const auto channel = [&](std::size_t i) {
                return std::uint32_t(std::clamp(document_.networkOf(param.node.scope).paramValueQuiet(param.node.id, param.params.at(i)), 0.0f, 1.0f) * 255.0f + 0.5f);
            };
            row.swatch->style().setBackgroundColor(BLRgba32(0xFF000000u | (channel(0) << 16) | (channel(1) << 8) | channel(2)));
        }
        colourParamField(*row.field, drive);
        row.field->setText(utf8ToUtf16(text));
    }

    jitnodes::InstanceTime SymbolSection::mode() const { return static_cast<jitnodes::InstanceTime>(mode_->selectedIndex().value_or(0)); }

    void SymbolSection::showTime() {
        const NodeRef inner = instance_ ? document_.instanceNodeOf(node_) : kNoNode;
        if (!inner.valid()) {
            return;
        }
        const NodeRef symbol = document_.definitionOf(node_);
        const jitnodes::InstanceTime runs = static_cast<const jitnodes::InstanceNode&>(document_.node(inner)).timeMode();
        const bool still = runs == jitnodes::InstanceTime::frame;
        updating_ = true;
        mode_->setSelectedIndex(std::size_t(runs));
        updating_ = false;
        for (std::size_t i = 0; i < std::size(time_); ++i) {
            const TimeRow& row = time_[i];
            const Time which = static_cast<Time>(i);
            row.holder->setVisible(which == Time::Length || (which == Time::Frame) == still);
            if (row.key != nullptr) {
                showKeyState(*row.key, document_, inner, row.param);
                showEditTarget(*row.key, nullptr, document_, inner, row.param);
                colourParamField(*row.field, driveOf(document_, inner, row.param));
            }
            if (!row.field->isFocused()) {
                row.field->setText(utf8ToUtf16(which == Time::Length ? units::number(document_.symbolLength(symbol)) : numberText(inner, row.param, false)));
            }
        }
        lastKey_->setEnabled(document_.hasOwnLength(symbol));
    }

    void SymbolSection::followTime() {
        if (!instance_ || !isVisible() || scrubBefore_) {
            return;
        }
        showTime();
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            if (!rows_[i].field->isFocused()) {
                fillRow(i);
            }
        }
    }

    void SymbolSection::setMode(jitnodes::InstanceTime mode) {
        if (instance_) {
            attempt([&] { document_.setGraphParam(document_.instanceNodeOf(node_), "timeMode", float(mode)); });
        }
    }

    void SymbolSection::setTime(Time which, const std::string& text) {
        const TimeRow& row = time_[std::size_t(which)];
        if (!instance_) {
            return;
        }
        const NodeRef inner = document_.instanceNodeOf(node_), symbol = document_.definitionOf(node_);
        const bool length = which == Time::Length;
        if (text == (length ? units::number(document_.symbolLength(symbol)) : numberText(inner, row.param, false))) {
            return;
        }
        attempt([&] {
            if (!length) {
                applyText(inner, row.param, text, false);
                return;
            }
            double frames = 0.0;
            if (!units::parseQuantity(text, Quantity::None, document_.units(), double(document_.ppi()), frames)) {
                throw std::runtime_error("'" + text + "' is not a number of frames");
            }
            document_.setSymbolLength(symbol, frames);
        });
    }

    void SymbolSection::applyText(const NodeRef& node, const std::string& param, const std::string& text, bool length) {
        const std::string refused = applyParamText(document_, node, param, text, [&](const std::string& typed, double& number) {
            if (length) {
                return units::parseLength(typed, document_.units().length, double(document_.ppi()), number);
            }
            if (!units::parseQuantity(typed, Quantity::None, document_.units(), double(document_.ppi()), number)) {
                return false;
            }
            number = param == "timeFrame" ? (std::max)(0.0, number) : number;
            return true;
        });
        if (!refused.empty()) {
            throw std::runtime_error(refused);
        }
    }

    void SymbolSection::toggleTimeKey(Time which) {
        const std::string param = time_[std::size_t(which)].param;
        if (instance_ && !param.empty()) {
            attempt([&] { document_.toggleGraphKey(document_.instanceNodeOf(node_), param); });
        }
    }

    void SymbolSection::toggleKey(std::size_t row) {
        NodeRef node;
        std::string param;
        if (numberAt(row, node, param)) {
            attempt([&] { document_.toggleGraphKey(node, param); });
        }
    }

    void SymbolSection::attempt(const std::function<void()>& edit) {
        std::string refused;
        try {
            edit();
        } catch (const std::exception& problem) {
            refused = problem.what();
        }
        show(node_);
        if (refused.empty()) {
            onEdited(*this);
        } else {
            onRefused(*this, refused);
        }
    }

    void SymbolSection::setValue(std::size_t row, const std::string& text) {
        const SketchDocument::InstanceParam param = shown_.at(row).own;
        if (!instance_ || text == valueText(param)) {
            return;
        }
        attempt([&] {
            if (param.text) {
                document_.setGraphString(param.node, param.params.front(), text);
                return;
            }
            std::map<std::string, float> values;
            if (param.colour) {
                float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
                bool hasAlpha = false;
                if (!NodePanel::parseColor(text, r, g, b, a, hasAlpha)) {
                    throw std::runtime_error("'" + text + "' is not a colour (#RRGGBB)");
                }
                values = {{param.params[0], r}, {param.params[1], g}, {param.params[2], b}};
                if (hasAlpha && param.params.size() > 3) {
                    values[param.params[3]] = a;
                }
            } else {
                applyText(param.node, param.params.front(), text, true);
                return;
            }
            document_.setGraphFloats(param.node, values, "Set " + param.name);
        });
    }

    void SymbolSection::reset(std::size_t row) {
        const std::string name = shown_.at(row).own.name;
        if (instance_) {
            attempt([&] { document_.resetInstanceParam(node_, name); });
        }
    }

    void SymbolSection::setExposed(std::size_t row, bool on) {
        const SketchDocument::ExposableParam param = shown_.at(row).inside;
        if (!instance_) {
            attempt([&] { document_.setExposed(param.node, param.param, on); });
        }
    }

}
