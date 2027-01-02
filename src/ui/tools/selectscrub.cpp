#include "curvy/ui/tools/selectscrub.h"

#include "curvy/document/gradientedit.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/tools/selecttool.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/runloop.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <limits>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kChipHeight = 24.0f;
        constexpr float kChipPad = 8.0f;
        constexpr float kKeySize = 18.0f;
        constexpr float kChipOffset = 20.0f;
        constexpr float kCardWidth = 250.0f;
        constexpr float kCardHeight = 50.0f;
        constexpr float kCardMargin = 4.0f;
        constexpr float kTrackInset = 12.0f;
        constexpr float kTrackTop = 34.0f;
        constexpr float kTrackHeight = 6.0f;
        constexpr float kThumbRadius = 7.0f;
        constexpr int kFontRowsAround = 2;   // the current font has this many above and below it
        constexpr float kFontRow = 24.0f;
        constexpr float kFontHead = 30.0f;
        constexpr double kGapReach = 7.0;    // pixels
        constexpr double kTextReach = 4.0;
        constexpr float kStrokeReach = 1.0f;

        // Keeps [at, at + size) inside [0, limit) with a margin; when it cannot fit, its start stays at the margin.
        float clampedStart(float at, float size, float limit) {
            return std::max(kCardMargin, std::min(at, limit - size - kCardMargin));
        }

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        std::uint32_t vkOf(char key) {
            if (key >= 'A' && key <= 'Z') {
                return std::uint32_t(vkLetterA) + std::uint32_t(key - 'A');
            }
            if (key >= '0' && key <= '9') {
                return std::uint32_t(vkNumber0) + std::uint32_t(key - '0');
            }
            return 0;
        }

        std::string lowered(std::string text) {
            for (char& c : text) {
                c = char(std::tolower(static_cast<unsigned char>(c)));
            }
            return text;
        }

        const char* partName(ShapePart part) {
            switch (part) {
                case ShapePart::Outline:
                    return "Outline";
                case ShapePart::Gap:
                    return "Between characters";
                case ShapePart::Glyph:
                    return "Text";
                default:
                    return "Fill";
            }
        }

        // Which transform a move / rotate / scale entry writes, as the hint says it: " (object)", " (local)", or nothing.
        std::string transformNote(const ScrubEntry& entry) {
            switch (entry.transform) {
                case ScrubEntry::Transform::Object:
                    return " (object)";
                case ScrubEntry::Transform::Local:
                    return " (local)";
                case ScrubEntry::Transform::None:
                    break;
            }
            return std::string();
        }

        // The handles' colour for a transform entry (Object mode's, else the accent); 0 for any other entry.
        std::uint32_t transformColor(const ScrubEntry& entry) {
            const Theme& theme = Theme::current();
            switch (entry.transform) {
                case ScrubEntry::Transform::Object:
                    return theme.objectMode;
                case ScrubEntry::Transform::Local:
                    return theme.accent;
                case ScrubEntry::Transform::None:
                    break;
            }
            return 0;
        }

        void text(BLContext& ctx, const Font& font, float x, float y, const std::string& value) {
            BLFont* blFont = font.blFont();
            if (blFont != nullptr && blFont->is_valid()) {
                newui::fillText(ctx, newui::pixelSnappedText(ctx, BLPoint(double(x), double(y))), *blFont, value);
            }
        }

    }

    SelectScrub::SelectScrub(const ToolContext& context) : context_(context), flash_(context) {}

    SelectScrub::~SelectScrub() {
        stopRest();
        showPointer();
    }

    double SelectScrub::travel(const Point& view) const {
        const double sensitivity = double(context_.settings.scrubSensitivity) / 100.0;
        return sensitivity * (context_.settings.scrubAxis == Settings::ScrubAxis::Vertical ? -double(view.y) : double(view.x));
    }

    void SelectScrub::hidePointer() {
        UIInputManager& input = UIInputManager::instance();
        if (pointerHidden_ || input.pointerHidden()) {
            return;
        }
        pointerBefore_ = input.pointerScreenPosition();
        input.hidePointer();
        pointerHidden_ = true;
    }

    void SelectScrub::showPointer() {
        if (!pointerHidden_) {
            return;
        }
        pointerHidden_ = false;
        UIInputManager& input = UIInputManager::instance();
        input.setPointerScreenPosition(pointerBefore_);
        input.showPointer();
    }

    bool SelectScrub::mayShow() const {
        return context_.settings.scrubKeys && context_.documentOpen() && !context_.graphShown() && !context_.menuOpen() &&
               (!sheet_.valid() || sheetSelected(sheet_));
    }

    bool SelectScrub::sheetSelected(const NodeRef& sheet) const {
        const std::vector<NodeRef>& items = context_.selection.items();
        return items.size() == 1 && items.front() == sheet && (context_.document.isArtboard(sheet) || context_.document.isCamera(sheet));
    }

    NodeRef SelectScrub::cameraUnder(const Point& view) const {
        const std::optional<CameraFrame> under = context_.canvas.cameraAt(view);
        return under && sheetSelected(under->camera) ? under->camera : NodeRef();
    }

    NodeRef SelectScrub::artboardUnder(const Point& view, bool overShape) const {
        std::optional<NodeRef> under = context_.canvas.artboardNameAt(view);
        if (!under && !overShape) {
            under = context_.document.artboardAt(context_.canvas.toDocument(view));
        }
        return under && sheetSelected(*under) ? *under : NodeRef();
    }

    std::vector<ScrubEntry> SelectScrub::readEntries() const {
        if (!node_.valid() || !context_.document.hasNode(node_)) {
            return {};
        }
        if (sheet_.valid()) {
            return scrubEntriesOf(context_.document, node_);
        }
        std::vector<ScrubEntry> entries = scrubEntries(context_.document, node_, part_, mode_);
        for (ScrubEntry& entry : entries) {
            if (entry.channel == ScrubEntry::Channel::Stop) {
                entry.chooseStop(context_.document, context_.gradientFocus != nullptr ? context_.gradientFocus->stop() : 0);
            }
        }
        if (part_ == ShapePart::Gap) {
            for (ScrubEntry& entry : entries) {
                if (entry.channel == ScrubEntry::Channel::Kerning) {
                    entry.character = character_;
                }
            }
        }
        return entries;
    }

    bool SelectScrub::covers(const ShapeHit& hit, const NodeRef& text) {
        SketchDocument& document = context_.document;
        const jitnodes::GeometryHandle artwork = context_.canvas.artwork();
        if (artwork == nullptr) {
            return false;
        }
        if (artwork == coveredIn_ && hit.key == coveredBy_ && text == coveredText_) {
            return covered_;
        }
        coveredIn_ = artwork;
        coveredBy_ = hit.key;
        coveredText_ = text;
        covered_ = true;
        const std::uint32_t scope = document.textNodeOf(text).scope;
        for (std::size_t i = artwork->shapes().size(); i > hit.shape && covered_; --i) {
            covered_ = document.nodeForShapeKey(std::string(artwork->shapes()[i - 1].key)).scope != scope;
        }
        return covered_;
    }

    SelectScrub::TextTarget SelectScrub::textUnder(const Point& view, const std::optional<ShapeHit>& hit) {
        SketchDocument& document = context_.document;
        const BLPoint at = context_.canvas.toDocument(view);
        const double zoom = double(context_.canvas.zoom());
        const NodeRef text = document.textAt(at, kTextReach / zoom);
        if (!text.valid()) {
            return {};
        }
        if (const NodeRef isolated = context_.selection.isolation(); isolated.valid()) {
            NodeRef up = text;
            while (up.valid() && up != isolated) {
                up = document.parentOfScope(up.scope);
            }
            if (!up.valid()) {
                return {};
            }
        }
        if (hit.has_value() && !hit->key.empty()) {
            if (covers(*hit, text)) {
                return {};
            }
            if (document.nodeForShapeKey(hit->key).scope == document.textNodeOf(text).scope &&
                context_.canvas.partAt(*hit, view, kStrokeReach) == ShapePart::Outline) {
                return {};   // on its stroke
            }
        }
        const TextPlace place = document.textPlace(text);
        const auto [x, y] = place.back(at);
        const double scale = zoom * place.scale();
        const TextLayout layout = textLayoutOf(document.node(document.textNodeOf(text)));
        const TextCarets carets(layout);
        if (const TextCarets::Gap* gap = carets.gapAt(BLPoint(x, y), kGapReach / scale); gap != nullptr && gap->line < layout.shown) {
            return {text, ShapePart::Gap, gap->character};
        }
        if (const TextCarets::Letter* letter = carets.letterAt(BLPoint(x, y)); letter != nullptr && letter->line < layout.shown) {
            return {text, ShapePart::Glyph, letter->first};
        }
        return {};
    }

    NodeRef SelectScrub::textAt(const Point& view) {
        const std::optional<ShapeHit> hit = context_.canvas.shapeAt(view);
        if (const NodeRef text = textUnder(view, hit).text; text.valid()) {
            return text;
        }
        if (!hit.has_value() || hit->key.empty()) {
            return kNoNode;
        }
        const std::vector<NodeRef> texts = context_.document.textsAmong({context_.document.nodeForShapeKey(hit->key)});
        return texts.empty() ? kNoNode : texts.front();
    }

    std::string SelectScrub::targetName() const {
        if (sheet_.valid()) {
            return context_.document.isCamera(sheet_) ? "Camera" : "Artboard";
        }
        return partName(part_);
    }

    void SelectScrub::restartRest() {
        stopRest();
        RunLoop& loop = RunLoop::current();
        if (loop.isRunning()) {
            timer_ = loop.postDelayed(this, std::chrono::milliseconds(restMs), [this]() {
                timer_ = 0;
                settle();
                return true;
            });
        }
    }

    void SelectScrub::stopRest() {
        if (timer_ != 0) {
            RunLoop::current().cancelDelayed(timer_);
            timer_ = 0;
        }
    }

    void SelectScrub::hover(const Point& view) {
        if (scrubbing_) {
            return;
        }
        pointer_ = view;
        if (!mayShow()) {
            hide();
            return;
        }
        const std::optional<ShapeHit> hit = pickableShapeAt(context_, view);
        NodeRef sheet = cameraUnder(view);
        const TextTarget text = sheet.valid() ? TextTarget() : textUnder(view, hit);
        const ShapePart part = text.text.valid()                                       ? text.part
                               : !sheet.valid() && hit.has_value() && !hit->key.empty() ? context_.canvas.partAt(*hit, view)
                                                                                        : ShapePart::None;
        if (!sheet.valid() && part == ShapePart::None) {
            sheet = artboardUnder(view, hit.has_value());
        }
        if (part == ShapePart::None && !sheet.valid()) {
            hide();
            return;
        }
        const std::string key = sheet.valid() || text.text.valid() ? std::string() : hit->key;
        if (key == shapeKey_ && part == part_ && sheet == sheet_ && text.text == text_) {
            const bool sameCharacter = text.character == character_;
            character_ = text.character;
            if (chip_ && (mode_ != context_.selection.transformMode() || !sameCharacter)) {
                settle();   // the mode changed while the chip showed, or it is another letter of the text
            } else if (chip_) {
                context_.canvas.style().markDirty();   // the chip follows the pointer
            }
            return;
        }
        shapeKey_ = key;
        shape_ = key.empty() ? 0 : hit->shape;
        part_ = part;
        sheet_ = sheet;
        text_ = text.text;
        character_ = text.character;
        chip_ = false;
        entries_.clear();
        context_.canvas.style().markDirty();
        restartRest();
    }

    void SelectScrub::settle() {
        if (scrubbing_ || !hasTarget() || !mayShow()) {
            return;
        }
        node_ = sheet_.valid() ? sheet_ : text_.valid() ? context_.document.textNodeOf(text_) : context_.document.nodeForShapeKey(shapeKey_);
        mode_ = context_.selection.transformMode();
        entries_ = readEntries();
        chip_ = !entries_.empty();
        context_.canvas.style().markDirty();
    }

    void SelectScrub::hide() {
        stopRest();
        if (chip_ || hasTarget()) {
            context_.canvas.style().markDirty();
        }
        chip_ = false;
        part_ = ShapePart::None;
        sheet_ = NodeRef();
        text_ = NodeRef();
        coveredIn_ = nullptr;
        shapeKey_.clear();
        node_ = NodeRef();
        entries_.clear();
    }

    const ScrubEntry* SelectScrub::entryFor(const ToolKeyEvent& key) const {
        for (const ScrubEntry& entry : entries_) {
            if (vkOf(entry.key) == key.vk) {
                return &entry;
            }
        }
        return nullptr;
    }

    bool SelectScrub::claims(const ToolKeyEvent& key) const {
        if (scrubbing_) {
            return true;   // nothing else runs while a key is held for a scrub
        }
        if (!chip_ || !mayShow() || (key.mask & (kmCtrl | kmAlt)) != 0) {
            return false;
        }
        const ScrubEntry* entry = entryFor(key);
        return entry != nullptr && !entry->expression;
    }

    bool SelectScrub::keyDown(const ToolKeyEvent& key) {
        if (scrubbing_) {
            if (key.vk == vkEscape) {
                finish(false);
                context_.say(scrubbed_.label + " put back");
            }
            return true;
        }
        if (!claims(key)) {
            const ScrubEntry* entry = chip_ ? entryFor(key) : nullptr;
            if (entry != nullptr && entry->expression && (key.mask & (kmCtrl | kmAlt)) == 0) {
                context_.say(entry->label + " is driven by an expression, so it is not scrubbed");
            }
            return false;
        }
        const ScrubEntry& entry = *entryFor(key);
        if (!entry.refusal.empty()) {
            context_.say(entry.refusal);
            return true;
        }
        heldVk_ = key.vk;
        heldSince_ = std::chrono::steady_clock::now();
        begin(entry);
        return true;
    }

    bool SelectScrub::keyUp(const ToolKeyEvent& key) {
        if (!scrubbing_ || key.vk != heldVk_) {
            return false;
        }
        const bool tapped = scrubbed_.channel == ScrubEntry::Channel::Font && value_ == startValue_ &&
                            std::chrono::steady_clock::now() - heldSince_ < std::chrono::milliseconds(tapMs);
        finish(!tapped);
        if (tapped && context_.runKey) {
            context_.runKey(key.vk);
        }
        return true;
    }

    void SelectScrub::begin(const ScrubEntry& entry) {
        stopRest();
        flash_.hide();
        SketchDocument& document = context_.document;
        scrubbed_ = entry;
        anchor_ = pointer_;
        startValue_ = value_ = raw_ = scrubValue(document, entry);
        startColor_ = entry.isColor() ? scrubColor(document, entry).toHSV() : HSVColor();
        before_ = document.snapshotGraph();
        drag_.start(float(travel(pointer_)), startValue_);
        scrubbing_ = true;
        hidePointer();
        context_.say(targetName() + ": " + entry.label + transformNote(entry) + " " + entry.format(value_) +
                     std::string(context_.settings.scrubAxis == Settings::ScrubAxis::Vertical ? " - move up or down" : " - move sideways") +
                     ", Shift snaps, release keeps, Esc puts it back");
        context_.canvas.style().markDirty();
    }

    void SelectScrub::move(const Point& view, std::uint32_t keys) {
        pointer_ = view;
        if (!scrubbing_) {
            return;
        }
        const double lowest = scrubbed_.minimum.value_or(-std::numeric_limits<double>::max());
        const double highest = scrubbed_.maximum.value_or(std::numeric_limits<double>::max());
        if (const std::optional<double> moved = drag_.move(float(travel(view)), 0, scrubbed_.rate, lowest, highest)) {
            raw_ = *moved;
        }
        const double value = scrubbed_.fit(raw_, (keys & kmShift) != 0);
        if (value != value_) {
            value_ = value;
            context_.document.setScrubValueLive(scrubbed_, value_, startColor_);
        }
        context_.canvas.style().markDirty();
    }

    void SelectScrub::finish(bool keep) {
        if (!scrubbing_) {
            return;
        }
        scrubbing_ = false;
        drag_.stop();
        showPointer();
        SketchDocument& document = context_.document;
        if (keep) {
            document.commitGraphEdit(before_, "Scrub " + scrubbed_.label);
            context_.say(scrubbed_.label + " " + scrubbed_.format(value_));
            if (scrubbed_.channel == ScrubEntry::Channel::Kerning) {
                flash_.show(text_, character_);
            }
        } else if (value_ != startValue_) {
            document.restoreGraph(before_);
            value_ = startValue_;
        }
        before_ = jitnodes::GraphSnapshot();
        if (chip_ && node_.valid() && document.hasNode(node_)) {
            entries_ = readEntries();
        }
        context_.canvas.style().markDirty();
    }

    void SelectScrub::cancel() {
        finish(false);
        hide();
    }

    void SelectScrub::paint(BLContext& ctx) const {
        flash_.paint(ctx);
        if (!hasTarget() || (!scrubbing_ && (!chip_ || !mayShow()))) {
            return;
        }
        paintPart(ctx);
        if (scrubbing_) {
            paintCard(ctx);
        } else {
            paintChip(ctx);
        }
    }

    void SelectScrub::paintPart(BLContext& ctx) const {
        if (sheet_.valid()) {
            return;   // the Select tool outlines the selected artboard or camera
        }
        if (text_.valid()) {
            if (scrubbing_ && (scrubbed_.param == "size" || scrubbed_.param == "leading")) {
                paintTypeGuides(ctx, context_, text_);
            }
            if (part_ == ShapePart::Gap) {
                paintGap(ctx, context_, text_, character_, scrubbing_ && scrubbed_.channel == ScrubEntry::Channel::Kerning);
            } else {
                paintLetter(ctx, context_, text_, character_);
            }
            return;
        }
        const jitnodes::GeometryHandle artwork = context_.canvas.artwork();
        if (artwork == nullptr || shape_ >= artwork->shapes().size() || std::string(artwork->shapes()[shape_].key) != shapeKey_) {
            return;
        }
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        const BLPath path = ShapeGeometry(*artwork).outline(artwork->shapes()[shape_], origin.x, origin.y, double(context_.canvas.zoom()));
        const std::uint32_t amber = Theme::current().highlight;
        if (part_ == ShapePart::Fill) {
            ctx.fill_path(path, rgb(amber, 0x22));
        }
        BLStrokeOptions options;
        options.width = 2.0;
        options.dash_array.append(5.0);
        options.dash_array.append(4.0);
        ctx.set_stroke_options(options);
        ctx.stroke_path(path, rgb(amber));
        ctx.set_stroke_options(BLStrokeOptions());
        ctx.set_stroke_width(1.0);
    }

    void SelectScrub::paintChip(BLContext& ctx) const {
        const Theme& theme = Theme::current();
        const Font font = uiFont(11.0f);
        const bool full = context_.settings.scrubHints == Settings::ScrubHints::Full;
        const std::string title = targetName();

        float width = kChipPad;
        if (full) {
            width += font.measureText(title).width + kChipPad;
        }
        for (const ScrubEntry& entry : entries_) {
            width += kKeySize + 4.0f;
            if (full) {
                width += font.measureText(lowered(entry.label) + transformNote(entry)).width + kChipPad;
            }
        }
        width += kChipPad - 4.0f;

        const Rect client = context_.canvas.getClientBounds();
        float x = pointer_.x + kChipOffset;
        float y = pointer_.y + kChipOffset;
        if (x + width > client.width()) {
            x = pointer_.x - kChipOffset - width;
        }
        if (y + kChipHeight > client.height()) {
            y = pointer_.y - kChipOffset - kChipHeight;
        }

        ctx.set_fill_style(rgb(theme.bgSurface, 0xF0));
        ctx.fill_round_rect(BLRoundRect(double(x), double(y), double(width), double(kChipHeight), 6.0));
        ctx.set_stroke_width(1.0);
        ctx.stroke_round_rect(BLRoundRect(double(x) + 0.5, double(y) + 0.5, double(width) - 1.0, double(kChipHeight) - 1.0, 6.0), rgb(theme.border));

        const float baseline = y + 16.0f;
        float at = x + kChipPad;
        if (full) {
            ctx.set_fill_style(rgb(theme.highlight));
            text(ctx, font, at, baseline, title);
            at += font.measureText(title).width + kChipPad;
        }
        for (const ScrubEntry& entry : entries_) {
            const std::uint32_t alpha = entry.expression || !entry.refusal.empty() ? 0x70 : 0xFF;
            const float top = y + (kChipHeight - kKeySize) * 0.5f;
            const std::uint32_t handles = transformColor(entry);
            ctx.set_fill_style(rgb(theme.slot, alpha));
            ctx.fill_round_rect(BLRoundRect(double(at), double(top), double(kKeySize), double(kKeySize), 4.0));
            ctx.set_stroke_width(handles != 0 ? 2.0 : 1.0);
            ctx.stroke_round_rect(BLRoundRect(double(at) + 0.5, double(top) + 0.5, double(kKeySize) - 1.0, double(kKeySize) - 1.0, 4.0),
                                  rgb(handles != 0 ? handles : theme.border, alpha));
            ctx.set_stroke_width(1.0);
            const std::string key(1, entry.key);
            ctx.set_fill_style(rgb(theme.textPrimary, alpha));
            text(ctx, font, at + (kKeySize - font.measureText(key).width) * 0.5f, baseline, key);
            at += kKeySize + 4.0f;
            if (full) {
                const std::string label = lowered(entry.label) + transformNote(entry);
                ctx.set_fill_style(rgb(entry.expression ? theme.expression : handles != 0 ? handles : theme.textMuted));
                text(ctx, font, at, baseline, label);
                at += font.measureText(label).width + kChipPad;
            }
        }
    }

    std::optional<double> SelectScrub::fraction(double value) const {
        if (scrubbed_.channel == ScrubEntry::Channel::Font || !scrubbed_.minimum.has_value() || !scrubbed_.maximum.has_value() || *scrubbed_.maximum <= *scrubbed_.minimum) {
            return std::nullopt;
        }
        return std::clamp((value - *scrubbed_.minimum) / (*scrubbed_.maximum - *scrubbed_.minimum), 0.0, 1.0);
    }

    Rect SelectScrub::cardBounds() const {
        const Rect client = context_.canvas.getClientBounds();
        const float span = kCardWidth - 2.0f * kTrackInset;
        if (scrubbed_.channel == ScrubEntry::Channel::Font) {
            const float height = kFontHead + kFontRow * float(2 * kFontRowsAround + 1) + 6.0f;
            return Rect(clampedStart(anchor_.x + kChipOffset, kCardWidth, client.width()), clampedStart(anchor_.y + kChipOffset, height, client.height()),
                        kCardWidth, height);
        }
        float x = anchor_.x - kCardWidth * 0.5f;
        float y = anchor_.y - kCardHeight * 0.5f;
        if (const std::optional<double> start = fraction(startValue_)) {
            x = anchor_.x - kTrackInset - span * float(*start);
            y = anchor_.y - kTrackTop - kTrackHeight * 0.5f;
        }
        return Rect(clampedStart(x, kCardWidth, client.width()), clampedStart(y, kCardHeight, client.height()), kCardWidth, kCardHeight);
    }

    std::optional<Point> SelectScrub::thumbCentre() const {
        const std::optional<double> now = fraction(value_);
        if (!scrubbing_ || !now) {
            return std::nullopt;
        }
        const Rect card = cardBounds();
        const float span = kCardWidth - 2.0f * kTrackInset;
        return Point(card.left() + kTrackInset + span * float(*now), card.top() + kTrackTop + kTrackHeight * 0.5f);
    }

    void SelectScrub::paintFontCard(BLContext& ctx, const Rect& card) const {
        const Theme& theme = Theme::current();
        const Font plain = uiFont(11.0f);
        const float x = card.left() + 12.0f, right = card.right() - 12.0f;
        ctx.set_fill_style(rgb(theme.textPrimary));
        text(ctx, plain, x, card.top() + 20.0f, targetName() + " \xC2\xB7 " + scrubbed_.label);
        const int count = int(scrubbed_.choices.size()), now = int(value_);
        const std::string place = std::to_string(count == 0 ? 0 : now + 1) + " / " + std::to_string(count);
        ctx.set_fill_style(rgb(theme.highlight));
        text(ctx, plain, right - plain.measureText(place).width, card.top() + 20.0f, place);
        ctx.save();
        ctx.clip_to_rect(BLRect(double(card.left()), double(card.top()), double(card.width()) - 6.0, double(card.height())));
        for (int row = -kFontRowsAround; row <= kFontRowsAround; ++row) {
            if (now + row < 0 || now + row >= count) {
                continue;
            }
            const std::string& name = scrubbed_.choices[std::size_t(now + row)];
            const float top = card.top() + kFontHead + kFontRow * float(row + kFontRowsAround);
            if (row == 0) {
                ctx.set_fill_style(rgb(theme.highlight, 0x33));
                ctx.fill_round_rect(BLRoundRect(double(card.left()) + 6.0, double(top), double(card.width()) - 12.0, double(kFontRow), 4.0));
            }
            BLFont own;
            const BLFontFace face = textfonts::face(name);
            ctx.set_fill_style(rgb(row == 0 ? theme.highlight : theme.textMuted));
            const BLPoint at(double(x), double(top) + 17.0);
            if (face.is_valid() && own.create_from_face(face, 15.0f) == BL_SUCCESS) {
                newui::fillText(ctx, newui::pixelSnappedText(ctx, at), own, name);
            } else {
                text(ctx, plain, float(at.x), float(at.y), name);
            }
        }
        ctx.restore();
    }

    void SelectScrub::paintCard(BLContext& ctx) const {
        const Theme& theme = Theme::current();
        const Font font = uiFont(11.0f);
        const Rect card = cardBounds();
        const float x = card.left();
        const float y = card.top();

        ctx.set_fill_style(rgb(theme.bgSurface, 0xF0));
        ctx.fill_round_rect(BLRoundRect(double(x), double(y), double(card.width()), double(card.height()), 10.0));
        ctx.set_stroke_width(1.0);
        ctx.stroke_round_rect(BLRoundRect(double(x) + 0.5, double(y) + 0.5, double(card.width()) - 1.0, double(card.height()) - 1.0, 10.0), rgb(theme.border));
        if (scrubbed_.channel == ScrubEntry::Channel::Font) {
            paintFontCard(ctx, card);
            return;
        }

        const float baseline = y + 20.0f;
        if (context_.settings.scrubHints == Settings::ScrubHints::Full) {
            ctx.set_fill_style(rgb(theme.textPrimary));
            text(ctx, font, x + 12.0f, baseline, targetName() + " \xC2\xB7 " + scrubbed_.label + transformNote(scrubbed_));
        } else {
            const std::string key(1, scrubbed_.key);
            ctx.set_fill_style(rgb(theme.highlight));
            ctx.fill_round_rect(BLRoundRect(double(x) + 12.0, double(baseline) - 14.0, double(kKeySize), double(kKeySize), 4.0));
            ctx.set_fill_style(rgb(theme.onAccent));
            text(ctx, font, x + 12.0f + (kKeySize - font.measureText(key).width) * 0.5f, baseline, key);
        }
        const std::string shown = scrubbed_.format(value_);
        ctx.set_fill_style(rgb(theme.highlight));
        text(ctx, font, x + kCardWidth - 12.0f - font.measureText(shown).width, baseline, shown);

        const std::optional<Point> thumb = thumbCentre();
        if (!thumb) {
            return;   // no range to show the value against
        }
        const double left = double(x + kTrackInset);
        const double span = double(kCardWidth - 2.0f * kTrackInset);
        const double trackY = double(y + kTrackTop);
        ctx.set_fill_style(rgb(theme.slot));
        ctx.fill_round_rect(BLRoundRect(left, trackY, span, double(kTrackHeight), double(kTrackHeight) * 0.5));
        ctx.set_fill_style(rgb(theme.highlight));
        ctx.fill_round_rect(BLRoundRect(left, trackY, double(thumb->x) - left, double(kTrackHeight), double(kTrackHeight) * 0.5));
        ctx.fill_circle(BLCircle(double(thumb->x), double(thumb->y), double(kThumbRadius)));
        ctx.set_stroke_width(2.0);
        ctx.stroke_circle(BLCircle(double(thumb->x), double(thumb->y), double(kThumbRadius)), rgb(theme.bgSurface));
        ctx.set_stroke_width(1.0);
    }

}
