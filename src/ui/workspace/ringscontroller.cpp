#include "curvy/ui/workspace/ringscontroller.h"

#include "curvy/base/units.h"

#include <newui/keyboard_constants.h>

namespace curvy {

    using namespace newui;

    namespace {

        RadialRing newRing() {
            return {"New", "Create...", "dialog.new", {
                {"Letter", "1", "new.letter"}, {"A4", "2", "new.a4"}, {"Full HD", "3", "new.fullhd"}, {"Square", "4", "new.square"},
                {"Open", "O", "file.open"}, {"Import", "I", "file.importPdf"}, {"Settings", "S", "dialog.settings"}}, 3};
        }
        RadialRing createRing() {
            return {"Create", "Shape options...", "dialog.shape", {
                {"Rectangle", "R", "tool.rect"}, {"Ellipse", "E", "tool.ellipse"}, {"Polygon", "P", "tool.polygon", "options.polygon"}, {"Star", "S", "tool.star", "options.star"},
                {"Line", "L", "tool.line"}, {"Freehand", "B", "tool.pencil", "options.pencil"}, {"Text", "T", "tool.text"}, {"Select", "V", "tool.select", "options.select"},
                {"Dimension", "M", "tool.dimension"}}};
        }
        RadialRing documentRing() {
            return {"Document", "Setup...", "dialog.setup", {
                {"New artboard", "A", "doc.newArtboard"}, {"New document", "N", "ring.new"}, {"Open", "O", "file.open"}, {"Save", "S", "file.save"},
                {"Export", "E", "ring.export"}, {"Import", "I", "ring.import"}, {"View", "V", "ring.view"}, {"Trace", "T", "tool.traceLine"}}};
        }
        RadialRing traceRing() {
            return {"Trace", "Layer...", "ring.traceLayer", {
                {"Draw", "D", "ring.traceDraw"}, {"Select", "S", "tool.traceSelect"}, {"Dimension", "M", "tool.traceDimension"}, {"Snap", "N", "snap.toggle", "options.snap"},
                {"Perspective", "P", "tool.tracePerspective", "options.tracePerspective"}, {"Done", "X", "tool.select"}}};
        }
        RadialRing traceDrawRing() {
            return {"Draw", "Back", "ring.trace", {
                {"Line", "L", "tool.traceLine"}, {"Rect", "R", "tool.traceRect"}, {"Ellipse", "E", "tool.traceEllipse"}, {"Curve", "C", "tool.traceCurve", "options.traceCurve"},
                {"Arc", "A", "tool.traceArc", "options.traceArc"}, {"PolyLine", "P", "tool.tracePolyline", "options.tracePolyline"}}};
        }
        RadialRing traceLayerRing() {
            return {"Layer", "Back", "ring.trace", {
                {"Show / hide", "H", "view.toggleTrace"}, {"Lock", "K", "trace.lock"}, {"Delete all", "X", "trace.clear"},
                {"Place image", "P", "trace.placeImage"}, {"Image tool", "I", "tool.traceImage", "options.traceImage"},
                {"Guides", "G", "trace.toggleGuides"}}};
        }
        RadialRing exportRing() {
            return {"Export", "Back", "ring.document", {
                {"Image", "I", "file.exportImage"}, {"PDF", "P", "file.exportPdf"}, {"EPS", "E", "file.exportEps"}, {"Artboards", "A", "file.exportArtboards"},
                {"Render", "R", "file.renderOutput"}}};
        }
        RadialRing importRing() {
            return {"Import", "Back", "ring.document", {
                {"Picture", "P", "file.placeImage"}, {"Trace", "T", "file.traceImage"}, {"PDF / AI", "F", "file.importPdf"}}};
        }
        RadialRing viewRing() {
            return {"View", "Back", "ring.document", {
                {"Toolbar", "T", "view.toolbar"}, {"Properties", "P", "view.properties"}, {"Rulers", "G", "ring.rulers"}, {"Fit page", "0", "view.fitPage"},
                {"Theme", "L", "view.theme"}, {"Graph", "N", "view.graph"}, {"Timeline", "M", "view.timeline"}, {"Settings", "S", "dialog.settings"},
                {"Dimensions", "D", "view.toggleDimensions"}}};
        }
        RadialRing rulersRing() {
            return {"Rulers", "Back", "ring.view", {
                {"Rulers", "R", "view.toggleRulers"}, {"Guides", "G", "view.toggleGuides"}, {"Lock guides", "L", "view.lockGuides"},
                {"Clear guides", "C", "view.clearGuides"}, {"Reset origin", "O", "view.resetRulerOrigin"}}};
        }
        RadialRing objectRing() {
            return {"Object", "Properties...", "dialog.object", {
                {"Arrange", "1", "ring.arrange"}, {"Group", "2", "object.group"}, {"Color", "3", "card.color"}, {"Stroke", "4", "card.stroke"},
                {"Duplicate", "D", "edit.duplicate"}, {"Delete", "X", "edit.delete"}, {"Flip", "F", "object.flipHorizontal"}, {"Lock", "K", "object.lock"}}};
        }
        RadialRing arrangeRing() {
            return {"Arrange", "Back", "ring.object", {
                {"To front", "F", "arrange.bringToFront"}, {"Forward", "W", "arrange.bringForward"}, {"Backward", "B", "arrange.sendBackward"}, {"To back", "K", "arrange.sendToBack"}}};
        }

        RadialRing timelineEaseRing() {
            return {"Ease", "Back", "ring.timeline", {
                {"Linear", "L", "timeline.easeLinear"}, {"Smooth", "S", "timeline.easeSmooth"}, {"Step", "T", "timeline.easeStep"},
                {"Bezier", "B", "timeline.easeBezier"}, {"Ease in", "I", "timeline.easeIn"}, {"Ease out", "O", "timeline.easeOut"},
                {"In-out", "N", "timeline.easeInOut"}, {"Auto", "A", "timeline.autoTangents"}}};
        }
        RadialRing timelineScaleRing() {
            return {"Scale", "Back", "ring.timeline", {
                {"50%", "1", "timeline.scaleKeys50"}, {"80%", "2", "timeline.scaleKeys80"}, {"125%", "3", "timeline.scaleKeys125"},
                {"200%", "4", "timeline.scaleKeys200"}}};
        }
        RadialRing timelineRowsRing() {
            return {"Rows", "Back", "ring.timeline", {
                {"Selected / All", "A", "timeline.scope"}, {"Pin", "P", "timeline.pin"}, {"Normalise", "N", "timeline.normalise"},
                {"Fit", "T", "timeline.fit"}}};
        }

        struct RingEntry {
            const char* command;
            RadialRing (*make)();
        };
        // The timeline's sub-rings open where the timeline ring was.
        const RingEntry kTimelineRings[] = {
            {"ring.timelineEase", timelineEaseRing}, {"ring.timelineScale", timelineScaleRing}, {"ring.timelineRows", timelineRowsRing}};
        const RingEntry kRings[] = {
            {"ring.new", newRing}, {"ring.create", createRing}, {"ring.document", documentRing}, {"ring.export", exportRing},
            {"ring.import", importRing}, {"ring.view", viewRing}, {"ring.object", objectRing}, {"ring.arrange", arrangeRing},
            {"ring.rulers", rulersRing}, {"ring.trace", traceRing}, {"ring.traceDraw", traceDrawRing},
            {"ring.traceLayer", traceLayerRing}};
    }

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
    }

    void RingsController::registerRingCommands() {
        for (const RingEntry& ring : kRings) {
            commands_.add(*this, ring.command, std::string("Ring: ") + (ring.command + 5), "Rings", [this, &ring] {
                const RadialRing made = ring.make();
                showRing(made, ringPoint(), false);
            }).allowedWhileBusy = true;
        }
        commands_.add(*this, "ring.timeline", "Ring: timeline", "Rings", [this] { openTimelineRing(timelineAt_.value_or(ringPoint())); }).allowedWhileBusy = true;
        for (const RingEntry& ring : kTimelineRings) {
            commands_.add(*this, ring.command, std::string("Ring: ") + (ring.command + 5), "Rings", [this, &ring] {
                showRing(ring.make(), timelineAt_.value_or(ringPoint()), false);
            }).allowedWhileBusy = true;
        }
    }

    void RingsController::openTimelineRing(const Point& at) {
        timelineAt_ = at;
        std::string title = "Timeline";
        timelineTitle.syncCallFirst(*this, title);
        bool curves = false;
        timelineCurves.syncCallFirst(*this, curves);
        showRing(timelineRing(title, curves), at, false);
    }

    RadialRing RingsController::timelineRing(const std::string& title, bool curves) {
        return {title, "Rows...", "ring.timelineRows", {
            {"Ease", "E", "ring.timelineEase"}, {"Copy", "C", "timeline.copyKeys"}, {"Paste", "V", "timeline.pasteKeys"},
            {"Scale", "S", "ring.timelineScale"}, {"Delete", "X", "timeline.deleteKeys"}, {"Key", "K", "timeline.key"},
            {curves ? "Keys" : "Curves", "U", "timeline.curves"}, {"Full view", "F", "timeline.fullView"}}};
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
        for (RadialSlot& slot : shown.slots) {
            slot.shortcut = commands_.shortcutFor(slot.command);
        }
        menu_->open(shown, at, byPress);
        context_.model.setRing(ring.title);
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
            showRing(nodeRing(document.node(selected).name()), ringPoint(), byPress);
            return;
        }
        if (!context_.model.documentOpen()) {
            showRing(newRing(), ringPoint(), byPress);
            return;
        }
        if (input_.traceToolCurrent()) {
            showRing(traceRing(), ringPoint(), byPress);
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
            showRing(objectRing(), at, byPress);
            return;
        }
        const BLPoint world = context_.canvas.toDocument(at);
        const bool onPage = world.x >= 0.0 && world.y >= 0.0 && world.x <= double(document.pageWidth()) && world.y <= double(document.pageHeight());
        showRing(onPage ? createRing() : documentRing(), at, byPress);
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

    RadialRing RingsController::nodeRing(const std::string& name) {
        return {name, "Data...", "graph.data", {
            {"Display", "D", "graph.display"}, {"Bypass", "B", "graph.bypass"}, {"Freeze", "F", "graph.freeze"}, {"Rename", "R", "graph.rename"},
            {"Group", "G", "graph.group"}, {"Ungroup", "U", "graph.ungroup"}, {"Enter", "E", "graph.enter"}, {"Exit", "X", "graph.exit"}}};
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
