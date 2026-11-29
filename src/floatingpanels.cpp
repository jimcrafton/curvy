#include "curvy/floatingpanels.h"

#include <stdexcept>

namespace curvy {

    using namespace newui;

    FloatingPanels::FloatingPanels(HWND owner, DockLayout& layout, std::function<PanelDock*(DockSide)> dockFor)
        : ownerWindow_(owner), layout_(layout), dockFor_(std::move(dockFor)) {}

    ToolFrame* FloatingPanels::frame(const std::string& id) const {
        const auto found = entries_.find(id);
        return found == entries_.end() ? nullptr : found->second.frame;
    }

    void FloatingPanels::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing) {
            for (auto& [id, entry] : entries_) {
                if (entry.frame == &component) {
                    entry.frame = nullptr;
                }
            }
        }
        Component::notification(component, operation);
    }

    bool FloatingPanels::showing(const std::string& id) const {
        const ToolFrame* f = frame(id);
        return f != nullptr && f->isVisible();
    }

    bool FloatingPanels::screenPosition(const std::string& id, float& x, float& y) const {
        const ToolFrame* f = frame(id);
        RECT rect = {};
        if (f == nullptr || !f->isVisible() || f->frameHandle() == nullptr || !::GetWindowRect(f->frameHandle(), &rect)) {
            return false;
        }
        x = float(rect.left);
        y = float(rect.top);
        return true;
    }

    Panel* FloatingPanels::panelOf(const std::string& id) const {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor_(info->side);
        return dock == nullptr ? nullptr : dock->panel(id);
    }

    FloatingPanels::Entry& FloatingPanels::ensure(const PanelInfo& info, Panel& panel) {
        Entry& entry = entries_[info.id];
        if (entry.frame != nullptr) {
            return entry;
        }
        entry.frame = createOwned<PanelFrame>();
        PanelFrame& frame = *entry.frame;
        frame.setTitle(info.title);
        frame.setBounds(Rect(info.floatX, info.floatY, kWidth, panel.desiredHeight() + kFrameChrome));
        frame.setMinimumSize(Size(200.0f, 60.0f));
        if (ownerWindow_ == nullptr || !frame.initialize(ownerWindow_)) {
            frame.free();
            entries_.erase(info.id);
            throw std::runtime_error("FloatingPanels: the window for \"" + info.id + "\" could not be created");
        }
        const std::string id = info.id;
        frame.rootView().onSizeChanged += [this, id](View&, const Size& size) {
            if (Panel* panel = panelOf(id)) {
                panel->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            }
            return SyncReturn::Handled;
        };
        frame.onClosed += [this, id](ToolFrame&) {
            layout_.dock(id);
            return SyncReturn::Handled;
        };
        frame.onMoving += [this, id](PanelFrame&, const Point& at) {
            hover(id, at);
            return SyncReturn::Handled;
        };
        frame.onMoveEnded += [this, id](PanelFrame&, const Point& at) {
            drop(id, at);
            return SyncReturn::Handled;
        };
        return entry;
    }

    void FloatingPanels::hover(const std::string& id, const Point& screen) {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor_(info->side);
        Panel* panel = dock == nullptr ? nullptr : dock->panel(id);
        if (panel != nullptr && entries_.count(id) != 0) {
            dock->showDropTarget(*panel, screen);
        }
    }

    void FloatingPanels::drop(const std::string& id, const Point& screen) {
        const PanelInfo* info = layout_.find(id);
        PanelDock* dock = info == nullptr ? nullptr : dockFor_(info->side);
        Panel* panel = dock == nullptr ? nullptr : dock->panel(id);
        if (panel == nullptr || entries_.count(id) == 0) {
            return;
        }
        dock->hideDropTarget();
        if (info->floating && dock->containsScreen(screen)) {
            layout_.dock(id, dock->dropIndexAt(*panel, screen));
        }
    }

    void FloatingPanels::sync() {
        for (const PanelInfo& info : layout_.panels()) {
            PanelDock* dock = dockFor_(info.side);
            if (dock == nullptr) {
                continue;
            }
            const bool floats = info.floating && layout_.shown(info.id);
            const auto existing = entries_.find(info.id);
            Panel* panel = dock->panel(info.id);
            if (!floats) {
                if (existing == entries_.end()) {
                    continue;
                }
                // Null once the frame freed itself; the panel it held is left without a parent.
                PanelFrame* frame = existing->second.frame;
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
                if (existing == entries_.end()) {
                    throw std::runtime_error("FloatingPanels: the dock has no panel \"" + info.id + "\"");
                }
                continue;   // the panel has been destroyed
            }
            Entry& entry = ensure(info, *panel);
            if (panel->parent() != &entry.frame->rootView()) {
                panel->setParent(&entry.frame->rootView());
                panel->setMovable(false);   // the window's caption moves it
                panel->setCollapsible(false);
                panel->setResizable(false);   // the window's edge sizes it
                entry.frame->moveTo(Rect(info.floatX, info.floatY, kWidth, panel->desiredHeight() + kFrameChrome));
                const Size size = entry.frame->rootView().bounds().size();
                panel->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            }
            panel->setVisible(true);
            if (!entry.frame->isVisible()) {
                entry.frame->show();
            }
        }
    }

}
