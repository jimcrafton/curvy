#include "curvy/tracedimensiontool.h"

#include "curvy/canvasview.h"
#include "curvy/sketchdocument.h"
#include "curvy/theme.h"
#include "curvy/units.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPillHeight = 18.0f;
        constexpr float kPillPad = 6.0f;
        constexpr double kHitPixels = 4.0;

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        std::string narrowText(const std::wstring& text) {
            return std::string(text.begin(), text.end());
        }

        bool overlaps(const Rect& a, const Rect& b) {
            return a.left() < b.left() + b.width() && b.left() < a.left() + a.width() && a.top() < b.top() + b.height() && b.top() < a.top() + a.height();
        }

        std::string prefixFor(const std::string& name) {
            if (name == "width") {
                return "w ";
            }
            if (name == "height") {
                return "h ";
            }
            if (name == "radius") {
                return "r ";
            }
            if (name == "length") {
                return "len ";
            }
            if (name == "sweep") {
                return "sweep ";
            }
            if (name == "angle") {
                return "angle ";
            }
            if (name.compare(0, 6, "length") == 0) {
                return "#" + name.substr(6) + " ";
            }
            return std::string();
        }

    }

    void TraceDimensionTool::activate() {
        chosen_.reset();
        labels_.clear();
        context_.canvas.style().markDirty();
    }

    void TraceDimensionTool::cancel() {
        if (editing_) {
            closeField();
        }
    }

    std::optional<std::size_t> TraceDimensionTool::chosen() const {
        if (chosen_.has_value() && *chosen_ < context_.document.trace().items().size()) {
            return chosen_;
        }
        return std::nullopt;
    }

    void TraceDimensionTool::choose(std::optional<std::size_t> index) {
        if (editing_) {
            closeField();
        }
        chosen_ = index;
        context_.canvas.style().markDirty();
    }

    std::string TraceDimensionTool::textFor(const TraceFigure& figure) const {
        const DocumentUnits& units = context_.document.units();
        const double ppi = double(context_.document.ppi());
        const double shown = Units::toDisplay(figure.value, figure.angle ? Quantity::Angle : Quantity::Length, units, ppi);
        return prefixFor(figure.name) + (figure.angle ? Units::format(shown, units.angle, 2) : Units::format(shown, units.length, 2));
    }

    const std::vector<TraceDimensionTool::Label>& TraceDimensionTool::labels() const {
        labels_.clear();
        const std::optional<std::size_t> index = chosen();
        if (!index.has_value() || !context_.documentOpen()) {
            return labels_;
        }
        Font font = FontManager::getSystemFont(SystemUIFont::Message);
        font.setSize(11.0f);
        for (const TraceFigure& figure : TraceDimensions::figures(context_.document.trace().items()[*index])) {
            Label label;
            label.figure = figure;
            label.text = textFor(figure);
            const float width = font.measureText(label.text).width + 2.0f * kPillPad;
            const BLPoint at = context_.canvas.toView(figure.anchor);
            label.rect = Rect(float(at.x) - width * 0.5f, float(at.y) - kPillHeight * 0.5f, width, kPillHeight);
            // A label that lands on an earlier one steps down until it is clear, so a shape's figures stay readable together.
            for (int tries = 0; tries < 32; ++tries) {
                const bool clash = std::any_of(labels_.begin(), labels_.end(), [&](const Label& other) { return overlaps(label.rect, other.rect); });
                if (!clash) {
                    break;
                }
                label.rect = Rect(label.rect.left(), label.rect.top() + kPillHeight + 2.0f, width, kPillHeight);
            }
            labels_.push_back(label);
        }
        return labels_;
    }

    std::optional<std::size_t> TraceDimensionTool::labelAt(const Point& view, bool editableOnly) const {
        const std::vector<Label>& list = labels();
        for (std::size_t i = list.size(); i > 0; --i) {
            if (list[i - 1].rect.contains(view) && (!editableOnly || list[i - 1].figure.editable)) {
                return i - 1;
            }
        }
        return std::nullopt;
    }

    bool TraceDimensionTool::inputDown(const ToolEvent& event) {
        if (event.secondary || !context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        if (labelAt(event.view).has_value()) {
            return true;
        }
        const TraceLayer& trace = context_.document.trace();
        const std::size_t hit = trace.hitTest(event.document, kHitPixels / double(context_.canvas.zoom()));
        choose(hit < trace.items().size() ? std::optional<std::size_t>(hit) : std::nullopt);
        return true;
    }

    bool TraceDimensionTool::inputDoubleClick(const ToolEvent& event) {
        return !event.secondary && beginEdit(event.view);
    }

    bool TraceDimensionTool::keyDown(const ToolKeyEvent& event) {
        if (event.vk == vkEscape && !editing_ && chosen().has_value()) {
            choose(std::nullopt);
            return true;
        }
        return false;
    }

    bool TraceDimensionTool::beginEdit(const Point& view) {
        const std::optional<std::size_t> hit = labelAt(view, true);
        if (!hit.has_value()) {
            return false;
        }
        const Label label = labels_[*hit];
        if (field_ == nullptr) {
            field_ = new TextField();
            field_->setTextColor(BLRgba32(0xFFF0F0F0u));
            field_->caret().setColor(Theme::current().textColor());
            field_->setName("traceDimensionField");
            field_->setVisible(false);
            context_.canvas.addChild(field_);
            const std::weak_ptr<bool> alive = alive_;
            field_->onReturnPressed += [this, alive](TextField&) {
                if (!alive.expired() && editing_) {
                    commitEdit(narrowText(field_->text()));
                }
                return SyncReturn::Handled;
            };
            field_->onLostFocus += [this, alive](View&) {
                if (!alive.expired() && editing_) {
                    closeField();
                }
                return SyncReturn::Handled;
            };
            field_->onKeyDown += [this, alive](View&, std::uint32_t, int, int, std::uint32_t vk) {
                if (!alive.expired() && editing_ && vk == vkEscape) {
                    closeField();
                    return SyncReturn::Handled;
                }
                return SyncReturn::Ignored;
            };
        }
        const DocumentUnits& units = context_.document.units();
        const double ppi = double(context_.document.ppi());
        const double shown = Units::toDisplay(label.figure.value, label.figure.angle ? Quantity::Angle : Quantity::Length, units, ppi);
        const std::string typed = label.figure.angle ? Units::format(shown, units.angle, 3) : Units::format(shown, units.length, 3);
        field_->setText(std::wstring(typed.begin(), typed.end()));
        field_->setBounds(Rect(label.rect.left() - 12.0f, label.rect.top() - 2.0f, (std::max)(label.rect.width() + 24.0f, 96.0f), 22.0f));
        field_->setVisible(true);
        editName_ = label.figure.name;
        editing_ = true;
        if (RootView* root = field_->rootView()) {
            root->setFocusedSubView(field_);
        }
        field_->selectAll();
        context_.canvas.style().markDirty();
        return true;
    }

    bool TraceDimensionTool::commitEdit(const std::string& text) {
        const std::optional<std::size_t> index = chosen();
        if (!editing_ || !index.has_value()) {
            return false;
        }
        const std::string name = editName_;
        const TraceFigure* edited = nullptr;
        const std::vector<TraceFigure> figures = TraceDimensions::figures(context_.document.trace().items()[*index]);
        for (const TraceFigure& figure : figures) {
            if (figure.name == name) {
                edited = &figure;
            }
        }
        closeField();
        if (edited == nullptr) {
            return false;
        }
        double stored = 0.0;
        if (!Units::parseQuantity(text, edited->angle ? Quantity::Angle : Quantity::Length, context_.document.units(), double(context_.document.ppi()), stored)) {
            context_.say("'" + text + "' is not " + (edited->angle ? "an angle" : "a length"));
            return false;
        }
        const std::optional<TraceItem> changed = TraceDimensions::apply(context_.document.trace().items()[*index], name, stored);
        if (!changed.has_value()) {
            context_.say("That value does not fit this shape");
            return false;
        }
        try {
            context_.document.setTraceItem(*index, *changed);
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
            return false;
        }
        context_.canvas.style().markDirty();
        return true;
    }

    void TraceDimensionTool::closeField() {
        editing_ = false;
        editName_.clear();
        if (field_ != nullptr) {
            field_->setVisible(false);
        }
        context_.canvas.style().markDirty();
    }

    void TraceDimensionTool::cancelEdit() {
        if (editing_) {
            closeField();
        }
    }

    std::string TraceDimensionTool::editText() const {
        return field_ != nullptr ? narrowText(field_->text()) : std::string();
    }

    void TraceDimensionTool::paintOverlay(BLContext& ctx) const {
        const std::optional<std::size_t> index = chosen();
        if (!index.has_value()) {
            return;
        }
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        TraceLayer::paintItemAs(ctx, context_.document.trace().items()[*index], origin, double(context_.canvas.zoom()),
                                BLRgba32(Theme::argb(Theme::current().accent)), 2.0);
        Font font = FontManager::getSystemFont(SystemUIFont::Message);
        font.setSize(11.0f);
        BLFont* blFont = font.blFont();
        for (const Label& label : labels()) {
            const Rect& r = label.rect;
            ctx.set_fill_style(rgb(Theme::current().dimension, label.figure.editable ? 0xE6 : 0xB0));
            ctx.fill_round_rect(BLRoundRect(double(r.left()), double(r.top()), double(r.width()), double(r.height()), 4.0));
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(rgb(Theme::current().onAccent));
                ctx.fill_utf8_text(BLPoint(double(r.left() + kPillPad), double(r.top()) + 13.0), *blFont, label.text.c_str(), label.text.size());
            }
        }
    }

}
