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
            content_->themeChanged();
        }

        picker_ = new ColorPickerCard();
        picker_->setName("colorCardPicker");
        picker_->wheel().setName("colorCardWheel");
        addChild(picker_);
        connect(picker_->swatchStrip().onHeightChanged, [this](SwatchStrip&) {
            layoutCard();
            return SyncReturn::Handled;
        });
        showTabs();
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
            content_->setBounds(Rect(0.0f, 0.0f, kWidth, kHeadHeight));
        }
        const float top = content_ != nullptr ? kHeadHeight : 0.0f;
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
