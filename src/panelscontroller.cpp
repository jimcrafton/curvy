#include "curvy/panelscontroller.h"

#include <newui/layout.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cctype>
#include <utility>

namespace curvy {

    using namespace newui;

    PanelsController::PanelsController(Frame& frame, Settings& settings, WorkspaceModel& model)
        : frame_(frame), settings_(settings), model_(model), docks_(frame, settings, [this]() {
              onSettingsChanged(*this);
              onVisibilityChanged(*this);   // the dock opened or closed (a menu, the View ring or a drag of its divider)
          }) {
        presentMenu = [this](const std::vector<PanelMenuEntry>& entries, const Point& screen) {
            PanelsMenu::popup(frame_.frameHandle(), entries, screen);
        };
    }

    void PanelsController::add(PanelSpec spec) {
        PanelInfo info;
        info.id = spec.id;
        info.title = spec.title;
        info.side = spec.side;
        info.collapsed = spec.collapsed;
        layout_.add(info);
        specs_.push_back(std::move(spec));
    }

    bool PanelsController::build() {
        auto* body = dynamic_cast<SubView*>(frame_.rootView().findView("rightAreaBody"));
        if (body == nullptr) {
            return false;
        }
        rightDock_ = new PanelDock(layout_, DockSide::Right);
        rightDock_->setLayoutParams(std::make_unique<FlexLayoutParams>(1.0f));
        body->addChild(rightDock_);
        floating_ = std::make_unique<FloatingPanels>(frame_.frameHandle(), layout_, [this](DockSide side) {
            return side == DockSide::Right ? rightDock_ : nullptr;
        });
        layout_.onChanged = [this]() {
            floating_->sync();   // panels leave and enter their frames first, then the dock stacks what it has
            rightDock_->sync();
        };
        for (const PanelSpec& spec : specs_) {
            rightDock_->addPanel(spec.create());
            if (spec.connect) {
                spec.connect();
            }
        }
        connect(rightDock_->onPanelMenu, [this](PanelDock&, Panel& panel, const Point& at) {
            showPanelMenu(panel, at);
            return SyncReturn::Handled;
        });
        return true;
    }

    void PanelsController::restore() {
        applySaved();
        onVisibilityChanged(*this);
        // Saving starts after the saved state is applied, so applying it does not write the half-built state back.
        layout_.onChanged = [this]() {
            floating_->sync();
            rightDock_->sync();
            onVisibilityChanged(*this);
            capture();
            onSettingsChanged(*this);
        };
        connect(rightDock_->onPanelResized, [this](PanelDock&, Panel&) {
            capture();
            onSettingsChanged(*this);
            return SyncReturn::Handled;
        });
    }

    void PanelsController::applySaved() {
        for (const Settings::PanelState& state : settings_.panels) {
            Panel* panel = rightDock_->panel(state.id);
            const PanelInfo* info = layout_.find(state.id);
            if (panel == nullptr || info == nullptr) {
                continue;
            }
            if (state.bodyHeight > 0.0f) {
                panel->restoreBodyHeight((std::max)(Panel::kMinBodyHeight, state.bodyHeight));
            }
            panel->setCollapsed(state.collapsed);
            layout_.setUserHidden(state.id, state.userHidden);
            if (state.floating && info->canTearOff) {
                layout_.tearOff(state.id, state.floatX, state.floatY);
            } else if (!state.userHidden) {
                layout_.move(state.id, DockLayout::kEnd);   // in the saved order, one after another
            }
        }
    }

    void PanelsController::capture() {
        if (rightDock_ == nullptr || floating_ == nullptr) {
            return;
        }
        std::vector<Settings::PanelState> states;
        for (const PanelInfo& info : layout_.panels()) {
            Settings::PanelState state;
            state.id = info.id;
            state.userHidden = info.userHidden;
            state.floating = info.floating;
            state.floatX = info.floatX;
            state.floatY = info.floatY;
            floating_->screenPosition(info.id, state.floatX, state.floatY);
            if (const Panel* panel = rightDock_->panel(info.id)) {
                state.collapsed = panel->collapsed();
                state.bodyHeight = panel->userResized() ? panel->bodyHeight() : 0.0f;   // a height the panel chose itself is not saved: its content decides
            }
            states.push_back(state);
        }
        settings_.panels = std::move(states);
    }

    void PanelsController::ensureShown(DockSide side) {
        if (docks_.collapsed(side)) {
            docks_.setCollapsed(side, false);
            onVisibilityChanged(*this);
        }
    }

    void PanelsController::toggle(DockSide side) {
        docks_.toggle(side);
        onVisibilityChanged(*this);
        std::string label = DockController::name(side);
        label[0] = char(std::toupper(static_cast<unsigned char>(label[0])));
        model_.say(label + " area " + (docks_.collapsed(side) ? "hidden" : "shown"));
    }

    void PanelsController::setRightDockWidened(float width, bool widened) {
        if (widened) {
            widthBeforeWidening_ = docks_.size(DockSide::Right);
            if (widthBeforeWidening_ < width) {
                docks_.setSize(DockSide::Right, width);
            }
        } else if (widthBeforeWidening_ > 0.0f) {
            docks_.setSize(DockSide::Right, widthBeforeWidening_);
            widthBeforeWidening_ = 0.0f;
        }
    }

    std::vector<PanelMenuEntry> PanelsController::panelsMenuEntries(bool dockShown) {
        return PanelsMenu::forPanels(
            layout_, dockShown,
            [this]() {
                if (docks_.collapsed(DockSide::Right)) {
                    toggle(DockSide::Right);
                }
            },
            [this]() { toggle(DockSide::Right); });
    }

    void PanelsController::showPanelsMenu(const Point& screen) {
        const bool shown = !docks_.collapsed(DockSide::Right);
        presentMenu(panelsMenuEntries(shown), screen);
    }

    void PanelsController::showPanelMenu(Panel& panel, const Point& screen) {
        const Point floatAt(screen.x - DockLayout::kTearOffDistance - 200.0f, screen.y);
        presentMenu(PanelsMenu::forPanel(layout_, panel, floatAt), screen);
    }

}
