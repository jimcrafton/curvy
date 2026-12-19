#include "curvy/ui/graph/graphcontroller.h"

#include "curvy/scripting/scriptconsole.h"
#include "curvy/ui/workspace/ringscontroller.h"

#include <jitnodes/graph/network.h>

#include <newui/automation.h>
#include <newui/bundle.h>
#include <newui/controls.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace curvy {

    using namespace newui;

    GraphController::GraphController(Frame& frame, CanvasView& canvas, SubView& overlay, SketchDocument& document, WorkspaceModel& model,
                                     PanelsController& panels, NodePanel& nodePanel)
        : frame_(frame), canvas_(canvas), document_(document), model_(model), panels_(panels),
          view_(dynamic_cast<GraphView*>(overlay.findView("graphNodes"))), overlay_(&overlay), nodePanel_(nodePanel) {
        buildOverlay();
        buildBrowser();
        buildPointTable();
        connectNodePanel();
    }

    void GraphController::buildBrowser() {
        browser_ = new NodeBrowserCard();
        view_->addChild(browser_);
        connect(browser_->onChosen, [this](NodeBrowserCard&, const std::string& type) {
            browser_->close();
            if (!addNode(type)) {
                view_->cancelAdd();
            }
            focus();
            return SyncReturn::Handled;
        });
        connect(browser_->onDropped, [this](NodeBrowserCard&, const std::string& type, const Point& at) {
            browser_->close();
            view_->beginAdd(view_->graphPointOf(at), view_->wireAt(at));
            if (!addNode(type)) {
                view_->cancelAdd();
            }
            focus();
            return SyncReturn::Handled;
        });
        connect(browser_->onDismissed, [this](NodeBrowserCard&) {
            view_->cancelAdd();
            focus();
            return SyncReturn::Handled;
        });
        connect(browser_->onModeChanged, [this](NodeBrowserCard&, NodeBrowserCard::Mode mode) {
            onBrowserViewChanged(*this, mode == NodeBrowserCard::Mode::tiles);
            return SyncReturn::Handled;
        });
        connect(browser_->onFavouritesChanged, [this](NodeBrowserCard&, const std::vector<std::string>& favourites) {
            onFavouritesChanged(*this, favourites);
            return SyncReturn::Handled;
        });
    }

    // Resources/graphView.newui (from docs/mockups/graphView.html) lies over the canvas, hidden until the Graph button or Tab shows it.
    SubView& GraphController::loadOverlay(CanvasView& canvas, SketchDocument& document) {
        View* loaded = Bundle::instance().loadView("graphView");
        auto* overlay = dynamic_cast<SubView*>(loaded);
        auto* view = overlay == nullptr ? nullptr : dynamic_cast<GraphView*>(overlay->findView("graphNodes"));
        if (view == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("GraphController: Resources/graphView.newui did not load, or has no GraphView named \"graphNodes\"");
        }
        overlay->setVisible(false);
        canvas.addChild(overlay);
        document.addView(view);
        return *overlay;
    }

    void GraphController::buildOverlay() {
        connect(canvas_.onSizeChanged, [this](View&, const Size&) {
            layoutOverlay();
            return SyncReturn::Handled;
        });

        connect(view_->onSelectionChanged, [this](GraphView&) {
            model_.say(view_->hint());
            crumbs_->show(view_->levelNames());
            onSelectionShown(*this);   // also how entering or leaving a subnet is told
            return SyncReturn::Handled;
        });
        connect(view_->onViewChanged, [this](GraphView&) {
            if (auto* zoom = dynamic_cast<Label*>(frame_.rootView().findView("graphZoom"))) {
                zoom->setText(std::to_string(int(std::lround(view_->zoom() * 100.0))) + "%");
            }
            return SyncReturn::Handled;
        });
        connect(view_->onCloseRequested, [this](GraphView&) {
            show(false);
            return SyncReturn::Handled;
        });
        connect(view_->onMessage, [this](GraphView&, const std::string& text) {
            model_.say(text);
            return SyncReturn::Handled;
        });
        connect(view_->onKeyFilter, [this](GraphView&, std::uint32_t mask, std::uint32_t vk) {
            return SyncReturn(filterKey(mask, vk) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(view_->onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            nodePanel_.closeColorPicker();
            if ((buttons & mbmRightButton) != 0) {
                onRingRequested(*this, view_->mapTo(canvas_, pt));
            }
            return SyncReturn::Handled;
        });
        connect(view_->onMouseMove, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            pointer_ = pt;
            onPointerMoved(*this, view_->mapTo(canvas_, pt), buttons, keys);
            return SyncReturn::Handled;
        });
        connect(view_->onMouseUp, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            onPointerReleased(*this, view_->mapTo(canvas_, pt), buttons, keys);
            return SyncReturn::Handled;
        });

        auto* crumbRow = dynamic_cast<SubView*>(overlay_->findView("graphCrumbs"));
        crumbs_ = new GraphCrumbs();
        if (crumbRow == nullptr || !crumbs_->takePlaceOf(*crumbRow)) {
            crumbs_->free();
            crumbs_ = nullptr;
            throw std::runtime_error("GraphController: graphView.newui has no graphCrumbs row holding a graphCrumb label");
        }
        connect(crumbs_->onNavigate, [this](GraphCrumbs&, std::size_t level) {
            view_->goToLevel(level);
            focus();
            return SyncReturn::Handled;
        });
        if (auto* fit = dynamic_cast<Button*>(overlay_->findView("graphFitButton"))) {
            connect(fit->onClick, [this](Control&) {
                view_->fit();
                focus();
                return SyncReturn::Handled;
            });
        }
    }

    void GraphController::buildPointTable() {
        pointFrame_ = createOwned<ToolFrame>();
        pointFrame_->setTitle("Data");
        pointFrame_->setBounds(Rect(0.0f, 0.0f, 660.0f, 500.0f));
        pointFrame_->setMinimumSize(Size(380.0f, 260.0f));
        pointFrame_->setActivatesOnClick(true);   // its filter field takes keystrokes
        if (frame_.frameHandle() == nullptr || !pointFrame_->initialize(frame_.frameHandle())) {
            throw std::runtime_error("GraphController: the data window could not be created (the main window does not exist yet)");
        }
#ifdef CURVY_GUI_AUTOMATION
        pointFrame_->rootView().setName("dataRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(pointFrame_->rootView());
#endif
        pointTable_ = new PointTable(document_);
        pointFrame_->rootView().addChild(pointTable_);
        connect(pointFrame_->rootView().onSizeChanged, [this](View&, const Size& size) {
            pointTable_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        connect(pointFrame_->onClosed, [this](ToolFrame&) {
            pointTable_->hide();
            return SyncReturn::Handled;
        });
        connect(pointTable_->onHidden, [this](PointTable&) {
            pointFrame_->hide();
            focus();
            return SyncReturn::Handled;
        });
    }

    void GraphController::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing && &component == pointFrame_) {
            pointTable_ = nullptr;   // it went with the window's views
            pointFrame_ = nullptr;
        }
        Controller::notification(component, operation);
    }

    // The panel's Python hooks are not the graph's: whoever runs the scripts connects those.
    void GraphController::connectNodePanel() {
        connect(nodePanel_.onCommand, [this](auto&&, const std::string& command) {
            run(command);
            if (shown()) {
                focus();
            }
            return SyncReturn::Handled;
        });
        connect(nodePanel_.onRefused, [this](auto&&, const std::string& message) {
            model_.say(message);
            return SyncReturn::Handled;
        });
        connect(nodePanel_.onCodeToggled, [this](auto&&, bool open) {
            panels_.setRightDockWidened(NodePanel::kCodeWidth, open);
            return SyncReturn::Handled;
        });
        connect(nodePanel_.onEdited, [this](auto&&...) {
            markViews();
            return SyncReturn::Handled;
        });
        if (auto* data = dynamic_cast<Button*>(nodePanel_.findView("graphDataButton"))) {
            connect(data->onClick, [this](Control&) {
                showPointTable();
                return SyncReturn::Handled;
            });
        }
    }

    void GraphController::registerShowCommand(CommandsController& commands) {
        CommandRegistry::Entry& graphToggle = commands.add(*this, "view.graph", "Show / hide the node graph", "View", [this] { toggle(); });
        graphToggle.bindings = {{"graph", vkTab, kmUndefined}};
        graphToggle.allowedWhileBusy = true;   // Tab in the graph worked during a task before it was a command
        graphToggle.checked = [this] { return shown(); };
    }

    void GraphController::registerNodeCommands(CommandsController& commands) {
        const auto graph = [this, &commands](const char* id, const char* title) {
            const std::string command = id;
            commands.add(*this, id, title, "Node graph", [this, command] { run(command); });
        };
        graph("graph.display", "Show the node on the canvas");
        graph("graph.bypass", "Bypass / enable the node");
        graph("graph.freeze", "Freeze / unfreeze the node");
        graph("graph.rename", "Rename the node");
        graph("graph.group", "Group the node");
        graph("graph.ungroup", "Ungroup the node");
        graph("graph.enter", "Enter the layer or group");
        graph("graph.exit", "Leave the current network");
        graph("graph.data", "Point table of the node");
    }

    void GraphController::loadNodeCatalogue(CommandsController& commands, MessageLog& log, const std::string& path) {
        const std::string file = path.empty() ? (executableDirectory() / "Resources" / "nodes.json5").u8string() : path;
        catalogue_.load(file);
        catalogue_.loadOverrides(commands.userFilePath("nodes.json5"));
        std::vector<NodeCatalogue::Problem> problems = catalogue_.problems();
        const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
        for (const NodeCatalogue::Problem& problem : catalogue_.check(registry.typeNames(), registry.assetNames())) {
            problems.push_back(problem);
        }
        for (const NodeCatalogue::Problem& problem : problems) {
            log.add(problem.warning ? Severity::warning : Severity::error, "nodes",
                    problem.where.empty() ? problem.message : problem.where + ": " + problem.message);
        }
    }

    void GraphController::registerAddNodeCommands(CommandsController& commands) {
        const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
        const std::vector<std::string> assets = registry.assetNames();
        std::vector<std::string> wanted;
        for (const std::string& type : registry.typeNames()) {
            if (!catalogue_.isHidden(type)) {
                wanted.push_back(type);
            }
        }
        for (const std::string& type : addNodeTypes_) {
            if (std::find(wanted.begin(), wanted.end(), type) == wanted.end()) {
                commands.registry().remove("node.add." + type);
            }
        }
        for (const std::string& type : wanted) {
            const std::string id = "node.add." + type;
            if (commands.registry().has(id)) {
                continue;
            }
            const bool asset = std::find(assets.begin(), assets.end(), type) != assets.end();
            CommandRegistry::Entry& entry =
                commands.add(*this, id, (asset ? "Add asset: " : "Add node: ") + catalogue_.labelOf(type), "Add node", [this, type] { addNode(type); });
            entry.enabled = [this] { return model_.documentOpen(); };
        }
        addNodeTypes_ = wanted;
    }

    bool GraphController::addNode(const std::string& type) {
        if (!model_.documentOpen()) {
            model_.say("Open or start a document first");
            return false;
        }
        if (!shown()) {
            show(true);
        }
        if (!view_->addNode(type).valid()) {
            return false;
        }
        markViews();
        onNodeAdded(*this, type);
        onGraphCommandDone(*this);
        return true;
    }

    void GraphController::registerBrowseCommands(CommandsController& commands) {
        const auto browse = [this, &commands](const std::string& id, const std::string& title, const std::string& category) {
            if (commands.registry().has(id)) {
                return;
            }
            CommandRegistry::Entry& entry = commands.add(*this, id, title, "Add node", [this, category] { onBrowseRequested(*this, std::string(), category); });
            entry.enabled = [this] { return model_.documentOpen(); };
        };
        browse("graph.browseNodes", "Browse the node types...", std::string());
        browse("graph.browseNodes.favourites", "Browse the node types: Favourites...", favouritesCategoryId);
        for (const NodeCategory& category : catalogue_.categories()) {
            browse("graph.browseNodes." + category.id, "Browse the node types: " + category.label + "...", category.id);
        }
    }

    void GraphController::browseNodes(const std::string& text, const std::string& category, const std::vector<std::string>& recent,
                                      const std::vector<std::string>& favourites, bool tiles) {
        if (!model_.documentOpen()) {
            model_.say("Open or start a document first");
            return;
        }
        if (!shown()) {
            show(true);
        }
        browser_->setMode(tiles ? NodeBrowserCard::Mode::tiles : NodeBrowserCard::Mode::list);
        browser_->open(catalogue_, recent, favourites, text, category);
        const Rect client = view_->getClientBounds();
        const Point at = pointer_.value_or(Point(client.width() * 0.5f, client.height() * 0.5f));
        browser_->moveTo(at.x - browser_->bounds().width() * 0.5f, at.y - 40.0f);
        model_.say("Add node: type to search, Enter adds, Esc closes");
    }

    void GraphController::layoutOverlay() {
        const Rect client = canvas_.getClientBounds();
        const Rect all(0.0f, 0.0f, client.width(), client.height());
        overlay_->setBounds(all);
        if (View* box = overlay_->findView("graphViewBox")) {
            box->setBounds(all);
        }
        overlay_->updateLayout();
    }

    void GraphController::show(bool show) {
        if (show && !model_.documentOpen()) {
            model_.say("Open or start a document first");
            return;
        }
        if (shown() == show) {
            return;
        }
        if (show) {
            panels_.ensureShown(DockSide::Right);   // before the layout, so the overlay is sized for the narrower canvas
            frame_.rootView().updateLayout();       // the dock changes the canvas size, which the overlay reads next
            layoutOverlay();
        }
        if (!show) {
            pointTable_->hide();
            if (browser_->isOpen()) {
                browser_->close();
                view_->cancelAdd();
            }
        }
        overlay_->setVisible(show);
        if (show) {
            focus();
            view_->onSelectionChanged.syncCall(*view_);
        } else {
            onFocusReleased(*this);
        }
        canvas_.style().markDirty();
        model_.say(show ? view_->hint() : "Canvas");
        if (show) {
            onShown(*this);
        }
    }

    void GraphController::focus() {
        if (browser_ != nullptr && browser_->isOpen()) {
            browser_->focusSearch();   // the open browser keeps the keyboard, also when a ring command hands it back to the graph
            return;
        }
        if (RootView* root = view_->rootView()) {
            root->setFocusedSubView(view_);
        }
    }

    void GraphController::markViews() {
        view_->style().markDirty();
        canvas_.style().markDirty();
    }

    bool GraphController::run(const std::string& command) {
        if (command.rfind("graph.", 0) != 0) {
            return false;
        }
        const NodeRef selected = view_->selected();
        try {
            if (command == "graph.exit") {
                if (!view_->exit()) {
                    model_.say("Already at the root");
                }
                return true;
            }
            if (!selected.valid() || !document_.hasNode(selected)) {
                model_.say("Select a node first");
                return true;
            }
            const std::string name = document_.node(selected).name();
            if (command == "graph.display") {
                document_.setNodeDisplayed(selected);
                model_.say("Showing " + name + " on the canvas");
            } else if (command == "graph.bypass") {
                const bool now = !document_.node(selected).bypassed();
                document_.setNodeBypassed(selected, now);
                model_.say(name + (now ? " bypassed" : " enabled"));
            } else if (command == "graph.freeze") {
                const bool now = !document_.node(selected).frozen();
                document_.setNodeFrozen(selected, now);
                model_.say(name + (now ? " frozen" : " unfrozen"));
            } else if (command == "graph.rename") {
                nodePanel_.focusName();
                model_.say("Type the new name and press Enter");
                return true;
            } else if (command == "graph.group") {
                const NodeRef group = document_.groupNode(selected);
                view_->select(NodeRef());
                view_->select(group);
                model_.say("Grouped " + name);
            } else if (command == "graph.ungroup") {
                const std::vector<NodeRef> out = document_.ungroup(selected);
                view_->select(NodeRef());
                if (!out.empty()) {
                    view_->select(out.front());
                }
                model_.say("Ungrouped " + name);
            } else if (command == "graph.enter") {
                if (!view_->enter(selected)) {
                    model_.say("Only a layer or group can be entered");
                }
                return true;
            } else if (command == "graph.data") {
                showPointTable();
                return true;
            } else {
                model_.say("(" + command + " is not wired yet)");
                return true;
            }
        } catch (const std::exception& error) {
            model_.say(error.what());
        }
        nodePanel_.show(view_->selected());
        onGraphCommandDone(*this);
        markViews();
        return true;
    }

    void GraphController::showPointTable() {
        if (!view_->selected().valid()) {
            model_.say("Select a node to see its data");
            return;
        }
        if (!pointFrame_->isVisible()) {
            const Rect screen = canvas_.localToScreen(canvas_.getClientBounds());
            const float w = pointFrame_->getBounds().width(), h = pointFrame_->getBounds().height();
            pointFrame_->moveTo(Rect(screen.left() + (screen.width() - w) * 0.5f, screen.top() + (screen.height() - h) * 0.5f, w, h));
        }
        pointTable_->show(view_->selected());
        pointFrame_->show();
        pointTable_->updateLayout();
    }

    bool GraphController::recentColorKey(std::uint32_t vk, bool shift) {
        if (shift || vk < vkNumber1 || vk > vkNumber8 || !nodePanel_.colorPickerOpen()) {
            return false;
        }
        const std::size_t index = vk - vkNumber1;
        if (nodePanel_.useRecentColor(index)) {
            markViews();
            model_.say("Recent colour " + std::to_string(index + 1));
        } else {
            model_.say("No recent colour " + std::to_string(index + 1));
        }
        return true;
    }

    // In order: an open ring; Space; the recent colours; the node ring's letters. Changing the order changes what a key does.
    bool GraphController::filterKey(std::uint32_t mask, std::uint32_t vk) {
        if ((mask & (kmAlt | kmCtrl)) != 0) {
            return false;
        }
        const bool shift = (mask & kmShift) != 0;
        bool ringTookIt = false;
        ringKey.syncCallFirst(*this, vk, shift, ringTookIt);
        if (ringTookIt) {
            return true;
        }
        if (vk == vkSpaceBar) {
            onSpacePressed(*this, mask);
            return true;
        }
        if (recentColorKey(vk, shift)) {
            return true;
        }
        const std::string key = RingsController::keyName(vk);
        if (!key.empty() && !shift) {
            std::string command;
            nodeKeyCommand.syncCallFirst(*this, key, command);
            if (!command.empty()) {
                run(command);
                return true;
            }
        }
        return false;
    }

}
