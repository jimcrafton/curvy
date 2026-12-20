#include "curvy/ui/timeline/animlayerscontroller.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/panelscontroller.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <jitnodes/graph/animLayers.h>
#include <newui/keyboard_constants.h>

#include <algorithm>
#include <cstdio>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr std::chrono::milliseconds kFlashTime(1600);

        const char* const kColourNames[] = {"Blue", "Green", "Red", "Orange", "Purple", "Cyan", "Pink", "Lime"};

        std::string modeTitle(jitnodes::AnimLayerMode mode) {
            const char* const names[] = {"Auto", "Replace", "Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Screen", "Overlay"};
            return names[static_cast<int>(mode)];
        }

        void drawText(BLContext& ctx, const std::string& text, double x, double baseline, float size, BLRgba32 colour) {
            const Font font = uiFont(size);
            const BLFont* blFont = font.blFont();
            if (blFont != nullptr && blFont->is_valid()) {
                ctx.set_fill_style(colour);
                ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baseline)), *blFont, text.c_str(), text.size());
            }
        }

        double textWidth(const std::string& text, float size) {
            return double(uiFont(size).measureText(text).width);
        }
    }

    AnimLayersController::AnimLayersController(WorkspaceContext& context, PanelsController& panels, TimelineView& timeline, AnimLayersPanel& panel,
                                               AnimLayersCard& card)
        : context_(context), panels_(panels), timeline_(timeline), panel_(panel), card_(card) {
        SketchDocument& document = context_.document;
        connect(document.onGraphChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(document.onTimeMoved, [this](GraphDocument&) {
            panel_.list().refresh();   // a keyed weight's value
            if (card_.isOpen()) {
                card_.list().refresh();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(document.onAutoKeyChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.model.onChanged, [this](Model&) {
            if (context_.model.documentOpen() != documentOpen_) {
                documentOpen_ = context_.model.documentOpen();
                if (!documentOpen_) {
                    card_.close();
                }
                refresh();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        for (AnimLayerList* list : {&panel_.list(), &card_.list()}) {
            connect(list->onMessage, [this](AnimLayerList&, const std::string& text) {
                say(text);
                return SyncReturn(SyncReturn::Handled);
            });
            connect(list->onCommand, [this](AnimLayerList&, const std::string& command) {
                context_.commands.run(command);
                return SyncReturn(SyncReturn::Handled);
            });
            connect(list->onMenuRequested, [this](AnimLayerList&, const Point& screen) {
                panels_.presentMenu(menuEntries(), screen);
                return SyncReturn(SyncReturn::Handled);
            });
        }
        connect(card_.list().onChosen, [this](AnimLayerList&) {
            card_.close();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(timeline_.onAction, [this](TimelineView&, TimelineView::Action action) {
            if (action == TimelineView::Action::ChooseLayer) {
                toggleCard();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.canvas.onMouseDown, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (card_.isOpen() && !card_.contains(pt)) {   // a press on the card goes to the card, not the canvas
                card_.close();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    void AnimLayersController::beforeDestruction() {
        context_.loop.cancelPosts(this);
        flashTimer_ = RunLoop::kInvalidTimerHandle;
        Controller::beforeDestruction();
    }

    void AnimLayersController::registerCommands(CommandRegistry& commands) {
        const auto add = [this, &commands](const char* id, const char* title, std::function<bool(AnimLayersController&)> run) {
            CommandRegistry::Entry& entry = commands.add(*this, id, title, "Animation layers", [this, run = std::move(run)] { run(*this); });
            entry.enabled = [this] { return context_.model.documentOpen(); };
        };
        add("layers.add", "New animation layer above the active one (it becomes active)", [](AnimLayersController& c) { return c.addLayer(); });
        add("layers.remove", "Delete the active animation layer and its animation", [](AnimLayersController& c) { return c.removeLayer(); });
        add("layers.mergeDown", "Merge the active animation layer into the one below", [](AnimLayersController& c) { return c.mergeDown(); });
        add("layers.bake", "Bake the active animation layer and those below it into the Base", [](AnimLayersController& c) { return c.bake(); });
        add("layers.next", "Make the animation layer above the active one active", [](AnimLayersController& c) { return c.stepActive(1); });
        add("layers.previous", "Make the animation layer below the active one active", [](AnimLayersController& c) { return c.stepActive(-1); });
        add("layers.toggleMute", "Mute / unmute the active animation layer", [](AnimLayersController& c) { return c.toggleMute(); });
        add("layers.toggleSolo", "Solo / unsolo the active animation layer", [](AnimLayersController& c) { return c.toggleSolo(); });
        add("layers.toggleLock", "Lock / unlock the active animation layer", [](AnimLayersController& c) { return c.toggleLock(); });
    }

    void AnimLayersController::say(const std::string& text) {
        context_.model.say(text);
    }

    bool AnimLayersController::attempt(const std::string& done, const std::function<void()>& edit) {
        if (!context_.model.documentOpen()) {
            return false;
        }
        try {
            edit();
        } catch (const std::exception& problem) {
            context_.model.sayRefused(problem.what());
            refresh();
            return false;
        }
        if (!done.empty()) {
            say(done);
        }
        refresh();
        return true;
    }

    bool AnimLayersController::needLayer() {
        if (context_.document.activeAnimLayer() == 0) {
            context_.model.sayRefused("The Base is active: pick an animation layer first");
            return false;
        }
        return true;
    }

    bool AnimLayersController::addLayer() {
        SketchDocument& document = context_.document;
        std::uint32_t made = 0;
        const bool ok = attempt("", [&] { made = document.addAnimLayerAbove(document.activeAnimLayer(), "Layer"); });
        if (ok) {
            say("Added layer " + document.animLayerName(made) + "; keys go to it");
        }
        return ok;
    }

    bool AnimLayersController::removeLayer() {
        if (!needLayer()) {
            return false;
        }
        const std::uint32_t id = context_.document.activeAnimLayer();
        const std::string name = context_.document.animLayerName(id);
        return attempt("Deleted layer " + name + "; keys go to the Base", [&] { context_.document.removeAnimLayer(id); });
    }

    bool AnimLayersController::mergeDown() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const std::uint32_t id = document.activeAnimLayer();
        const std::string name = document.animLayerName(id);
        SketchDocument::MergeResult result;
        const bool ok = attempt("", [&] { result = document.mergeAnimLayer(id); });
        if (ok) {
            say("Merged " + name + " into " + document.animLayerName(result.into) + ": " + std::to_string(result.params) + " parameters, " +
                std::to_string(result.everyFrame) + " keyed on every frame");
        }
        return ok;
    }

    bool AnimLayersController::bake() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const std::uint32_t id = document.activeAnimLayer();
        const std::string name = document.animLayerName(id);
        SketchDocument::MergeResult result;
        const bool ok = attempt("", [&] { result = document.bakeAnimLayer(id); });
        if (ok) {
            say("Baked " + name + " into the Base: " + std::to_string(result.params) + " parameters, " + std::to_string(result.everyFrame) +
                " keyed on every frame");
        }
        return ok;
    }

    bool AnimLayersController::stepActive(int delta) {
        SketchDocument& document = context_.document;
        std::vector<std::uint32_t> order = {0};   // bottom first, the Base below everything
        for (const jitnodes::AnimLayer& layer : document.animLayers()) {
            order.push_back(layer.id);
        }
        const auto at = std::find(order.begin(), order.end(), document.activeAnimLayer());
        const long index = long(at - order.begin()) + delta;
        if (index < 0 || index >= long(order.size())) {
            say(delta > 0 ? "The top layer is active already" : "The Base is active already");
            return false;
        }
        const std::uint32_t next = order[std::size_t(index)];
        return attempt(next == 0 ? std::string("Keys and edits go to the Base") : "Keying layer " + document.animLayerName(next),
                       [&] { document.setActiveAnimLayer(next); });
    }

    bool AnimLayersController::toggleMute() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const jitnodes::AnimLayer* layer = document.findAnimLayer(document.activeAnimLayer());
        const bool on = !layer->muted;
        return attempt(std::string(on ? "Muted " : "Unmuted ") + layer->name, [&, id = layer->id] { document.setAnimLayerMuted(id, on); });
    }

    bool AnimLayersController::toggleSolo() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const jitnodes::AnimLayer* layer = document.findAnimLayer(document.activeAnimLayer());
        const bool on = !layer->solo;
        return attempt(std::string(on ? "Soloed " : "Unsoloed ") + layer->name, [&, id = layer->id] { document.setAnimLayerSolo(id, on); });
    }

    bool AnimLayersController::toggleLock() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const jitnodes::AnimLayer* layer = document.findAnimLayer(document.activeAnimLayer());
        const bool on = !layer->locked;
        return attempt(std::string(on ? "Locked " : "Unlocked ") + layer->name, [&, id = layer->id] { document.setAnimLayerLocked(id, on); });
    }

    bool AnimLayersController::duplicateLayer() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        std::uint32_t made = 0;
        const bool ok = attempt("", [&] { made = document.duplicateAnimLayer(document.activeAnimLayer()); });
        if (ok) {
            say("Duplicated as " + document.animLayerName(made));
        }
        return ok;
    }

    bool AnimLayersController::selectLayerKeys() {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        const std::uint32_t id = document.activeAnimLayer();
        const std::vector<KeyRef> keys = document.animLayerKeys(id);
        onSelectKeys(*this, keys);
        say(std::to_string(keys.size()) + (keys.size() == 1 ? " key" : " keys") + " on " + document.animLayerName(id) + " selected");
        return !keys.empty();
    }

    bool AnimLayersController::setColour(std::uint32_t colour) {
        if (!needLayer()) {
            return false;
        }
        SketchDocument& document = context_.document;
        return attempt("", [&] { document.setAnimLayerColour(document.activeAnimLayer(), colour); });
    }

    std::vector<PanelMenuEntry> AnimLayersController::menuEntries() {
        SketchDocument& document = context_.document;
        const std::uint32_t active = document.activeAnimLayer();
        std::vector<PanelMenuEntry> entries;
        const auto line = [&entries](const std::string& text, std::function<void()> run, const std::string& command = std::string()) {
            PanelMenuEntry entry;
            entry.text = text;
            entry.run = std::move(run);
            entry.command = command;
            entries.push_back(std::move(entry));
        };
        const auto separator = [&entries]() {
            PanelMenuEntry entry;
            entry.separator = true;
            entries.push_back(entry);
        };
        if (active == 0) {
            line("The Base is active: pick a layer", [] {});
            return entries;
        }
        line("Merge down", [this] { mergeDown(); }, "layers.mergeDown");
        line("Bake into Base", [this] { bake(); }, "layers.bake");
        separator();
        line("Rename...", [this, active] {
            AnimLayerList& list = card_.isOpen() ? card_.list() : panel_.list();
            list.beginRename(active);
        });
        line("Duplicate layer", [this] { duplicateLayer(); });
        line("Select keys on this layer", [this] { selectLayerKeys(); });
        separator();
        const std::vector<std::uint32_t>& colours = animLayerColourSet();
        const std::uint32_t current = document.animLayerColour(active);
        for (std::size_t i = 0; i < colours.size(); ++i) {
            const std::uint32_t colour = colours[i];
            PanelMenuEntry entry;
            entry.text = std::string("Colour: ") + kColourNames[i % (sizeof(kColourNames) / sizeof(kColourNames[0]))];
            entry.checked = colour == current;
            entry.run = [this, colour] { setColour(colour); };
            entries.push_back(std::move(entry));
        }
        return entries;
    }

    void AnimLayersController::toggleCard() {
        if (card_.isOpen()) {
            card_.close();
            return;
        }
        if (!context_.model.documentOpen()) {
            return;
        }
        Button& chooser = timeline_.layerChooser();
        const Point at = chooser.mapTo(context_.canvas, Point(0.0f, 0.0f));
        const float bottom = (std::min)(at.y, context_.canvas.bounds().height()) - 4.0f;
        card_.open(Point(at.x, bottom));
    }

    std::string AnimLayersController::badgeText() const {
        const SketchDocument& document = context_.document;
        const std::uint32_t active = document.activeAnimLayer();
        const jitnodes::AnimLayer* layer = active != 0 ? document.findAnimLayer(active) : nullptr;
        if (layer == nullptr) {
            return {};
        }
        return "\xE2\x97\x8F Keying layer " + layer->name + " (" + modeTitle(layer->mode) + ")" + (layer->locked ? ", locked" : "");
    }

    void AnimLayersController::refresh() {
        SketchDocument& document = context_.document;
        const bool open = context_.model.documentOpen();
        panel_.refresh();
        if (card_.isOpen()) {
            card_.refresh();
        }
        const std::uint32_t active = open ? document.activeAnimLayer() : 0;
        const jitnodes::AnimLayer* layer = active != 0 ? document.findAnimLayer(active) : nullptr;
        if (layer != nullptr) {
            timeline_.showLayer(layer->name, document.animLayerColour(active), layer->locked);
            context_.model.setLayerHint("Keying " + layer->name + (layer->locked ? " (locked)" : ""));
        } else {
            timeline_.showLayer("Base", std::nullopt, false);
            context_.model.setLayerHint({});
        }
        const std::string targets = std::to_string(active) + (layer != nullptr && layer->locked ? "L" : "") + (document.autoKey() ? "A" : "") +
                                    (layer != nullptr ? std::to_string(document.animLayerColour(active)) : std::string());
        if (targets != targets_) {
            targets_ = targets;
            onTargetsChanged(*this);
        }
        context_.canvas.style().markDirty();
    }

    void AnimLayersController::flashRefusal(const std::string& message) {
        const std::size_t colon = message.rfind(": ");
        flash_ = "\xE2\x8A\x98 " + (colon == std::string::npos ? message : message.substr(colon + 2));   // ⊘
        const Rect client = context_.canvas.getClientBounds();
        flashAt_ = context_.canvas.pointer().value_or(Point(client.width() * 0.5f, client.height() * 0.5f));
        if (context_.loop.isRunning()) {
            if (flashTimer_ != RunLoop::kInvalidTimerHandle) {
                context_.loop.cancelDelayed(flashTimer_);
            }
            flashTimer_ = context_.loop.postDelayed(this, kFlashTime, [this]() {
                flash_.clear();
                flashTimer_ = RunLoop::kInvalidTimerHandle;
                context_.canvas.style().markDirty();
                return false;
            });
        }
        context_.canvas.style().markDirty();
    }

    void AnimLayersController::paintCanvasCue(BLContext& ctx) {
        if (!context_.model.documentOpen()) {
            return;
        }
        SketchDocument& document = context_.document;
        const Rect client = context_.canvas.getClientBounds();
        const Theme& theme = Theme::current();
        const std::uint32_t active = document.activeAnimLayer();
        ctx.save();
        if (active != 0 && document.findAnimLayer(active) != nullptr) {
            const std::uint32_t colour = document.animLayerColour(active);
            ctx.set_stroke_style(BLRgba32(Theme::argb(colour, 140)));
            ctx.set_stroke_width(2.0);
            ctx.stroke_rect(BLRect(double(client.left()) + 1.0, double(client.top()) + 1.0, double(client.width()) - 2.0, double(client.height()) - 2.0));
            const std::string text = badgeText();
            const double inset = context_.canvas.rulersVisible() ? 26.0 : 10.0;
            const double width = textWidth(text, 11.0f) + 16.0;
            const BLRoundRect badge(double(client.left()) + inset, double(client.top()) + inset - 2.0, width, 20.0, 10.0);
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface, 224)));
            ctx.fill_round_rect(badge);
            ctx.set_stroke_style(BLRgba32(Theme::argb(colour)));
            ctx.set_stroke_width(1.0);
            ctx.stroke_round_rect(badge);
            drawText(ctx, text, badge.x + 8.0, badge.y + 14.0, 11.0f, BLRgba32(Theme::argb(colour)));
        }
        if (!flash_.empty()) {
            const double width = textWidth(flash_, 11.0f) + 16.0;
            double x = double(flashAt_.x) + 16.0;
            double y = double(flashAt_.y) + 12.0;
            x = (std::min)(x, double(client.width()) - width - 4.0);
            y = (std::min)(y, double(client.height()) - 26.0);
            const BLRoundRect box(x, y, width, 22.0, 3.0);
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface, 240)));
            ctx.fill_round_rect(box);
            ctx.set_stroke_style(BLRgba32(Theme::argb(theme.danger)));
            ctx.set_stroke_width(1.0);
            ctx.stroke_round_rect(box);
            drawText(ctx, flash_, x + 8.0, y + 15.0, 11.0f, BLRgba32(Theme::argb(theme.danger)));
        }
        ctx.restore();
    }

}
