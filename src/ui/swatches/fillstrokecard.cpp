#include "curvy/ui/swatches/fillstrokecard.h"

#include "curvy/ui/widgets/placeholder.h"

#include <newui/bundle.h>

#include <algorithm>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kWidth = 230.0f;   // ColorPickerCard's width
    }

    FillStrokeCard::FillStrokeCard() {
        setName("colorCard");
        setVisible(false);   // shown by open()
        View* loaded = Bundle::instance().loadView("fillStrokeCard");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr && loaded != nullptr) {
            loaded->free();
        }
        if (content_ != nullptr) {
            content_->setName("colorCardContent");   // the card itself is colorCard, which automation finds by name
            content_->setVisible(true);
            addChild(content_);
            if (auto* close = dynamic_cast<ToolbarButton*>(content_->findView("colorCardClose"))) {
                close->setIcon("icons/close.svg");
                close->setIconSize(14.0f);
                connect(close->onClick, [this](Control&) {
                    this->close();
                    onDismissed.syncCall(*this);
                    return SyncReturn(SyncReturn::Handled);
                });
            }
            fillTab_ = makeTab("colorCardFill", ColorChipTab::Part::Fill);
            strokeTab_ = makeTab("colorCardStroke", ColorChipTab::Part::Stroke);
            none_ = iconButton("colorCardNone", "icons/color-none.svg");
            for (ColorChipTab* tab : {fillTab_, strokeTab_}) {
                if (tab == nullptr) {
                    continue;
                }
                const Target chosen = tab == fillTab_ ? Target::Fill : Target::Stroke;
                hoverText(*tab, chosen == Target::Fill ? "Fill" : "Stroke");
                connect(tab->onClick, [this, chosen](Control&) {
                    const bool changed = target_ != chosen;
                    setTarget(chosen);   // a click on the lit tab leaves it lit
                    if (changed) {
                        onTargetChanged.syncCall(*this);
                    }
                    return SyncReturn(SyncReturn::Handled);
                });
            }
            if (none_ != nullptr) {
                none_->setToggleButton(true);
                hoverText(*none_, "None");
                connect(none_->onClick, [this](Control&) {
                    onNone.syncCall(*this);
                    return SyncReturn(SyncReturn::Handled);
                });
            }
            if (ToolbarButton* swap = iconButton("colorCardSwap", "icons/swap-colors.svg")) {
                hoverText(*swap, "Swap fill and stroke (X)");
                connect(swap->onClick, [this](Control&) {
                    onSwap.syncCall(*this);
                    return SyncReturn(SyncReturn::Handled);
                });
            }
            wirePaintRows();
            content_->themeChanged();
        }

        picker_ = new ColorPickerCard();
        picker_->setName("colorCardPicker");
        picker_->wheel().setName("colorCardWheel");
        addChild(picker_);
        connect(picker_->onSizeChanged, [this](View&, const Size&) {
            layoutCard();
            return SyncReturn(SyncReturn::Ignored);
        });
        showTabs();
    }

    void FillStrokeCard::wirePaintRows() {
        paintRow_ = content_->findView("colorCardPaintRow");
        barRow_ = content_->findView("colorCardBarRow");
        acrossRow_ = content_->findView("colorCardAcrossRow");
        const struct {
            const char* name;
            const char* icon;
            const char* hint;
        } kinds[] = {{"colorCardSolid", "icons/fill-solid.svg", "One colour"},
                     {"colorCardLinear", "icons/fill-linear.svg", "Linear gradient"},
                     {"colorCardRadial", "icons/fill-radial.svg", "Radial gradient"},
                     {"colorCardPoints", "icons/fill-points.svg", "Point gradient"},
                     {"colorCardConic", "icons/fill-conic.svg", "Conic gradient"}};
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            kinds_[i] = iconButton(kinds[i].name, kinds[i].icon);
            if (kinds_[i] != nullptr) {
                kinds_[i]->setToggleButton(true);
                hoverText(*kinds_[i], kinds[i].hint);
                connect(kinds_[i]->onClick, [this, i](Control&) {
                    onKindChosen.syncCall(*this, Gradient::Kind(int(i)));
                    return SyncReturn(SyncReturn::Handled);
                });
            }
        }
        reverse_ = iconButton("colorCardReverse", "icons/gradient-reverse.svg");
        if (reverse_ != nullptr) {
            hoverText(*reverse_, "Reverse the gradient");
            connect(reverse_->onClick, [this](Control&) {
                onReverse.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        saveGradient_ = iconButton("colorCardSaveGradient", "icons/graphic-style-new.svg");
        if (saveGradient_ != nullptr) {
            hoverText(*saveGradient_, "Save the gradient as a swatch");
            connect(saveGradient_->onClick, [this](Control&) {
                onSaveGradient.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        across_ = dynamic_cast<Toggle*>(content_->findView("colorCardAcross"));
        if (across_ != nullptr) {
            connect(across_->onClick, [this](Control&) {
                onAcross.syncCall(*this, across_->isChecked());
                return SyncReturn(SyncReturn::Handled);
            });
        }
        if (auto* host = dynamic_cast<SubView*>(content_->findView("colorCardBarHost"))) {
            bar_ = new GradientBar();
            bar_->setName("colorCardBar");
            host->addChild(bar_);
            connect(host->onSizeChanged, [this](View&, const Size& size) {
                bar_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
                return SyncReturn(SyncReturn::Ignored);
            });
            bar_->setBounds(Rect(0.0f, 0.0f, host->bounds().width(), host->bounds().height()));
        }
        for (View* row : {paintRow_, barRow_, acrossRow_}) {
            if (row != nullptr) {
                row->setVisible(false);
            }
        }
    }

    void FillStrokeCard::showPaint(const std::optional<Gradient>& paint, std::size_t stop, bool several, bool across) {
        if (paintRow_ == nullptr || barRow_ == nullptr || acrossRow_ == nullptr || bar_ == nullptr) {
            return;
        }
        const bool gradient = paint && paint->kind != Gradient::Kind::Solid;
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            if (kinds_[i] != nullptr) {
                kinds_[i]->setChecked(paint && std::size_t(paint->kind) == i);
            }
        }
        for (ToolbarButton* button : {reverse_, saveGradient_}) {
            if (button != nullptr) {
                button->setVisible(gradient);
            }
        }
        if (across_ != nullptr) {
            across_->setChecked(across);
        }
        const bool stops = gradient && paint->kind != Gradient::Kind::Function;
        if (reverse_ != nullptr) {
            reverse_->setVisible(stops);
        }
        if (stops) {
            bar_->setStops(paint->stops, paint->blend, paint->kind == Gradient::Kind::Points);
            if (!bar_->dragging()) {
                bar_->select(stop);
            }
        }
        const bool rows[] = {paint.has_value(), stops, stops && several && paint->kind != Gradient::Kind::Points};
        View* const views[] = {paintRow_, barRow_, acrossRow_};
        bool changed = false;
        for (std::size_t i = 0; i < 3; ++i) {
            if (views[i]->isVisible() != rows[i]) {
                views[i]->setVisible(rows[i]);
                changed = true;
            }
        }
        if (changed) {
            layoutCard();
            if (isOpen()) {
                open(Point(bounds().left(), bounds().top()));   // taller: kept inside the parent
            }
        }
    }

    float FillStrokeCard::contentHeight() const {
        float height = content_ != nullptr ? kHeadHeight : 0.0f;
        for (const View* row : {paintRow_, barRow_, acrossRow_}) {   // their bounds are only right after a layout
            if (row != nullptr && row->isVisible()) {
                height += row->desiredSize().height;
            }
        }
        return height;
    }

    ColorChipTab* FillStrokeCard::makeTab(const char* name, ColorChipTab::Part part) {
        auto* placeholder = dynamic_cast<SubView*>(content_->findView(name));
        if (placeholder == nullptr) {
            return nullptr;
        }
        auto* tab = new ColorChipTab(part);
        if (!takePlaceOf(*placeholder, *tab)) {
            tab->free();
            return nullptr;
        }
        return tab;
    }

    ToolbarButton* FillStrokeCard::iconButton(const char* name, const char* icon) {
        auto* found = dynamic_cast<ToolbarButton*>(content_->findView(name));
        if (found != nullptr) {
            found->setIcon(icon);
            found->setIconSize(18.0f);
        }
        return found;
    }

    void FillStrokeCard::hoverText(Control& control, const std::string& text) {
        connect(control.onMouseEntered, [this, text](View&, const Point&, std::uint32_t, std::uint32_t) {
            onHover.syncCall(*this, text);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(control.onMouseLeft, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            onHover.syncCall(*this, std::string());
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void FillStrokeCard::setChips(const ColorChip& fill, const ColorChip& stroke) {
        if (fillTab_ != nullptr) {
            fillTab_->setChip(fill);
        }
        if (strokeTab_ != nullptr) {
            strokeTab_->setChip(stroke);
        }
    }

    void FillStrokeCard::setTarget(Target target) {
        target_ = target;
        showTabs();
    }

    void FillStrokeCard::showTabs() {
        if (fillTab_ != nullptr) {
            fillTab_->setChecked(target_ == Target::Fill);
        }
        if (strokeTab_ != nullptr) {
            strokeTab_->setChecked(target_ == Target::Stroke);
        }
    }

    void FillStrokeCard::showColor(const std::optional<Color>& color) {
        if (color) {
            picker_->setColor(color->r, color->g, color->b, color->a, true);
        }
        if (none_ != nullptr) {
            none_->setChecked(!color);
        }
    }

    bool FillStrokeCard::showsNone() const {
        return none_ != nullptr && none_->isChecked();
    }

    void FillStrokeCard::layoutCard() {
        if (content_ != nullptr) {
            if (View* head = content_->findView("colorCardHead")) {
                head->setBounds(Rect(0.0f, 0.0f, kWidth, contentHeight()));
            }
            content_->setBounds(Rect(0.0f, 0.0f, kWidth, contentHeight()));
            content_->updateLayout();
        }
        const float top = contentHeight();
        picker_->setBounds(Rect(0.0f, top, kWidth, picker_->bounds().height()));
        setBounds(Rect(bounds().left(), bounds().top(), kWidth, top + picker_->bounds().height()));
        if (View* host = parent()) {
            host->style().markDirty();
        }
    }

    void FillStrokeCard::open(const Point& at) {
        setBounds(Rect(at.x, at.y, kWidth, bounds().height()));
        layoutCard();
        float x = at.x;
        float y = at.y;
        if (auto* host = dynamic_cast<SubView*>(parent())) {
            const Rect client = host->getClientBounds();
            x = std::clamp(x, 0.0f, std::max(0.0f, client.width() - kWidth));
            y = std::clamp(y, 0.0f, std::max(0.0f, client.height() - bounds().height()));
        }
        setBounds(Rect(x, y, kWidth, bounds().height()));
        setVisible(true);
    }

    void FillStrokeCard::close() {
        if (!isVisible()) {
            return;
        }
        setVisible(false);
        if (View* host = parent()) {
            host->style().markDirty();
        }
    }

    bool FillStrokeCard::contains(const Point& pt) const {
        return isVisible() && bounds().contains(pt);
    }

}
