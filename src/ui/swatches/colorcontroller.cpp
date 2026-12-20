#include "curvy/ui/swatches/colorcontroller.h"

#include "curvy/ui/swatches/swatchpalettecontroller.h"

#include <newui/keyboard_constants.h>

namespace curvy {

    using namespace newui;

    ColorController::ColorController(WorkspaceContext& context, SelectionModel& selection, ColorButton* button, FillStrokeCard& card)
        : context_(context), selection_(selection), button_(button), card_(card) {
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
        connect(card_.onTargetChanged, [this](FillStrokeCard&) {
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
            card_.picker().applyColor(swatch.r, swatch.g, swatch.b, swatch.a);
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

    void ColorController::toggleCard(Target target) {
        if (card_.isOpen() && card_.target() == target) {
            card_.close();
            onFocusReleased.syncCall(*this);
            return;
        }
        card_.setTarget(target);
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
        const ColorChip shown = chip(card_.target());
        card_.showColor(shown.first);
        if (shown.first) {
            swatches_->setCurrent(Swatch{shown.first->r, shown.first->g, shown.first->b, shown.first->a, ""});
        }
    }

    void ColorController::pickerStarted() {
        gesture_ = true;
        gestureShapes_ = shapes();
        if (!gestureShapes_.empty()) {
            before_ = context_.document.snapshotGraph();
        }
    }

    void ColorController::pickerChanged() {
        const ColorPickerCard& picker = card_.picker();
        const Color color(float(picker.red()), float(picker.green()), float(picker.blue()), float(picker.alpha()));
        if (before_) {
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
        if (before_) {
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
        before_.reset();
        Controller::beforeDestruction();
    }

}
