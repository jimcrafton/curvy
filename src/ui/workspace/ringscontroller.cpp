#include "curvy/ui/workspace/ringscontroller.h"

#include "curvy/base/units.h"
#include "curvy/scripting/scriptconsole.h"

#include <jitnodes/graph/network.h>
#include <newui/automation.h>
#include <newui/dialogs.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    RingsController::RingsController(WorkspaceContext& context, GraphView& graph, PanelsController& panels, CommandsController& commands,
                                     CanvasInputController& input)
        : context_(context), graph_(graph), panels_(panels), commands_(commands), input_(input), menu_(createOwned<RadialMenu>()) {
        connect(menu_->isEnabled, [this](RadialMenu&, const std::string& command, bool& enabled) {
            enabled = context_.commands.enabled(command);
            return SyncReturn::Handled;
        });
        connect(menu_->onRefused, [this](RadialMenu&, const std::string& command) {
            if (const std::string refusal = context_.commands.refusal(command); !refusal.empty()) {
                context_.model.setRing(menu_->ring().title + " - " + refusal);   // the hint names the ring while one is open
            }
            return SyncReturn::Handled;
        });
        connect(commands_.ringOpen, [this](CommandsController&, bool& open) {
            open = menu_->isOpen();
            return SyncReturn::Handled;
        });
        connect(input_.ringOpen, [this](CanvasInputController&, bool& open) {
            open = menu_->isOpen();
            return SyncReturn::Handled;
        });
        connect(input_.ringAnchor, [this](CanvasInputController&, Point& anchor) {
            anchor = menu_->optionAnchor();
            return SyncReturn::Handled;
        });
        connect(input_.onRingRequested, [this](CanvasInputController&, bool byPress) {
            openRing(byPress);
            return SyncReturn::Handled;
        });
        connect(menu_->onCancelled, [this](RadialMenu&) {
            graph_.cancelAdd();
            return SyncReturn::Handled;
        });
        connect(graph_.onWireDropped, [this](GraphView&, const Point& at, jitnodes::NodeId from) {
            if (!rings_.ringFor("graphEmpty")) {
                return SyncReturn::Ignored;
            }
            GraphWiring wiring;
            wiring.from = from;
            graph_.beginAdd(graph_.graphPointOf(at), wiring);
            const Point canvasPoint = graph_.mapTo(context_.canvas, at);
            input_.setPointer(canvasPoint);
            showContext("graphEmpty", canvasPoint, false);
            return SyncReturn::Handled;
        });
        connect(input_.onRulerMenuRequested, [this](CanvasInputController&, const Point& at) {
            showRulerMenu(at);
            return SyncReturn::Handled;
        });
        connect(input_.onPointerMoved, [this](CanvasInputController&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            if (menu_->isOpen()) {
                menu_->onMouseMove(*menu_, pt, buttons, keys);
            }
            return SyncReturn::Handled;
        });
        connect(input_.onPointerReleased, [this](CanvasInputController&, const Point& pt, std::uint32_t buttons, std::uint32_t keys) {
            if (menu_->isOpen()) {
                menu_->onMouseUp(*menu_, pt, buttons, keys);
            }
            return SyncReturn::Handled;
        });
        setScriptRingsHost(this);
    }

    void RingsController::beforeDestruction() {
        clearScriptRingsHost(this);
    }

    void RingsController::loadRings(const std::string& path) {
        const std::string file = path.empty() ? (executableDirectory() / "Resources" / "rings.json5").u8string() : path;
        rings_.load(file);
        rings_.loadOverrides(commands_.userFilePath("rings.json5"));
        for (const RingSet::Problem& problem : rings_.problems()) {
            context_.log.add(problem.warning ? Severity::warning : Severity::error, "rings",
                             problem.ring.empty() ? problem.message : problem.ring + ": " + problem.message);
        }
    }

    void RingsController::registerRingCommands() {
        for (const RadialRing& ring : rings_.rings()) {
            if (!context_.commands.has(ring.id)) {
                commands_.add(*this, ring.id, "Ring: " + ring.id.substr(5), "Rings", [this, id = ring.id] { openRingById(id); }).allowedWhileBusy = true;
            }
        }
        if (!context_.commands.has("rings.reload")) {
            commands_.add(*this, "rings.reload", "Read the ring menus again", "Rings", [this] {
                loadRings();
                defineRingCommands();
                checkRings();
                context_.model.say("Rings read again");
            });
        }
        if (!context_.commands.has("graph.addAfter")) {
            CommandRegistry::Entry& addAfter = commands_.add(*this, "graph.addAfter", "Add a node after the selected one", "Node graph", [this] { openAddAfter(); });
            addAfter.enabled = [this] { return context_.model.documentOpen(); };
        }
        if (!context_.commands.has("rings.designer")) {
            commands_.add(*this, "rings.designer", "Design the ring menus", "Rings", [this] { openDesigner(); });
        }
        const auto choose = [this](bool save, std::string& path) {
            FileDialogOptions options;
            options.title = save ? "Export ring file" : "Import ring file";
            options.defaultFileName = "rings.json5";
            options.defaultExtension = "json5";
            options.filters.push_back({"Ring files", "*.json5"});
            options.filters.push_back({"All Files", "*.*"});
            const NativeWindowHandle owner = context_.frame.frameHandle();
            return (save ? Dialog::showSaveFile(owner, options, path) : Dialog::showOpenFile(owner, options, path)) && !path.empty();
        };
        if (!context_.commands.has("rings.import")) {
            commands_.add(*this, "rings.import", "Import a ring file...", "Rings", [this, choose] {
                std::string path;
                if (!choose(false, path)) {
                    return;
                }
                const std::string why = rings_.importOverrides(path);
                if (!why.empty()) {
                    context_.log.add(Severity::error, "rings", why);
                    context_.model.say("Ring file not imported");
                    return;
                }
                for (const RingSet::Problem& problem : rings_.problems()) {
                    if (problem.message.rfind("your ring file", 0) == 0) {
                        context_.log.add(Severity::warning, "rings", problem.message);
                    }
                }
                ringsChanged();
                checkRings();
                context_.model.say("Ring file imported");
            });
        }
        if (!context_.commands.has("rings.export")) {
            commands_.add(*this, "rings.export", "Export your ring changes to a file...", "Rings", [this, choose] {
                std::string path;
                if (!choose(true, path)) {
                    return;
                }
                const std::string why = rings_.exportOverrides(path);
                if (!why.empty()) {
                    context_.log.add(Severity::error, "rings", why);
                }
                context_.model.say(why.empty() ? "Ring changes exported" : "Ring file not written");
            });
        }
        if (!context_.commands.has("rings.resetAll")) {
            commands_.add(*this, "rings.resetAll", "Put every ring menu back as shipped", "Rings", [this] {
                rings_.resetAll();
                ringsChanged();
                context_.model.say("Ring menus reset");
            });
        }
    }

    void RingsController::defineRingCommands() {
        std::vector<std::string> gone;
        for (const CommandRegistry::Entry& entry : context_.commands.all()) {
            if (entry.owner == this && entry.id.rfind("ring.", 0) == 0 && rings_.find(entry.id) == nullptr) {
                gone.push_back(entry.id);
            }
        }
        for (const std::string& id : gone) {
            commands_.undefine(id);
        }
        for (const RadialRing& ring : rings_.rings()) {
            if (!context_.commands.has(ring.id)) {
                commands_.define(*this, ring.id, "Ring: " + ring.id.substr(5), "Rings", [this, id = ring.id] { openRingById(id); }, {}).allowedWhileBusy = true;
            }
        }
    }

    void RingsController::ringsChanged() {
        defineRingCommands();
        const std::string path = commands_.userFilePath("rings.json5");
        if (!path.empty() && !rings_.saveOverrides(path)) {
            context_.log.add(Severity::error, "rings", "cannot save " + path);
        }
        if (designer_ != nullptr && !designer_->model().unsaved()) {
            designer_->model().start(rings_);   // a script or rings.resetAll changed them: the designer follows unless it holds unsaved work
        }
        onRingsChanged(*this);
    }

    void RingsController::useRings(const RingSet& rings) {
        rings_ = rings;
        ringsChanged();
    }

    void RingsController::checkRings() {
        for (const RingSet::Problem& problem : rings_.check(context_.commands)) {
            context_.log.add(problem.warning ? Severity::warning : Severity::error, "rings", problem.ring + ": " + problem.message);
        }
    }

    std::string RingsController::contextKeyCommand(const std::string& context, const std::string& key) const {
        const RadialRing* ring = rings_.ringFor(context);
        return ring == nullptr ? std::string() : rings_.commandForKey(ring->id, key);
    }

    void RingsController::openRingById(const std::string& id) {
        if (const RadialRing* ring = rings_.find(id); ring != nullptr) {
            showRing(*ring, ring->openAtParent && openedAt_ ? *openedAt_ : ringPoint(), false);
        }
    }

    void RingsController::openRingAt(const std::string& id, const Point& at) {
        if (const RadialRing* ring = rings_.find(id); ring != nullptr) {
            showRing(*ring, at, false);
        }
    }

    Point RingsController::commandPoint() const {
        return runningSlot_ && openedAt_ ? *openedAt_ : ringPoint();
    }

    void RingsController::openAddAfter() {
        bool graph = false;
        graphShown.syncCallFirst(*this, graph);
        const NodeRef selected = graph_.selected();
        if (!graph || !selected.valid() || !context_.document.hasNode(selected)) {
            context_.model.say("Select a node in the graph first");
            return;
        }
        if (!graph_.beginAddAfter(selected)) {
            context_.model.say("The selected node is not in the network shown");
            return;
        }
        showContext("graphEmpty", ringPoint(), false);
    }

    void RingsController::openTimelineRing(const Point& at) {
        showContext("timeline", at, false);
    }

    void RingsController::showContext(const std::string& context, const Point& at, bool byPress) {
        if (const RadialRing* ring = rings_.ringFor(context); ring != nullptr) {
            showRing(*ring, at, byPress);
        } else {
            context_.model.say("No ring is set for " + context);
        }
    }

    std::string RingsController::fillTitle(const std::string& title) {
        if (title == "{timeline}") {
            std::string filled = "Timeline";
            timelineTitle.syncCallFirst(*this, filled);
            return filled;
        }
        if (title == "{node}") {
            const NodeRef selected = graph_.selected();
            return selected.valid() && context_.document.hasNode(selected) ? context_.document.node(selected).name() : std::string();
        }
        return title;
    }

    void RingsController::attachMenu() {
        context_.canvas.addChild(menu_);
    }

    void RingsController::bindViews() {
        CanvasView& canvas = context_.canvas;
        connect(canvas.onSizeChanged, [this](View&, const Size& size) {
            menu_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        menu_->setBounds(Rect(0.0f, 0.0f, canvas.bounds().size().width, canvas.bounds().size().height));
        connect(menu_->onCommand, [this](RadialMenu&, const std::string& command) {
            context_.model.setRing(std::string());
            runningSlot_ = true;
            commands_.run(command);
            runningSlot_ = false;
            if (!menu_->isOpen() && command.rfind("graph.browseNodes", 0) != 0) {
                graph_.cancelAdd();   // a pending add lasts while one ring leads to the next (or to the node browser); addNode used it up already
            }
            if (command != "graph.rename" && command != "artboard.rename" && command != "text.font") {   // the name field or font card keeps the keyboard
                onCommandDone(*this);
            }
            return SyncReturn::Handled;
        });
    }

    Point RingsController::ringPoint() const {
        const Rect client = context_.canvas.getClientBounds();
        return input_.pointer().value_or(Point(client.width() * 0.5f, client.height() * 0.5f));
    }

    void RingsController::showRing(const RadialRing& ring, const Point& at, bool byPress) {
        RadialRing shown = ring;
        shown.title = fillTitle(ring.title);
        if (shown.dynamic == "assets") {
            fillAssetSlots(shown, jitnodes::NodeRegistry::instance().assetNames(), context_.settings.recentNodes, "graph.browseNodes.assets");
        }
        fillSlots(shown);
        openedAt_ = at;
        menu_->open(shown, at, byPress);
        context_.model.setRing(shown.title);
    }

    void RingsController::fillSlots(RadialRing& shown) const {
        for (RadialSlot& slot : shown.slots) {
            if (slot.isGap()) {
                continue;
            }
            slot.shortcut = commands_.shortcutFor(slot.command);
            const CommandRegistry::Entry* entry = context_.commands.find(slot.command);
            if (entry != nullptr && entry->label) {
                if (std::string label = entry->label(); !label.empty()) {
                    slot.label = label;
                }
            }
            slot.checked = entry != nullptr && entry->checked && entry->checked();
        }
    }

    void RingsController::openDesigner() {
        if (designerFrame_ == nullptr) {
            buildDesigner();
        }
        if (!designerFrame_->isVisible()) {
            designer_->model().start(rings_);
            const Rect owner = context_.frame.windowRect();
            if (!owner.empty()) {
                designerFrame_->moveTo(Rect(owner.left() + 60.0f, owner.top() + 60.0f, 1180.0f, 760.0f));
            }
        }
        designerFrame_->show();
    }

    void RingsController::buildDesigner() {
        designerFrame_ = createOwned<ToolFrame>();
        designerFrame_->setTitle("Ring menus");
        designerFrame_->setBounds(Rect(0.0f, 0.0f, 1180.0f, 760.0f));
        designerFrame_->setMinimumSize(Size(900.0f, 600.0f));
        designerFrame_->setActivatesOnClick(true);   // its fields take keystrokes
        if (context_.frame.frameHandle() == nullptr || !designerFrame_->initialize(context_.frame.frameHandle())) {
            throw std::runtime_error("RingsController: the ring designer window could not be created (the main window does not exist yet)");
        }
#ifdef CURVY_GUI_AUTOMATION
        designerFrame_->rootView().setName("ringDesignerRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(designerFrame_->rootView());
#endif
        designer_ = new RingDesigner(context_.commands);
        designerFrame_->rootView().addChild(designer_);
        connect(designerFrame_->rootView().onSizeChanged, [this](View&, const Size& size) {
            designer_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Handled;
        });
        const Rect client = designerFrame_->rootView().getClientBounds();
        designer_->setBounds(Rect(0.0f, 0.0f, client.width(), client.height()));
        connect(designer_->fillLive, [this](RingDesigner&, RadialRing& ring) {
            fillSlots(ring);
            return SyncReturn::Handled;
        });
        connect(designer_->hasKey, [this](RingDesigner&, const std::string& command, bool& keyed) {
            keyed = !commands_.shortcutFor(command).empty();
            return SyncReturn::Handled;
        });
        connect(designer_->onSave, [this](RingDesigner&) {
            saveDesign();
            return SyncReturn::Handled;
        });
        connect(designer_->onRevert, [this](RingDesigner&) {
            designer_->model().start(rings_);
            designer_->say("Back to the rings in use");
            return SyncReturn::Handled;
        });
        connect(designer_->onShowFile, [this](RingDesigner&) {
            const std::string path = commands_.userFilePath("rings.json5");
            context_.log.add(Severity::info, "rings", (path.empty() ? std::string("your ring file") : path) + ":\n" +
                                                         designer_->model().draft().overridesToText());
            designer_->say(path.empty() ? "This window keeps no ring file; the draft is in the message log" : "The draft's file is in the message log");
            return SyncReturn::Handled;
        });
        connect(designer_->onSaveDefault, [this](RingDesigner&) {
            designer_->say(saveDefaultRings());
            return SyncReturn::Handled;
        });
    }

    void RingsController::saveDesign() {
        if (designer_ == nullptr) {
            return;
        }
        rings_ = designer_->model().draft();
        ringsChanged();
        designer_->model().markSaved();
        designer_->say("Saved");
    }

    std::string RingsController::saveDefaultRings() {
#if defined(CURVY_SOURCE_DIR) && !defined(NDEBUG)
        const std::filesystem::path file = std::filesystem::u8path(CURVY_SOURCE_DIR) / "Resources" / "rings.json5";
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << designer_->model().draft().toText();
        return out ? "Wrote " + file.u8string() + "; your own rings were left out" : "cannot write " + file.u8string();
#else
        return "Save as default is only in a developer build";
#endif
    }

    void RingsController::notification(Component& component, Operation operation) {
        if (operation == Operation::Removing && &component == designerFrame_) {
            designer_ = nullptr;   // it went with the window's views
            designerFrame_ = nullptr;
        }
        Controller::notification(component, operation);
    }

    std::optional<NodeRef> RingsController::artboardForRing(const Point& at, bool overShape) const {
        const SketchDocument& document = context_.document;
        if (document.isLocked()) {
            return std::nullopt;
        }
        const std::optional<NodeRef> named = context_.canvas.artboardNameAt(at);
        const std::optional<NodeRef> under = document.artboardAt(context_.canvas.toDocument(at));
        const Tool* tool = input_.tools().current();
        if (tool != nullptr && tool->id() == "artboard") {
            return named ? named : under;
        }
        if (overShape) {
            return std::nullopt;
        }
        if (named) {
            return named;
        }
        return under && graph_.selectionModel().contains(*under) ? under : std::nullopt;
    }

    void RingsController::openRing(bool byPress) {
        SketchDocument& document = context_.document;
        std::optional<Point> overTimeline;
        timelinePointer.syncCallFirst(*this, overTimeline);
        if (overTimeline && context_.model.documentOpen()) {
            openTimelineRing(*overTimeline);   // never a flick: the press, if any, went to the timeline
            return;
        }
        bool graph = false;
        graphShown.syncCallFirst(*this, graph);
        graph_.cancelAdd();
        if (graph) {
            // Over a node: the node ring for it. Over empty graph (or a wire): the Add node ring, adding where it opened (into the wire).
            // With no pointer over the graph (a key from elsewhere): the node ring for the selected node.
            const std::optional<Point> pointer = input_.pointer();
            const Point at = ringPoint();
            const Point local = context_.canvas.mapTo(graph_, at);
            const bool overGraph = pointer.has_value() && graph_.getClientBounds().contains(local);
            const NodeRef over = overGraph ? graph_.nodeAt(local) : NodeRef();
            if (over.valid()) {
                if (!graph_.selectionModel().contains(over)) {
                    graph_.selectionModel().set(over);
                }
                showContext("node", at, byPress);
                return;
            }
            if (overGraph && rings_.ringFor("graphEmpty") != nullptr && context_.model.documentOpen()) {
                graph_.beginAdd(graph_.graphPointOf(local), graph_.wireAt(local));
                showContext("graphEmpty", at, byPress);
                return;
            }
            const NodeRef selected = graph_.selected();
            if (!selected.valid() || !document.hasNode(selected)) {
                context_.model.say("Select a node first");
                return;
            }
            showContext("node", at, byPress);
            return;
        }
        if (!context_.model.documentOpen()) {
            showContext("noDocument", ringPoint(), byPress);
            return;
        }
        if (input_.traceToolCurrent()) {
            showContext("tracing", ringPoint(), byPress);
            return;
        }
        // Over a text: the text ring, over another shape: the object ring (the shape is selected first, unless it already is, so Group and Arrange act on the whole selection).
        // Over an artboard: the creation ring. Over the grey workspace around them: the document ring.
        // In Camera view and with the parallax shown, where nothing under the pointer can be picked, the document ring too.
        const Point at = ringPoint();
        if (!context_.canvas.canEditArtwork()) {
            showContext("workspace", at, byPress);
            return;
        }
        // With a point tool: over a point, or anywhere while points are selected, the point ring.
        const Tool* tool = input_.tools().current();
        if (tool != nullptr && !tool->busy() && (tool->id() == "directSelect" || tool->id() == "pen") && rings_.ringFor("overPoint") != nullptr &&
            (input_.directSelectTool().selectPointAt(at) || !graph_.selectionModel().points().empty())) {
            showContext("overPoint", at, byPress);
            return;
        }
        const std::optional<ShapeHit> hit = context_.canvas.shapeAt(at);
        const bool overShape = hit.has_value() && !hit->key.empty() && !graph_.selectionModel().isShapeKeyDimmed(hit->key);
        // Between a text's letters nothing is hit, and it is still the text.
        const NodeRef text = hit.has_value() && !overShape ? kNoNode : input_.selectTool().scrub().textAt(at);
        const bool overText = text.valid() && rings_.ringFor("overText") != nullptr;
        if (const std::optional<NodeRef> artboard = artboardForRing(at, overShape || overText); artboard && rings_.ringFor("artboard") != nullptr) {
            document.setActiveArtboard(*artboard);
            graph_.selectionModel().set(*artboard);
            showContext("artboard", at, byPress);
            return;
        }
        if (overText || overShape) {
            SelectionModel& selection = graph_.selectionModel();
            if (overText) {
                const std::vector<NodeRef> selected = document.textsAmong(selection.items());
                if (std::find(selected.begin(), selected.end(), text) == selected.end()) {
                    selection.selectNodes({text}, SelectionModel::Combine::Replace);
                }
            } else if (!selection.isShapeKeySelected(hit->key)) {
                selection.set(selection.pickShapeKey(hit->key));
            }
            showContext(overText ? "overText" : "overShape", at, byPress);
            return;
        }
        const BLPoint world = context_.canvas.toDocument(at);
        showContext(document.artboardAt(world) ? "page" : "workspace", at, byPress);
    }

    void RingsController::handleKey(std::uint32_t vk, bool shift, const std::function<void()>& refocus) {
        if (vk == vkEscape || vk == vkSpaceBar) {
            menu_->handleEscape();
            context_.model.setRing(std::string());
            context_.model.say("Ring closed");
            refocus();
        } else {
            const std::string key = keyName(vk);
            const bool addNodeRing = menu_->isOpen() && menu_->ring().id.rfind("ring.nodes", 0) == 0;
            if (!menu_->handleKey(key, shift) && addNodeRing && key.size() == 1 && std::isalpha(static_cast<unsigned char>(key[0]))) {
                // A letter no slot has: the node browser, searching for it; the add the ring left pending stays for it.
                menu_->close();
                context_.model.setRing(std::string());
                onBrowseTyped(*this, std::string(1, char(std::tolower(static_cast<unsigned char>(key[0])))));
            }
        }
    }

    std::string RingsController::keyName(std::uint32_t vk) {
        if (vk >= vkLetterA && vk <= vkLetterZ) {
            return std::string(1, char('A' + (vk - vkLetterA)));
        }
        if (vk >= vkNumber0 && vk <= vkNumber9) {
            return std::string(1, char('0' + (vk - vkNumber0)));
        }
        return std::string();
    }

    std::vector<PanelMenuEntry> RingsController::rulerMenuEntries() {
        std::vector<PanelMenuEntry> entries;
        SketchDocument& document = context_.document;
        const DocumentUnits units = document.units();
        for (int i = 0; i < units::kLengthCount; ++i) {
            const LengthUnit unit = LengthUnit(i);
            entries.push_back({units::name(unit), unit == units.length, false, [this, unit]() {
                context_.document.setUnits(DocumentUnits{unit, context_.document.units().angle});
                onUnitsChanged(*this);
            }});
        }
        entries.push_back({"", false, true, nullptr});
        for (const AngleUnit angle : {AngleUnit::Degrees, AngleUnit::Radians}) {
            entries.push_back({units::name(angle), angle == units.angle, false, [this, angle]() {
                context_.document.setUnits(DocumentUnits{context_.document.units().length, angle});
                onUnitsChanged(*this);
            }});
        }
        entries.push_back({"", false, true, nullptr});
        entries.push_back({"Show guides", document.guidesVisible(), false, [this]() { input_.runGuideCommand("view.toggleGuides"); }});
        entries.push_back({"Lock guides", document.guidesLocked(), false, [this]() { input_.runGuideCommand("view.lockGuides"); }});
        entries.push_back({"Clear guides", false, false, [this]() { input_.runGuideCommand("view.clearGuides"); }});
        entries.push_back({"", false, true, nullptr});
        entries.push_back({"Reset ruler origin", false, false, [this]() { input_.runGuideCommand("view.resetRulerOrigin"); }});
        return entries;
    }

    void RingsController::showRulerMenu(const Point& at) {
        if (context_.model.documentOpen()) {
            panels_.presentMenu(rulerMenuEntries(), context_.canvas.localToScreen(at));
        }
    }

}
