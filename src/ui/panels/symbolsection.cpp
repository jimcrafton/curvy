#include "curvy/ui/panels/symbolsection.h"

#include "curvy/base/units.h"
#include "curvy/base/utf8.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/panels/nodepanel.h"

#include <newui/bundle.h>

#include <algorithm>
#include <exception>
#include <map>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPad = 4.0f;
        constexpr float kCaption = 96.0f;
        constexpr float kReset = 58.0f;
        constexpr float kTick = 18.0f;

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
        row.reset->setText("Reset");
        row.holder->addChild(row.reset);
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
        setVisible(instance_ || !shown_.empty());
        if (!isVisible()) {
            return;
        }
        while (rows_.size() < shown_.size()) {
            addRow();
        }
        title_->setText(instance_ ? "Instance of " + objectLabel(document_.node(symbol)) : std::string("Expose on instances"));
        edit_->setVisible(instance_);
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
            if (instance_) {
                const SketchDocument::InstanceParam& param = shown_[i].own;
                row.caption->setText(param.name);
                if (!same || !row.field->isFocused()) {
                    row.field->setText(utf8ToUtf16(valueText(param)));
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
        setDesiredSize(Size(content_->desiredSize().width, kRowHeight * float(1 + shown_.size())));
        layoutRows();
    }

    void SymbolSection::layoutRows() {
        const float width = bounds().width();
        content_->setBounds(Rect(0.0f, 0.0f, width, bounds().height()));
        titleRow_->setBounds(Rect(0.0f, 0.0f, width, kRowHeight));
        if (auto* row = dynamic_cast<SubView*>(titleRow_)) {
            row->updateLayout();
        }
        rowsBox_->setBounds(Rect(0.0f, kRowHeight, width, kRowHeight * float(shown_.size())));
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const Row& row = rows_[i];
            row.holder->setBounds(Rect(0.0f, kRowHeight * float(i), width, kRowHeight));
            row.expose->setBounds(Rect(kPad, (kRowHeight - kTick) * 0.5f, kTick, kTick));
            const float left = instance_ ? kPad : kPad + kTick + 6.0f;
            row.caption->setBounds(Rect(left, 0.0f, instance_ ? kCaption : (std::max)(0.0f, width - left - kPad), kRowHeight));
            const float field = kPad + kCaption + 6.0f, reset = width - kPad - kReset;
            const float high = (std::min)(kRowHeight, row.field->desiredSize().height);
            row.field->setBounds(Rect(field, (kRowHeight - high) * 0.5f, (std::max)(0.0f, reset - 6.0f - field), high));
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
        const LengthUnit unit = document_.units().length;
        return units::number(units::fromPoints(double(value(0)), unit, double(document_.ppi()))) + " " + units::name(unit);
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
                double points = 0.0;
                if (!units::parseLength(text, document_.units().length, double(document_.ppi()), points)) {
                    throw std::runtime_error("'" + text + "' is not a length");
                }
                values = {{param.params.front(), float(points)}};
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
