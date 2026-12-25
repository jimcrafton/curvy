#include "curvy/ui/workspace/panelscontroller.h"

#include <newui/layout.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    PanelsController::PanelsController(Frame& frame, Settings& settings, WorkspaceModel& model)
        : frame_(frame), settings_(settings), model_(model) {
        for (int i = 0; i < Settings::dockCount; ++i) {
            const std::string prefix = Settings::dockName(i);
            dockParts_[i].splitter = dynamic_cast<Splitter*>(frame.rootView().findView(prefix + "Splitter"));
            dockParts_[i].area = dynamic_cast<SubView*>(frame.rootView().findView(prefix + "Area"));
            settings_.docks[i].size = std::max(settings_.docks[i].size, Settings::minDockSize);
            bindDock(DockSide(i));
            applyDock(DockSide(i));
        }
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
        connect(layout_.onChanged, [this](DockLayout&) {
            syncFloating();   // panels leave and enter their frames first, then the dock stacks what it has
            rightDock_->sync();
            if (restored_) {
                onVisibilityChanged(*this);
                capture();
                onSettingsChanged(*this);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        for (const PanelSpec& spec : specs_) {
            rightDock_->addPanel(spec.panel);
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
        restored_ = true;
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
        // The panels added to the table since the layout was saved go after the saved ones.
        const auto lastSaved = std::find_if(specs_.rbegin(), specs_.rend(), [this](const PanelSpec& spec) {
            return std::any_of(settings_.panels.begin(), settings_.panels.end(), [&spec](const Settings::PanelState& state) { return state.id == spec.id; });
        });
        if (lastSaved == specs_.rend()) {
            return;
        }
        for (auto spec = lastSaved.base(); spec != specs_.end(); ++spec) {
            if (layout_.find(spec->id)->canTearOff) {
                layout_.move(spec->id, DockLayout::kEnd);
            }
        }
    }

    void PanelsController::capture() {
        if (rightDock_ == nullptr) {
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
            floatingPosition(info.id, state.floatX, state.floatY);
            if (const Panel* panel = rightDock_->panel(info.id)) {
                state.collapsed = panel->collapsed();
                state.bodyHeight = panel->userResized() ? panel->bodyHeight() : 0.0f;   // a height the panel chose itself is not saved: its content decides
            }
            states.push_back(state);
        }
        settings_.panels = std::move(states);
    }

    void PanelsController::docksChanged() {
        onSettingsChanged(*this);
        onVisibilityChanged(*this);   // the dock opened or closed (a menu, the View ring or a drag of its divider)
    }

    void PanelsController::bindDock(DockSide side) {
        Splitter* splitter = dockParts_[int(side)].splitter;
        if (splitter == nullptr) {
            return;
        }
        connect(splitter->onMouseDblClick, [this, side](View&, const Point&, std::uint32_t, std::uint32_t) {
            setDockCollapsed(side, !dockCollapsed(side));
            return SyncReturn(SyncReturn::Handled);
        });
        connect(splitter->onMouseMove, [this, side](View&, const Point&, std::uint32_t, std::uint32_t) {
            guardDockDrag(side);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(splitter->onMouseUp, [this, side](View&, const Point&, std::uint32_t, std::uint32_t) {
            dockDragged(side);
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void PanelsController::applyDock(DockSide side) {
        const DockPart& part = dockParts_[int(side)];
        const Settings::DockArea& state = settings_.docks[int(side)];
        if (part.splitter != nullptr) {
            // The minimum keeps a dragged divider off the window edge and the canvas from being squeezed out; a hidden area is the one case below it.
            const float least = part.fixedSize > 0.0f ? (std::min)(part.fixedSize, Settings::minDockSize) : Settings::minDockSize;
            part.splitter->setMinPaneSize(state.collapsed ? 0.0f : least);
            part.splitter->setSplitPosition(state.collapsed ? 0.0f : dockSize(side));
            part.splitter->setResizable(part.fixedSize <= 0.0f);
        }
        if (part.area != nullptr) {
            part.area->setVisible(!state.collapsed);
        }
    }

    void PanelsController::refreshDocks() {
        for (int i = 0; i < Settings::dockCount; ++i) {
            settings_.docks[i].size = std::max(settings_.docks[i].size, Settings::minDockSize);
            applyDock(DockSide(i));
        }
    }

    void PanelsController::setDockCollapsed(DockSide side, bool collapsed) {
        Settings::DockArea& state = settings_.docks[int(side)];
        if (state.collapsed == collapsed) {
            return;
        }
        state.collapsed = collapsed;
        applyDock(side);
        docksChanged();
    }

    float PanelsController::dockSize(DockSide side) const {
        const float fixed = dockParts_[int(side)].fixedSize;
        return fixed > 0.0f ? fixed : settings_.docks[int(side)].size;
    }

    void PanelsController::setDockFixedSize(DockSide side, float size) {
        dockParts_[int(side)].fixedSize = (std::max)(size, 0.0f);
        applyDock(side);
    }

    void PanelsController::setDockSize(DockSide side, float size) {
        Settings::DockArea& state = settings_.docks[int(side)];
        state.size = std::max(size, Settings::minDockSize);
        state.collapsed = false;
        applyDock(side);
        docksChanged();
    }

    // A drag step that would leave the area smaller than the minimum (or negative), or the canvas side too small, is ignored: the divider
    // stays where it last was valid.
    void PanelsController::guardDockDrag(DockSide side) {
        Settings::DockArea& state = settings_.docks[int(side)];
        Splitter* splitter = dockParts_[int(side)].splitter;
        if (splitter == nullptr || dockParts_[int(side)].fixedSize > 0.0f) {
            return;
        }
        if (state.collapsed) {   // dragging a hidden area's splitter opens it
            if (splitter->splitPosition() > 1.0f) {
                state.collapsed = false;
                state.size = std::max(splitter->splitPosition(), Settings::minDockSize);
                applyDock(side);
                docksChanged();
            }
            return;
        }
        const Size client = splitter->getClientBounds().size();
        const float extent = (splitter->orientation() == Orientation::Horizontal) ? client.width : client.height;
        const float position = splitter->splitPosition();
        const float most = extent - splitter->dividerThickness() - Settings::minDockSize;
        const bool valid = std::isfinite(position) && position >= Settings::minDockSize && position <= std::max(most, Settings::minDockSize);
        if (valid) {
            state.size = position;
        } else {
            splitter->setSplitPosition(state.size);
        }
    }

    // The user moved the divider: whatever the splitter now says is the area's size.
    void PanelsController::dockDragged(DockSide side) {
        Settings::DockArea& state = settings_.docks[int(side)];
        Splitter* splitter = dockParts_[int(side)].splitter;
        if (splitter == nullptr || state.collapsed || dockParts_[int(side)].fixedSize > 0.0f) {
            return;
        }
        state.size = std::max(splitter->splitPosition(), Settings::minDockSize);
        docksChanged();
    }

    void PanelsController::ensureShown(DockSide side) {
        setDockCollapsed(side, false);
    }

    void PanelsController::toggle(DockSide side) {
        setDockCollapsed(side, !dockCollapsed(side));
        std::string label = Settings::dockName(int(side));
        label[0] = char(std::toupper(static_cast<unsigned char>(label[0])));
        model_.say(label + " area " + (dockCollapsed(side) ? "hidden" : "shown"));
    }

    void PanelsController::setRightDockWidened(float width, bool widened) {
        if (widened) {
            widthBeforeWidening_ = dockSize(DockSide::Right);
            if (widthBeforeWidening_ < width) {
                setDockSize(DockSide::Right, width);
            }
        } else if (widthBeforeWidening_ > 0.0f) {
            setDockSize(DockSide::Right, widthBeforeWidening_);
            widthBeforeWidening_ = 0.0f;
        }
    }

    ToolFrame* PanelsController::floatingFrame(const std::string& id) const {
        const auto found = floatingFrames_.find(id);
        return found == floatingFrames_.end() ? nullptr : found->second;
    }

    void PanelsController::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing) {
            for (auto& [id, frame] : floatingFrames_) {
                if (frame == &component) {
                    frame = nullptr;
                }
            }
        }
        Controller::notification(component, operation);
    }

    bool PanelsController::floatingShowing(const std::string& id) const {
        const ToolFrame* f = floatingFrame(id);
        return f != nullptr && f->isVisible();
    }

    bool PanelsController::floatingPosition(const std::string& id, float& x, float& y) const {
        const ToolFrame* f = floatingFrame(id);
        if (f == nullptr || !f->isVisible()) {
            return false;
        }
        const Rect rect = f->windowRect();
        if (rect.empty()) {
            return false;
        }
        x = rect.left();
        y = rect.top();
        return true;
    }

    Panel* PanelsController::panelOf(const std::string& id) const {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor(info->side);
        return dock == nullptr ? nullptr : dock->panel(id);
    }

    PanelFrame& PanelsController::ensureFloatingFrame(const PanelInfo& info, Panel& panel) {
        PanelFrame*& slot = floatingFrames_[info.id];
        if (slot != nullptr) {
            return *slot;
        }
        PanelFrame& frame = *createOwned<PanelFrame>();
        frame.setTitle(info.title);
        frame.setBounds(Rect(info.floatX, info.floatY, kFloatWidth, panel.desiredHeight() + kFrameChrome));
        frame.setMinimumSize(Size(200.0f, 60.0f));
        if (frame_.frameHandle() == nullptr || !frame.initialize(frame_.frameHandle())) {
            frame.free();
            floatingFrames_.erase(info.id);
            throw std::runtime_error("PanelsController: the window for \"" + info.id + "\" could not be created");
        }
        slot = &frame;
        const std::string id = info.id;
        connect(frame.rootView().onSizeChanged, [this, id](View&, const Size& size) {
            if (Panel* panel = panelOf(id)) {
                panel->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            }
            return SyncReturn::Handled;
        });
        connect(frame.onClosed, [this, id](ToolFrame&) {
            layout_.dock(id);
            return SyncReturn::Handled;
        });
        connect(frame.onMoving, [this, id](PanelFrame&, const Point& at) {
            hoverFloating(id, at);
            return SyncReturn::Handled;
        });
        connect(frame.onMoveEnded, [this, id](PanelFrame&, const Point& at) {
            dropFloating(id, at);
            return SyncReturn::Handled;
        });
        return frame;
    }

    void PanelsController::hoverFloating(const std::string& id, const Point& screen) {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor(info->side);
        Panel* panel = dock == nullptr ? nullptr : dock->panel(id);
        if (panel != nullptr && floatingFrames_.count(id) != 0) {
            dock->showDropTarget(*panel, screen);
        }
    }

    void PanelsController::dropFloating(const std::string& id, const Point& screen) {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor(info->side);
        Panel* panel = dock == nullptr ? nullptr : dock->panel(id);
        if (panel == nullptr || floatingFrames_.count(id) == 0) {
            return;
        }
        dock->hideDropTarget();
        if (info->floating && dock->containsScreen(screen)) {
            layout_.dock(id, dock->dropIndexAt(*panel, screen));
        }
    }

    void PanelsController::syncFloating() {
        for (const PanelInfo& info : layout_.panels()) {
            PanelDock* dock = dockFor(info.side);
            if (dock == nullptr) {
                continue;
            }
            const bool floats = info.floating && layout_.shown(info.id);
            const auto existing = floatingFrames_.find(info.id);
            Panel* panel = dock->panel(info.id);
            if (!floats) {
                if (existing == floatingFrames_.end()) {
                    continue;
                }
                // Null once the frame freed itself; the panel it held is left without a parent.
                PanelFrame* frame = existing->second;
                if (panel != nullptr && panel->parent() != dock && !info.floating) {
                    panel->setParent(dock);
                    panel->setMovable(true);
                    panel->setCollapsible(true);
                    panel->setResizable(true);
                }
                if (frame != nullptr) {   // floating but put away, the panel waits in it
                    frame->hide();
                }
                continue;
            }
            if (panel == nullptr) {
                if (existing == floatingFrames_.end()) {
                    throw std::runtime_error("PanelsController: the dock has no panel \"" + info.id + "\"");
                }
                continue;   // the panel has been destroyed
            }
            PanelFrame& frame = ensureFloatingFrame(info, *panel);
            if (panel->parent() != &frame.rootView()) {
                panel->setParent(&frame.rootView());
                panel->setMovable(false);   // the window's caption moves it
                panel->setCollapsible(false);
                panel->setResizable(false);   // the window's edge sizes it
                frame.moveTo(Rect(info.floatX, info.floatY, kFloatWidth, panel->desiredHeight() + kFrameChrome));
                const Size size = frame.rootView().bounds().size();
                panel->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            }
            panel->setVisible(true);
            if (!frame.isVisible()) {
                frame.show();
            }
        }
    }

    bool PanelsController::panelShown(const std::string& id) const {
        const PanelInfo* info = layout_.find(id);
        return info != nullptr && !info->userHidden;
    }

    void PanelsController::togglePanel(const std::string& id) {
        const PanelInfo* info = layout_.find(id);
        if (info == nullptr) {
            return;
        }
        const bool show = info->userHidden;
        layout_.setUserHidden(id, !show);
        const PanelInfo* now = layout_.find(id);
        if (show && now != nullptr && !now->floating && dockCollapsed(DockSide::Right)) {
            toggle(DockSide::Right);
        }
        if (show) {
            for (const PanelSpec& spec : specs_) {
                if (spec.id == id && spec.panel != nullptr) {
                    spec.panel->setCollapsed(false);
                }
            }
            scrollToPanel(id);
        }
    }

    void PanelsController::scrollToPanel(const std::string& id) {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr || info->floating ? nullptr : dockFor(info->side);
        if (dock != nullptr) {
            frame_.rootView().updateLayout();
            dock->scrollToPanel(id);
        }
    }

    void PanelsController::resetLayout() {
        for (const PanelSpec& spec : specs_) {
            const PanelInfo* info = layout_.find(spec.id);
            if (info == nullptr) {
                continue;
            }
            if (info->floating) {
                layout_.dock(spec.id);
            }
            layout_.setUserHidden(spec.id, false);
            if (layout_.find(spec.id)->canTearOff) {
                layout_.move(spec.id, DockLayout::kEnd);   // one after another, in the table's order
            }
            if (spec.panel != nullptr) {
                spec.panel->setCollapsed(spec.collapsed);
            }
        }
        ensureShown(DockSide::Right);
    }

    std::vector<PanelMenuEntry> PanelsController::panelMenuEntries(Panel& panel, const Point& floatAt) {
        std::vector<PanelMenuEntry> entries;
        const PanelInfo* info = layout_.find(panel.id());
        if (info == nullptr) {
            return entries;
        }
        if (panel.collapsible()) {
            PanelMenuEntry collapse;
            collapse.text = panel.collapsed() ? "Expand" : "Collapse";
            collapse.run = [&panel]() { panel.toggleCollapsed(); };
            entries.push_back(collapse);
        }
        if (info->canTearOff) {
            PanelMenuEntry place;
            if (info->floating) {
                place.text = "Dock";
                place.run = [this, id = panel.id()]() { layout_.dock(id); };
            } else {
                place.text = "Float";
                place.run = [this, id = panel.id(), floatAt]() { layout_.tearOff(id, floatAt.x, floatAt.y); };
            }
            entries.push_back(place);
        }
        PanelMenuEntry hide;
        hide.text = "Hide";
        hide.run = [this, id = panel.id()]() { layout_.setUserHidden(id, true); };
        entries.push_back(hide);
        return entries;
    }

    void PanelsController::presentMenu(const std::vector<PanelMenuEntry>& entries, const Point& screen) {
        if (!onPresentMenu.syncCallFirst(*this, entries, screen).handled()) {
            popupMenu(frame_, entries, screen);
        }
    }

    void PanelsController::showPanelMenu(Panel& panel, const Point& screen) {
        const Point floatAt(screen.x - DockLayout::kTearOffDistance - 200.0f, screen.y);
        presentMenu(panelMenuEntries(panel, floatAt), screen);
    }

}
