#include "curvy/ui/panels/gradientsection.h"

#include "curvy/base/utf8.h"
#include "curvy/document/appearancenode.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/cursor.h>
#include <newui/models.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        template <typename T>
        T* need(SubView& root, const std::string& name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error("the gradient section has no view named \"" + name + "\"");
            }
            return found;
        }

    }

    GradientSection::GradientSection() {
        setName("nodePanelGradientSection");
        View* loaded = Bundle::instance().loadView("nodePanelGradient");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/nodePanelGradient.newui did not load");
        }
        addChild(content_);
        barRow_ = need<View>(*content_, "gradientBarRow");
        stopRow_ = need<View>(*content_, "gradientStopRow");
        kind_ = need<DropDownList>(*content_, "gradientKind");
        swatch_ = need<View>(*content_, "gradientStopSwatch");
        color_ = need<TextField>(*content_, "gradientStopColor");
        offset_ = need<TextField>(*content_, "gradientStopOffset");
        delete_ = need<Button>(*content_, "gradientStopDelete");
        auto* keyHost = need<SubView>(*content_, "gradientKeyHost");
        auto* barHost = need<SubView>(*content_, "gradientBarHost");
        key_ = new KeyDiamond();
        key_->setName("gradientKey");
        keyHost->addChild(key_);
        key_->setBounds(Rect(0.0f, 0.0f, KeyDiamond::kWidth, 20.0f));
        bar_ = new GradientBar();
        bar_->setName("gradientBar");
        barHost->addChild(bar_);
        for (TextField* field : {color_, offset_}) {
            field->caret().setColor(Theme::current().textColor());
        }
        auto* kinds = new StringListModel();
        for (const char* name : {"Solid", "Linear", "Radial", "Points", "Conic", "Function"}) {
            kinds->addItem(name);
        }
        kind_->setModel(kinds);

        connect(barHost->onSizeChanged, [this](View&, const Size& size) {
            bar_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onSizeChanged, [this](View&, const Size& size) {
            content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            content_->updateLayout();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(kind_->onSelectionChanged, [this](DropDownList& list) {
            if (!filling_ && list.selectedIndex().has_value()) {
                chooseKind(Gradient::Kind(int(*list.selectedIndex())));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(key_->onClicked, [this](KeyDiamond&) {
            toggleKey();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar_->onDragStarted, [this](GradientBar&) {
            if (valid()) {
                before_ = graph_->snapshotGraph();
                changed_ = false;
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar_->onChanged, [this](GradientBar& bar) {
            if (valid()) {
                changed_ = true;
                writeStops(bar.stops());
                showStop();
                onEdited(*this);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar_->onDragFinished, [this](GradientBar&) {
            if (valid() && before_ && changed_) {
                graph_->commitGraphEdit(*before_, "Change Gradient");
                onEdited(*this);
            }
            before_.reset();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar_->onStopSelected, [this](GradientBar&) {
            showStop();
            return SyncReturn(SyncReturn::Handled);
        });
        swatch_->setCursor(Cursor(CursorKind::Hand));
        connect(swatch_->onMouseDown, [this](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onColourRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(color_->onReturnPressed, [this](TextField& field) {
            setStopColor(utf16ToUtf8(field.text()));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(offset_->onReturnPressed, [this](TextField& field) {
            setStopOffset(utf16ToUtf8(field.text()));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(delete_->onClick, [this](Control&) {
            removeStop();
            return SyncReturn(SyncReturn::Handled);
        });
        setVisible(false);
    }

    bool GradientSection::valid() const {
        return graph_ != nullptr && node_.valid() && graph_->hasNode(node_) && dynamic_cast<const AppearanceNode*>(&graph_->node(node_)) != nullptr;
    }

    void GradientSection::show(GraphDocument& graph, const NodeRef& node) {
        if (!(node == node_)) {
            before_.reset();
            bar_->select(0);
        }
        graph_ = &graph;
        node_ = node;
        setVisible(valid());
        if (!isVisible()) {
            return;
        }
        const auto& look = dynamic_cast<const AppearanceNode&>(graph_->node(node_));
        const Gradient::Kind kind = Gradient::Kind(std::clamp(int(std::lround(graph_->networkOf(node_.scope).paramValue(node_.id, "paint"))), 0, 5));
        filling_ = true;
        kind_->setSelectedIndex(std::size_t(kind));
        filling_ = false;
        const bool gradient = kind != Gradient::Kind::Solid;
        const bool stops = gradient && kind != Gradient::Kind::Function;   // a program makes its colours
        barRow_->setVisible(stops);
        stopRow_->setVisible(stops);
        if (stops) {
            bar_->setStops(look.stopsAt(graph_->time()), look.gradientAt(graph_->time()).blend, kind == Gradient::Kind::Points);
            showKeyState(*key_, *graph_, node_, AppearanceNode::stopsKeyParam);
            showStop();
        }
        fitHeight();
    }

    void GradientSection::followTime() {
        if (gradientShown() && valid() && !bar_->dragging() && !before_) {
            show(*graph_, node_);
        }
    }

    void GradientSection::fitHeight() {
        float height = 0.0f;
        for (const SubView* row : content_->childViews()) {
            if (row->isVisible()) {
                height += row->desiredSize().height;
            }
        }
        setDesiredSize(Size(content_->desiredSize().width, height));
        content_->updateLayout();
    }

    std::string GradientSection::stopColorText() const {
        const GradientStop& s = stop();
        return s.a < 1.0f ? NodePanel::colorText(s.r, s.g, s.b, s.a) : NodePanel::colorText(s.r, s.g, s.b);
    }

    std::string GradientSection::stopOffsetText() const {
        char text[32];
        std::snprintf(text, sizeof(text), "%g%%", std::round((bar_->points() ? Gradient::pointOf(stop()).radius : stop().offset) * 1000.0) / 10.0);
        return text;
    }

    void GradientSection::showStop() {
        if (bar_->stops().empty()) {
            return;
        }
        swatch_->style().setBackgroundColor(Color(stop().r, stop().g, stop().b, 1.0f).toBLRgba32());
        swatch_->style().markDirty();
        if (!color_->isFocused()) {
            color_->setText(utf8ToUtf16(stopColorText()));
        }
        if (!offset_->isFocused()) {
            offset_->setText(utf8ToUtf16(stopOffsetText()));
        }
        delete_->setEnabled(bar_->stops().size() > 2);
        onStopShown(*this);
    }

    void GradientSection::chooseKind(Gradient::Kind kind) {
        if (!valid()) {
            return;
        }
        try {
            graph_->setGraphParam(node_, "paint", float(int(kind)));
        } catch (const LayerRefusal&) {   // the document reported it
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        onEdited(*this);
        show(*graph_, node_);
    }

    void GradientSection::writeStops(const Gradient::Stops& stops) {
        graph_->setGradientStopsLive(node_, stops);
        showKeyState(*key_, *graph_, node_, AppearanceNode::stopsKeyParam);
    }

    void GradientSection::commitStops(const Gradient::Stops& stops, const std::string& what) {
        if (stops != bar_->stops()) {
            const jitnodes::GraphSnapshot before = graph_->snapshotGraph();
            writeStops(stops);
            graph_->commitGraphEdit(before, what);
            onEdited(*this);
        }
        show(*graph_, node_);
    }

    void GradientSection::setStopColorLive(const Color& color) {
        if (!valid() || bar_->stops().empty()) {
            return;
        }
        Gradient::Stops stops = bar_->stops();
        GradientStop& changed = stops[bar_->selected()];
        changed.r = color.r;
        changed.g = color.g;
        changed.b = color.b;
        changed.a = color.a;
        changed.link = 0;
        writeStops(stops);
        bar_->setStops(stops, graph_->hasNode(node_) ? dynamic_cast<const AppearanceNode&>(graph_->node(node_)).gradientAt(graph_->time()).blend : Gradient::Blend::Srgb,
                       bar_->points());
        showStop();
        onEdited(*this);
    }

    void GradientSection::setStopColor(const std::string& text) {
        if (!valid() || bar_->stops().empty()) {
            return;
        }
        Gradient::Stops stops = bar_->stops();
        GradientStop& changed = stops[bar_->selected()];
        bool hasAlpha = false;
        GradientStop typed = changed;
        typed.a = 1.0f;
        if (!NodePanel::parseColor(text, typed.r, typed.g, typed.b, typed.a, hasAlpha)) {
            onRefused(*this, "'" + text + "' is not a colour (use #RRGGBB or #RRGGBBAA)");
        } else if (text != stopColorText()) {
            typed.link = 0;
            changed = typed;
        }
        commitStops(stops, "Change Stop Colour");
        color_->setText(utf8ToUtf16(stopColorText()));
    }

    void GradientSection::setStopOffset(const std::string& text) {
        if (!valid() || bar_->stops().empty()) {
            return;
        }
        Gradient::Stops stops = bar_->stops();
        GradientStop moved = stops[bar_->selected()];
        char* end = nullptr;
        const double percent = std::strtod(text.c_str(), &end);
        const std::string rest = end != nullptr ? std::string(end) : std::string();
        if (end == text.c_str() || !std::isfinite(percent) || rest.find_first_not_of(" %") != std::string::npos) {
            onRefused(*this, "'" + text + "' is not a " + (bar_->points() ? "reach in parts of the shape (2% to 200%)" : "place along the gradient (0% to 100%)"));
        } else if (bar_->points() && text != stopOffsetText()) {
            GradientStop& changed = stops[bar_->selected()];
            changed = Gradient::pointOf(changed);
            changed.radius = std::clamp(percent / 100.0, Gradient::kLeastRadius, Gradient::kMostRadius);
            commitStops(stops, "Change Point Reach");
        } else if (text != stopOffsetText()) {
            moved.offset = std::clamp(percent / 100.0, 0.0, 1.0);
            stops.erase(stops.begin() + std::ptrdiff_t(bar_->selected()));
            const auto after = std::upper_bound(stops.begin(), stops.end(), moved.offset, [](double offset, const GradientStop& one) { return offset < one.offset; });
            const std::size_t index = std::size_t(after - stops.begin());
            stops.insert(after, moved);
            commitStops(stops, "Move Stop");
            bar_->select(index);
        }
        offset_->setText(utf8ToUtf16(stopOffsetText()));
    }

    void GradientSection::toggleKey() {
        if (!valid()) {
            return;
        }
        try {
            graph_->toggleGraphKey(node_, AppearanceNode::stopsKeyParam);
        } catch (const std::exception& error) {
            onRefused(*this, error.what());
        }
        onEdited(*this);
        show(*graph_, node_);
    }

}
