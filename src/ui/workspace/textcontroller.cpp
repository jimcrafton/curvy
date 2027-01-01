#include "curvy/ui/workspace/textcontroller.h"

#include "curvy/document/textanimator.h"
#include "curvy/document/textnode.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/tools/texttool.h"
#include "curvy/ui/workspace/settingscontroller.h"

#include <newui/keyboard_constants.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <exception>

namespace curvy {

    using namespace newui;

    namespace {

        bool sameByte(float a, float b) {
            return std::lround(a * 255.0f) == std::lround(b * 255.0f);
        }

    }

    TextController::TextController(WorkspaceContext& context, SelectionModel& selection, CommandsController& commands, CanvasInputController& input,
                                   SettingsController& settings)
        : context_(context), selection_(selection), commands_(commands), input_(input), settings_(settings) {}

    std::vector<NodeRef> TextController::texts() const {
        if (!context_.model.documentOpen()) {
            return {};
        }
        if (input_.editingText()) {
            return {input_.textTool().editor().text()};
        }
        return context_.document.textsAmong(selection_.items());
    }

    void TextController::act(const std::function<std::string(const std::vector<NodeRef>&)>& change) {
        if (input_.editingText()) {
            input_.textTool().finishEditing();
        }
        const std::vector<NodeRef> found = texts();
        if (found.empty()) {
            context_.model.say("Select a text first");
            return;
        }
        try {
            context_.model.say(change(found));
        } catch (const std::exception& problem) {
            context_.model.say(problem.what());
        }
    }

    void TextController::edit() {
        const std::vector<NodeRef> found = texts();
        if (input_.editingText() || found.empty()) {
            return;
        }
        const std::string current = input_.tools().current()->id();
        input_.tools().setCurrent("text");
        if (!input_.textTool().edit(found.front(), std::nullopt, current == "text" ? std::string() : current)) {
            input_.tools().setCurrent(current);
            context_.model.say("This text cannot be edited now");
        }
    }

    std::string TextController::nextStyle(const std::vector<NodeRef>& texts) {
        static const char* const names[] = {"Regular", "Bold", "Italic", "Bold Italic"};
        const TextStyle style = textStyleOf(context_.document.node(context_.document.textNodeOf(texts.front())));
        const std::size_t next = ((style.bold ? 1u : 0u) + (style.italic ? 2u : 0u) + 1u) % 4u;
        context_.document.setTextFloats(texts, {{"bold", next % 2 == 1 ? 1.0f : 0.0f}, {"italic", next >= 2 ? 1.0f : 0.0f}}, "Set Style");
        return std::string("Style: ") + names[next];
    }

    std::string TextController::nextAlignment(const std::vector<NodeRef>& texts) {
        static const char* const names[] = {"left", "centre", "right", "justify"};
        const TextStyle style = textStyleOf(context_.document.node(context_.document.textNodeOf(texts.front())));
        const std::size_t now = style.justify ? 3u : std::size_t(std::lround(style.align * 2.0));
        // Only a text in a box has a width to justify to.
        const std::size_t next = (now + 1u) % (style.area ? 4u : 3u);
        context_.document.setTextFloats(texts, {{"align", float(next)}}, "Set Alignment");
        return std::string("Align ") + names[next];
    }

    std::string TextController::nextFill(const std::vector<NodeRef>& texts) {
        SketchDocument& document = context_.document;
        const Palette& palette = document.palettes().at(document.activePalette());
        if (palette.swatches.empty()) {
            return "The palette " + palette.name + " has no swatches";
        }
        std::size_t next = 0;
        if (const std::optional<Color> now = document.shapeColor(document.textNodeOf(texts.front()), SketchDocument::LookKind::Fill)) {
            for (std::size_t i = 0; i < palette.swatches.size(); ++i) {
                const Swatch& each = palette.swatches[i];
                if (sameByte(each.r, now->r) && sameByte(each.g, now->g) && sameByte(each.b, now->b)) {
                    next = (i + 1) % palette.swatches.size();
                    break;
                }
            }
        }
        const Swatch& swatch = palette.swatches[next];
        std::vector<NodeRef> shapes;
        for (const NodeRef& text : texts) {
            shapes.push_back(document.textNodeOf(text));
        }
        if (swatch.gradient) {
            document.applyGradientSwatch(shapes, SketchDocument::LookKind::Fill, swatch);
        } else {
            document.setShapesColor(shapes, SketchDocument::LookKind::Fill, Color(swatch.r, swatch.g, swatch.b, swatch.a));
        }
        return "Fill: " + (swatch.name.empty() ? "swatch " + std::to_string(next + 1) : swatch.name) + " of " + palette.name;
    }

    std::string TextController::toggleOnPath(const std::vector<NodeRef>& texts) {
        SketchDocument& document = context_.document;
        if (std::any_of(texts.begin(), texts.end(), [&document](const NodeRef& text) { return document.isPathText(text); })) {
            const std::size_t count = document.detachTexts(texts);
            return count == 1 ? "Detached from its curve" : std::to_string(count) + " texts detached from their curves";
        }
        NodeRef chosen;
        for (const NodeRef& node : selection_.items()) {
            const NodeRef item = document.itemOf(node);
            if (item.valid() && document.curveOf(item).has_value()) {
                chosen = item;
                break;
            }
        }
        newui::UndoStack& undo = document.undoStack();
        const std::size_t mark = undo.depth();
        std::string on;
        for (const NodeRef& text : texts) {
            const TextPlace place = document.textPlace(text);
            const BLPoint start = place.apply(0.0, 0.0);
            const NodeRef curve = chosen.valid() ? chosen : document.nearestFreeCurve(start);
            if (!curve.valid()) {
                if (on.empty()) {
                    return "Draw a curve first: every one here has a text, or there is none";
                }
                break;
            }
            document.putTextOnPath(text, document.textOnPathAt(curve, start));
            on = document.itemLabel(curve);
        }
        if (undo.depth() > mark + 1) {
            undo.mergeSince(mark, "Text To Path");
        }
        return "On the curve of " + on;
    }

    const std::vector<std::string>& TextController::animationCommands() {
        static const std::vector<std::string> commands = [] {
            std::vector<std::string> made;
            for (const TextAnimationPreset& preset : textAnimationPresets()) {
                made.push_back("text.animate." + preset.id);
            }
            made.push_back("text.animate.animator");
            return made;
        }();
        return commands;
    }

    std::string TextController::animate(const std::vector<NodeRef>& texts, const std::string& preset, const std::string& label) {
        SketchDocument& document = context_.document;
        const std::vector<NodeRef> made = document.animateTexts(texts, preset);
        if (preset.empty()) {
            return "Text animator added: set its range and what it changes in the Node panel";
        }
        const jitnodes::Node& keyed = document.node(made.front());
        for (const std::string& name : keyed.floatNames()) {
            const std::vector<jitnodes::Keyframe>& keys = keyed.keyframes(name);
            if (!keys.empty() && (preset != "typewriter" || name == "reveal")) {
                const auto frame = [&document](double time) { return std::to_string(std::lround(time * document.frameRate())); };
                return label + ": frames " + frame(keys.front().time) + " to " + frame(keys.back().time);
            }
        }
        return label;
    }

    void TextController::toggleView(const char* id, const char* title, const char* said, bool Settings::* setting) {
        commands_.add(*this, id, title, "View", [this, said, setting] {
            context_.settings.*setting = !(context_.settings.*setting);
            settings_.save();
            context_.canvas.style().markDirty();
            context_.model.say(std::string(said) + (context_.settings.*setting ? ": on" : ": off"));
        }).checked = [this, setting] { return context_.settings.*setting; };
    }

    void TextController::registerCommands() {
        const auto text = [this](const char* id, const char* title, std::function<void()> run) -> CommandRegistry::Entry& {
            CommandRegistry::Entry& entry = commands_.add(*this, id, title, "Text", std::move(run));
            entry.enabled = [this] { return !texts().empty() && context_.canvas.canEditArtwork(); };
            return entry;
        };
        text("text.edit", "Edit the text", [this] { edit(); });
        text("text.font", "Pick the text's font", [this] { act([this](const std::vector<NodeRef>& texts) {
            onFontRequested(*this, texts);
            return std::string("Font: type to search, the arrow keys try one, Enter keeps it, Esc puts it back");
        }); }).bindings = {{"canvas", vkLetterT, kmCtrl}, {"graph", vkLetterT, kmCtrl}};
        text("text.style", "Next style: regular, bold, italic, bold italic", [this] {
            act([this](const std::vector<NodeRef>& texts) { return nextStyle(texts); });
        });
        text("text.align", "Next alignment: left, centre, right, justify", [this] {
            act([this](const std::vector<NodeRef>& texts) { return nextAlignment(texts); });
        });
        text("text.fill", "Fill the text with the next swatch", [this] {
            act([this](const std::vector<NodeRef>& texts) { return nextFill(texts); });
        });
        text("text.toPath", "Put the text on a curve, or detach it", [this] {
            act([this](const std::vector<NodeRef>& texts) { return toggleOnPath(texts); });
        }).label = [this] {
            const std::vector<NodeRef> found = texts();
            const bool on = std::any_of(found.begin(), found.end(), [this](const NodeRef& each) { return context_.document.isPathText(each); });
            return std::string(on ? "Detach" : "To path");
        };
        text("text.toOutlines", "Convert the text to outlines", [this] {
            act([this](const std::vector<NodeRef>& texts) {
                const std::size_t count = context_.document.convertTextsToOutlines(texts);
                if (count == 0) {
                    return std::string("The text draws nothing to make outlines of");
                }
                return count == 1 ? std::string("Converted to outlines") : std::to_string(count) + " texts converted to outlines";
            });
        });
        text("text.clearKerning", "Clear the text's kerning", [this] {
            act([this](const std::vector<NodeRef>& texts) {
                context_.document.clearTextKerning(texts);
                return std::string("Kerning cleared");
            });
        });
        for (const TextAnimationPreset& preset : textAnimationPresets()) {
            text(("text.animate." + preset.id).c_str(), preset.label.c_str(), [this, preset] {
                act([this, &preset](const std::vector<NodeRef>& texts) { return animate(texts, preset.id, preset.label); });
            });
        }
        text("text.animate.animator", "Text animator", [this] {
            act([this](const std::vector<NodeRef>& texts) { return animate(texts, std::string(), std::string()); });
        });
        toggleView("view.kerning", "Kerning ticks on the selected texts", "Kerning ticks", &Settings::showKerning);
        toggleView("view.typographyGuides", "Typography guides on the selected texts", "Typography guides", &Settings::showTypeGuides);
    }

}
