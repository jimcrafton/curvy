#pragma once

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/graph/graphcrumbs.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/graph/nodebrowsercard.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/graph/pointtable.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/services/messagelog.h"
#include "curvy/services/nodecatalogue.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/frame.h>
#include <newui/toolframe.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The node graph over the canvas: the overlay with its view, breadcrumbs and data window, showing and hiding it, the keys and presses on
    // it, the graph.* commands and the Node panel. It knows nothing of the tools or the rings: what they take of the graph's input it asks
    // for through its delegates and callbacks. The CommandsController is built after it, as the commands need the graph view. Owned by the
    // root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class GraphController : public newui::Controller {
    public:
        // Loads Resources/graphView.newui (hidden) into the canvas, which owns it, and shows the document in its graph view. The workspace
        // does this before it makes the panels, which use the view's selection, and they come before this controller.
        static newui::SubView& loadOverlay(CanvasView& canvas, SketchDocument& document);
        // Takes the overlay loadOverlay() made and makes the data window, which needs the frame's window.
        GraphController(newui::Frame& frame, CanvasView& canvas, newui::SubView& overlay, SketchDocument& document, WorkspaceModel& model,
                        PanelsController& panels, NodePanel& nodePanel);

        // The command list keeps its order, so each block is registered by itself.
        void registerShowCommand(CommandsController& commands);    // view.graph
        void registerNodeCommands(CommandsController& commands);   // graph.*
        // GD-14: reads Resources/nodes.json5 (or `path`) and the user's nodes.json5 beside the settings; what it found wrong, and what the
        // catalogue asks of the registered types, goes to `log`.
        void loadNodeCatalogue(CommandsController& commands, MessageLog& log, const std::string& path = std::string());
        const NodeCatalogue& nodeCatalogue() const { return catalogue_; }
        // node.add.<type> for every registered type the catalogue does not hide, assets included. Run again when the installed assets
        // changed: it adds the new types' commands and removes those of types that are gone.
        void registerAddNodeCommands(CommandsController& commands);
        // Adds a node of `type` to the network the graph shows, at its add point (GraphView::addPoint), showing the graph first; fires
        // onNodeAdded. False when refused (the status line says why).
        bool addNode(const std::string& type);
        // GD-16: graph.browseNodes and graph.browseNodes.<category id> for each category of the catalogue (the browser opened on it), and
        // graph.browseNodes.favourites (GD-17).
        void registerBrowseCommands(CommandsController& commands);
        // Opens the node browser (showing the graph first) with `text` searched and `category` (an id, empty for All) picked, where the
        // pointer last was over the graph; an add the rings left pending (its point, a wire) is what a choice uses. `recent` fills its
        // Recent row, `favourites` are the starred types and `tiles` picks its view.
        void browseNodes(const std::string& text, const std::string& category, const std::vector<std::string>& recent,
                         const std::vector<std::string>& favourites, bool tiles);
        NodeBrowserCard& nodeBrowser() { return *browser_; }

        bool shown() const { return overlay_->isVisible(); }
        void show(bool show);
        void toggle() { show(!shown()); }
        void focus();
        // Runs a command of the node ring ("graph.bypass", ...) on the node selected in the graph view; false for any other command.
        bool run(const std::string& command);
        // The data window for the selected node.
        void showPointTable();

        // A key on the graph view; true when it was used.
        bool filterKey(std::uint32_t mask, std::uint32_t vk);
        // While the Node panel's colour card is open the number keys 1 to 8 apply the recent colours. The card lies over the canvas, so a
        // click in it leaves the keyboard with the canvas as often as with the graph view; both key filters ask.
        bool recentColorKey(std::uint32_t vk, bool shift);

        GraphView& view() { return *view_; }
        newui::SubView& overlay() { return *overlay_; }
        GraphCrumbs& crumbs() { return *crumbs_; }
        PointTable& pointTable() { return *pointTable_; }
        NodePanel& nodePanel() const { return nodePanel_; }

        // A key on the graph while a ring may be open; the answer is true when the ring took it. Nobody answers: no ring.
        newui::Delegate<GraphController, std::uint32_t, bool, bool&> ringKey;
        // The command a letter or digit on the graph runs (the node ring's slot with that key). Nobody answers: none.
        newui::Delegate<GraphController, const std::string&, std::string&> nodeKeyCommand;

        newui::Delegate<GraphController, std::uint32_t> onSpacePressed;   // with the key modifiers
        // A right press on the graph, in the canvas's pixels: the rings are asked for there.
        newui::Delegate<GraphController, const newui::Point&> onRingRequested;
        newui::Delegate<GraphController, const newui::Point&, std::uint32_t, std::uint32_t> onPointerMoved;
        newui::Delegate<GraphController, const newui::Point&, std::uint32_t, std::uint32_t> onPointerReleased;
        // The selection or the network shown changed, and the status line and breadcrumbs say so.
        newui::Delegate<GraphController> onSelectionShown;
        // A graph command changed the graph: whatever shows the selected node's values reads them again.
        newui::Delegate<GraphController> onGraphCommandDone;
        // The graph was hidden: the keyboard goes back to the canvas.
        newui::Delegate<GraphController> onFocusReleased;
        // The graph view came up over the canvas.
        newui::Delegate<GraphController> onShown;
        // A node of this type was added by hand (addNode): the recent list takes it.
        newui::Delegate<GraphController, const std::string&> onNodeAdded;
        // The node browser was asked for by a command (graph.browseNodes...): the owner opens it with the recent types and the view kept
        // in the settings (browseNodes).
        newui::Delegate<GraphController, const std::string&, const std::string&> onBrowseRequested;
        // The node browser's view was switched: true for tiles.
        newui::Delegate<GraphController, bool> onBrowserViewChanged;
        // A type was starred or unstarred in the node browser: the starred types, in order.
        newui::Delegate<GraphController, const std::vector<std::string>&> onFavouritesChanged;

    protected:
        // The data window frees itself once its window is gone (the main window took it down); its table goes with it.
        void notification(newui::Component& component, Operation operation) override;

    private:
        void buildOverlay();
        void buildBrowser();
        void buildPointTable();
        void layoutOverlay();
        void connectNodePanel();
        void markViews();

        newui::Frame& frame_;
        CanvasView& canvas_;
        SketchDocument& document_;
        WorkspaceModel& model_;
        PanelsController& panels_;
        GraphView* view_ = nullptr;            // in the overlay
        newui::SubView* overlay_ = nullptr;    // owned by the canvas
        GraphCrumbs* crumbs_ = nullptr;        // in the overlay, which owns it
        newui::ToolFrame* pointFrame_ = nullptr;   // owned by this
        PointTable* pointTable_ = nullptr;         // the data window's root view owns it
        NodePanel& nodePanel_;   // owned by the root view, made before this
        NodeBrowserCard* browser_ = nullptr;   // owned by the graph view
        std::optional<newui::Point> pointer_;  // where the pointer last was over the graph view (its coordinates)
        NodeCatalogue catalogue_;
        std::vector<std::string> addNodeTypes_;   // the types with a node.add.<type> command registered by this
    };

}
