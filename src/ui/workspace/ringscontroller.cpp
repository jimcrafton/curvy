#include "curvy/ui/workspace/ringscontroller.h"

#include "curvy/base/units.h"
#include "curvy/scripting/scriptconsole.h"

#include <newui/keyboard_constants.h>

namespace curvy {

    using namespace newui;

    RingsController::RingsController(WorkspaceContext& context, GraphView& graph, PanelsController& panels, CommandsController& commands,
                                     CanvasInputController& input)
        : context_(context), graph_(graph), panels_(panels), commands_(commands), input_(input), menu_(createOwned<RadialMenu>()) {
        connect(menu_->isEnabled, [this](RadialMenu&, const std::string& command, bool& enabled) {
            enabled = context_.commands.enabled(command);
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
                registerRingCommands();
                checkRings();
                context_.model.say("Rings read again");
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

    void RingsController::ringsChanged() {
        const std::string path = commands_.userFilePath("rings.json5");
        if (!path.empty() && !rings_.saveOverrides(path)) {
            context_.log.add(Severity::error, "rings", "cannot save " + path);
        }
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
            commands_.run(command);
            if (command != "graph.rename") {   // the name field keeps the keyboard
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
        }
        openedAt_ = at;
        menu_->open(shown, at, byPress);
        context_.model.setRing(shown.title);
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
        if (graph) {
            const NodeRef selected = graph_.selected();
            if (!selected.valid() || !document.hasNode(selected)) {
                context_.model.say("Select a node first");
                return;
            }
            showContext("node", ringPoint(), byPress);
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
        // Over a shape: the object ring (the shape is selected first, unless it already is, so Group and Arrange act on the whole selection).
        // Over the page: the creation ring. Over the grey workspace around it: the document ring.
        const Point at = ringPoint();
        const std::optional<ShapeHit> hit = context_.canvas.shapeAt(at);
        if (hit.has_value() && !hit->key.empty() && !graph_.selectionModel().isShapeKeyDimmed(hit->key)) {
            SelectionModel& selection = graph_.selectionModel();
            if (!selection.isShapeKeySelected(hit->key)) {
                selection.set(selection.pickShapeKey(hit->key));
            }
            showContext("overShape", at, byPress);
            return;
        }
        const BLPoint world = context_.canvas.toDocument(at);
        const bool onPage = world.x >= 0.0 && world.y >= 0.0 && world.x <= double(document.pageWidth()) && world.y <= double(document.pageHeight());
        showContext(onPage ? "page" : "workspace", at, byPress);
    }

    void RingsController::handleKey(std::uint32_t vk, bool shift, const std::function<void()>& refocus) {
        if (vk == vkEscape || vk == vkSpaceBar) {
            menu_->handleEscape();
            context_.model.setRing(std::string());
            context_.model.say("Ring closed");
            refocus();
        } else {
            menu_->handleKey(keyName(vk), shift);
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
