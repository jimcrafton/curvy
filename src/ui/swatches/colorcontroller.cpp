#include "curvy/ui/swatches/colorcontroller.h"

#include "curvy/ui/swatches/swatchpalettecontroller.h"

#include <newui/keyboard_constants.h>

#include <algorithm>

namespace curvy {

    using namespace newui;

    ColorController::ColorController(WorkspaceContext& context, SelectionModel& selection, GradientFocusModel& focus, ColorButton* button, FillStrokeCard& card)
        : context_(context), selection_(selection), focus_(focus), gradientEdit_(context.document), button_(button), card_(card) {
        if (button_ != nullptr) {
            // A clicked button keeps the keyboard focus, and Esc, X and Space belong to the canvas.
            connect(button_->onClick, [this](Control&) {
                toggleCard(card_.target());
                onFocusReleased.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        connect(selection_.onChanged, [this](Model&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.document.onGraphChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(focus_.onChanged, [this](Model&) {
            focusChanged();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(card_.onTargetChanged, [this](FillStrokeCard&) {
            focus_.setPart(kindOf(card_.target()));
            refresh();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onNone, [this](FillStrokeCard&) {
            setColor(card_.target(), std::nullopt);
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onSwap, [this](FillStrokeCard&) {
            swap();
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        wireGradientBar();
        connect(card_.onHover, [this](FillStrokeCard&, const std::string& text) {
            if (!text.empty()) {
                hoverShown_ = text;
                context_.model.say(text);
            } else if (!hoverShown_.empty() && context_.model.hintKeys() == hoverShown_) {
                context_.model.say(std::string());   // only the button's own line: not a message that came after it
                hoverShown_.clear();
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onDismissed, [this](FillStrokeCard&) {
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        ColorPickerCard& picker = card_.picker();
        connect(picker.onDragStarted, [this](ColorPickerCard&) {
            pickerStarted();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(picker.onChanged, [this](ColorPickerCard&) {
            pickerChanged();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(picker.onDragFinished, [this](ColorPickerCard&) {
            pickerFinished();
            return SyncReturn(SyncReturn::Handled);
        });
        picker.setSwatchesVisible(true);
        swatches_ = picker.createOwned<SwatchPaletteController>(context_.document, picker.swatchStrip());
        connect(swatches_->onUse, [this](SwatchPaletteController&, const Swatch& swatch) {
            useSwatch(swatch);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(swatches_->onMessage, [this](SwatchPaletteController&, const std::string& message) {
            context_.model.say(message);
            return SyncReturn(SyncReturn::Handled);
        });
        refresh();
    }

    void ColorController::registerCommands(CommandRegistry& commands) {
        commands.add(*this, "card.color", "Colour card: fill", "Object", [this] { toggleCard(Target::Fill); });
        commands.add(*this, "card.stroke", "Colour card: stroke", "Object", [this] { toggleCard(Target::Stroke); });
        commands.add(*this, "color.swap", "Swap fill and stroke", "Object", [this] { swap(); }).bindings = {{"canvas", vkLetterX, kmUndefined}};
    }

    std::vector<NodeRef> ColorController::shapes() {
        if (selection_.document() == nullptr) {
            return {};
        }
        return context_.document.shapesAmong(selection_.items());
    }

    ColorChip ColorController::chip(Target target) {
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            return colorChipOf(nextColor(target));
        }
        return colorChipOf(context_.document, selected, kindOf(target));
    }

    std::optional<Color> ColorController::nextColor(Target target) const {
        return target == Target::Fill ? context_.settings.nextFill : context_.settings.nextStroke;
    }

    void ColorController::setNextColor(Target target, const std::optional<Color>& color) {
        (target == Target::Fill ? context_.settings.nextFill : context_.settings.nextStroke) = color;
    }

    void ColorController::setColor(Target target, const std::optional<Color>& color) {
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            setNextColor(target, color);
        } else {
            try {
                context_.document.setShapesColor(selected, kindOf(target), color);
            } catch (const LayerRefusal&) {
                // the document reported it
            }
        }
        refresh();
    }

    void ColorController::swap() {
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            const std::optional<Color> fill = context_.settings.nextFill;
            context_.settings.nextFill = context_.settings.nextStroke;
            context_.settings.nextStroke = fill;
            context_.model.say("Next shape: fill and stroke swapped");
        } else {
            try {
                context_.document.swapShapesColors(selected);
            } catch (const LayerRefusal&) {
                refresh();   // the document reported it
                return;
            }
            context_.model.say(selected.size() == 1 ? std::string("Fill and stroke swapped") : "Fill and stroke swapped on " + std::to_string(selected.size()) + " shapes");
        }
        refresh();
    }

    void ColorController::wireGradientBar() {
        connect(card_.onKindChosen, [this](FillStrokeCard&, Gradient::Kind kind) {
            setKind(card_.target(), kind);
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onReverse, [this](FillStrokeCard&) {
            reverse();
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onSaveGradient, [this](FillStrokeCard&) {
            saveGradient();
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(card_.onAcross, [this](FillStrokeCard&, bool across) {
            focus_.setAcross(across);
            onFocusReleased.syncCall(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        if (!card_.loaded()) {
            return;
        }
        GradientBar& bar = card_.bar();
        connect(bar.onDragStarted, [this](GradientBar&) {
            gesture_ = startGradient();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar.onChanged, [this](GradientBar& shown) {
            gradientEdit_.setStops(shown.stops());
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar.onDragFinished, [this](GradientBar&) {
            gradientEdit_.finish("Change Gradient Stops");
            gesture_ = false;
            refresh();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(bar.onStopSelected, [this](GradientBar& shown) {
            focus_.setStop(shown.selected());
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::optional<Gradient> ColorController::paint(Target target) {
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            return std::nullopt;
        }
        Gradient solid;
        solid.kind = Gradient::Kind::Solid;
        return context_.document.shapeGradient(selected.front(), kindOf(target)).value_or(solid);
    }

    // The edit places the gradients in the artwork as it is now cooked with them.
    bool ColorController::startGradient() {
        if (!gradientEdit_.begin(shapes(), kindOf(card_.target()))) {
            return false;
        }
        if (const auto artwork = context_.canvas.artwork()) {
            gradientEdit_.place(*artwork);
        }
        return true;
    }

    void ColorController::setKind(Target target, Gradient::Kind kind) {
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            refresh();
            return;
        }
        if (kind != Gradient::Kind::Solid) {
            if (gradientEdit_.begin(selected, kindOf(target), kind)) {
                gradientEdit_.setKind(kind);
                gradientEdit_.finish("Change Gradient Kind");
            }
            refresh();
            return;
        }
        SketchDocument::ShapeGradients solid;
        for (const NodeRef& shape : selected) {
            if (std::optional<Gradient> own = context_.document.shapeGradient(shape, kindOf(target))) {
                own->kind = Gradient::Kind::Solid;
                solid.emplace_back(shape, *own);
            }
        }
        if (!solid.empty()) {
            const jitnodes::GraphSnapshot before = context_.document.snapshotGraph();
            if (context_.document.setShapeGradientsLive(solid, kindOf(target))) {
                context_.document.commitGraphEdit(before, target == Target::Fill ? "Change Fill" : "Change Stroke");
            } else {
                context_.document.restoreGraph(before);
            }
        }
        refresh();
    }

    void ColorController::reverse() {
        if (shownStop() && startGradient()) {
            gradientEdit_.reverse();
            gradientEdit_.finish("Reverse Gradient");
        }
        refresh();
    }

    void ColorController::saveGradient() {
        const std::optional<Gradient> shown = paint(card_.target());
        if (!shown || shown->kind == Gradient::Kind::Solid) {
            return;
        }
        SketchDocument& document = context_.document;
        document.addSwatch(document.activePalette(), Swatch::ofGradient(*shown));
        context_.model.say("Saved to the palette " + document.palettes()[document.activePalette()].name);
    }

    void ColorController::useSwatch(const Swatch& swatch) {
        if (!swatch.gradient) {
            card_.picker().applyColor(swatch.r, swatch.g, swatch.b, swatch.a);
            return;
        }
        const std::vector<NodeRef> selected = shapes();
        if (selected.empty()) {
            context_.model.say("Select a shape to paint it with a gradient swatch");
            return;
        }
        try {
            context_.document.applyGradientSwatch(selected, kindOf(card_.target()), swatch);
        } catch (const LayerRefusal&) {
            // the document reported it
        }
        refresh();
    }

    void ColorController::shareGradient() {
        const std::vector<NodeRef> selected = shapes();
        if (selected.size() < 2 || !context_.document.shapeGradient(selected.front(), focus_.part()) || !gradientEdit_.begin(selected, focus_.part())) {
            return;
        }
        const auto artwork = context_.canvas.artwork();
        if (artwork != nullptr && gradientEdit_.place(*artwork)) {
            gradientEdit_.share(across_);
        }
        gradientEdit_.finish(across_ ? "One Gradient Across" : "Gradient of Each Shape");
    }

    void ColorController::focusChanged() {
        if (focus_.across() != across_) {
            across_ = focus_.across();
            shareGradient();
        }
        const Target target = focus_.part() == SketchDocument::LookKind::Fill ? Target::Fill : Target::Stroke;
        if (card_.target() != target) {
            card_.setTarget(target);
        }
        refresh();
    }

    std::optional<std::size_t> ColorController::shownStop() {
        const std::optional<Gradient> shown = paint(card_.target());
        if (!shown || shown->kind == Gradient::Kind::Solid || shown->kind == Gradient::Kind::Function || shown->stops.empty()) {
            return std::nullopt;
        }
        return (std::min)(focus_.stop(), shown->stops.size() - 1);
    }

    void ColorController::editStop() {
        const Target target = focus_.part() == SketchDocument::LookKind::Fill ? Target::Fill : Target::Stroke;
        if (!card_.isOpen()) {
            openCard(target);
        }
        refresh();
    }

    void ColorController::toggleCard(Target target) {
        if (card_.isOpen() && card_.target() == target) {
            card_.close();
            onFocusReleased.syncCall(*this);
            return;
        }
        openCard(target);
    }

    void ColorController::openCard(Target target) {
        card_.setTarget(target);
        focus_.setPart(kindOf(target));
        Point at(8.0f, 8.0f);
        if (button_ != nullptr && card_.parent() != nullptr) {
            at = button_->mapTo(*card_.parent(), Point(0.0f, button_->bounds().height()));
        }
        swatches_->refresh();   // New and Open change the palettes without telling the strip
        card_.open(at);
        refresh();
    }

    void ColorController::refresh() {
        const ColorChip fill = chip(Target::Fill);
        const ColorChip stroke = chip(Target::Stroke);
        if (button_ != nullptr) {
            button_->setChips(fill, stroke);
        }
        card_.setChips(fill, stroke);
        if (!card_.isOpen() || gesture_) {
            return;   // during a drag the picker already shows the colour; setting it again would lose a grey's hue
        }
        const std::optional<Gradient> painted = paint(card_.target());
        card_.showPaint(painted, shownStop().value_or(0), shapes().size() > 1, focus_.across());
        if (const std::optional<std::size_t> stop = shownStop()) {
            const GradientStop& one = painted->stops[*stop];
            card_.showColor(Color(one.r, one.g, one.b, one.a));
            swatches_->setCurrent(Swatch{one.r, one.g, one.b, one.a, ""});
            return;
        }
        const ColorChip shown = chip(card_.target());
        card_.showColor(shown.first);
        if (shown.first) {
            swatches_->setCurrent(Swatch{shown.first->r, shown.first->g, shown.first->b, shown.first->a, ""});
        }
    }

    void ColorController::pickerStarted() {
        gesture_ = true;
        stopGesture_ = shownStop().has_value() && startGradient();
        if (stopGesture_) {
            return;
        }
        gestureShapes_ = shapes();
        if (!gestureShapes_.empty()) {
            before_ = context_.document.snapshotGraph();
        }
    }

    void ColorController::pickerChanged() {
        const ColorPickerCard& picker = card_.picker();
        const Color color(float(picker.red()), float(picker.green()), float(picker.blue()), float(picker.alpha()));
        if (stopGesture_) {
            Gradient::Stops stops = gradientEdit_.gradient().stops;
            GradientStop& changed = stops.at((std::min)(focus_.stop(), stops.size() - 1));
            changed.r = color.r;
            changed.g = color.g;
            changed.b = color.b;
            changed.a = color.a;
            changed.link = 0;
            gradientEdit_.setStops(stops);
            card_.bar().setStops(stops, gradientEdit_.gradient().blend, gradientEdit_.gradient().kind == Gradient::Kind::Points);
        } else if (before_) {
            context_.document.setShapesColorLive(gestureShapes_, kindOf(card_.target()), color);
        } else {
            setNextColor(card_.target(), color);
            refresh();
        }
        card_.showColor(color);
        swatches_->setCurrent(Swatch{color.r, color.g, color.b, color.a, ""});
    }

    void ColorController::pickerFinished() {
        const Target target = card_.target();
        if (stopGesture_) {
            gradientEdit_.finish("Change Stop Colour");
            stopGesture_ = false;
        } else if (before_) {
            context_.document.commitGraphEdit(*before_, target == Target::Fill ? "Change Fill" : "Change Stroke");
        }
        before_.reset();
        gestureShapes_.clear();
        gesture_ = false;
        const ColorPickerCard& picker = card_.picker();
        context_.document.noteRecentColor(Swatch{float(picker.red()), float(picker.green()), float(picker.blue()), float(picker.alpha()), ""});
        refresh();
    }

    void ColorController::beforeDestruction() {
        gradientEdit_.cancel();
        before_.reset();
        Controller::beforeDestruction();
    }

}
