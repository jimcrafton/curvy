#include "curvy/ui/tools/texteditor.h"

#include "curvy/base/utf8.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>
#include <newui/runloop.h>
#include <newui/undostack.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr double kKernStep = 20.0;   // thousandths of the size
        constexpr double kKernLeap = 5.0;

        enum class CharacterKind { Space, Word, Other };

        // As newui's text controls tell words apart.
        CharacterKind kindOf(char32_t ch) {
            if (ch >= 0x10000) {
                return ch >= 0x1F000 && ch < 0x20000 ? CharacterKind::Other : CharacterKind::Word;
            }
            if (std::iswspace(static_cast<wint_t>(ch)) != 0) {
                return CharacterKind::Space;
            }
            return std::iswalnum(static_cast<wint_t>(ch)) != 0 || ch == U'_' ? CharacterKind::Word : CharacterKind::Other;
        }

        bool isEmoji(char32_t ch) {
            return (ch >= 0x1F000 && ch < 0x20000) || ch == 0xFE0F || ch == 0x20E3;
        }

        std::u16string unitsOf(char32_t ch) {
            if (ch < 0x10000) {
                return std::u16string(1, char16_t(ch));
            }
            return {char16_t(0xD800 + ((ch - 0x10000) >> 10)), char16_t(0xDC00 + ((ch - 0x10000) & 0x3FF))};
        }

        // Line ends as \n, tabs as a space, and no other control characters: what a text can say.
        std::u16string plain(const std::u16string& text) {
            std::u16string out;
            for (std::size_t i = 0; i < text.size(); ++i) {
                const char16_t c = text[i];
                if (c == u'\r') {
                    out += u'\n';
                    i += i + 1 < text.size() && text[i + 1] == u'\n' ? 1 : 0;
                } else if (c == u'\t') {
                    out += u' ';
                } else if (c == u'\n' || (c >= 0x20 && c != 0x7F)) {
                    out += c;
                }
            }
            return out;
        }

        BLPoint apply(const jitnodes::Matrix2D& m, double x, double y) {
            const auto [ax, ay] = m.apply(x, y);
            return BLPoint(ax, ay);
        }

    }

    TextEditor::TextEditor(ToolContext context) : context_(std::move(context)), model_(createOwned<text::HistoryTextModel>()), flash_(context_) {
        connect(blink_.onVisibilityChanged, [this](text::Caret&) {
            redraw();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(context_.canvas.onFreeing(),[this](Component&) {
            blink_.stop();
            canvasThere_ = false;
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void TextEditor::beforeDestruction() {
        blink_.stop();
        if (canvasThere_ && context_.canvas.textInputClient() == this) {
            context_.canvas.setTextInputClient(nullptr);
        }
    }

    void TextEditor::redraw() {
        context_.canvas.style().markDirty();
    }

    bool TextEditor::alive() const {
        return active_ && context_.document.isText(text_) && context_.document.node(text_).uid() == uid_;
    }

    // ---- The session ----

    bool TextEditor::begin(const NodeRef& text, bool made, std::size_t mark) {
        finish();
        SketchDocument& document = context_.document;
        if (!document.isText(text)) {
            return false;
        }
        if (document.itemLocked(text)) {
            context_.say(document.itemLabel(text) + " is locked: unlock it to edit it");
            return false;
        }
        text_ = text;
        uid_ = document.node(text).uid();
        made_ = made;
        depth_ = document.undoStack().depth();
        mark_ = made ? mark : depth_;
        before_ = document.snapshotGraph();
        const jitnodes::Node& inner = document.node(document.textNodeOf(text));
        const std::u16string stored = utf8ToUtf16(inner.getString("text"));
        const std::u16string says = plain(stored);
        model_->setText(says);
        kerning_ = kerningFromText(inner.getString("kerning"));
        kerningOf_.clear();
        kerned_.clear();
        unkerned_.clear();
        if (!kerning_.empty()) {
            kerningOf_[says] = kerning_;
        }
        active_ = true;
        caret_ = anchor_ = says.size();
        column_.reset();
        composed_ = clause_ = text::TextRange(0, 0);
        if (says != stored) {
            write();
        }
        context_.canvas.setTextInputClient(this);
        setCaretShown(true);
        return true;
    }

    void TextEditor::drop() {
        if (!active_) {
            return;
        }
        active_ = false;
        before_.reset();
        flash_.hide();
        blink_.stop();
        if (context_.canvas.textInputClient() == this) {
            context_.canvas.setTextInputClient(nullptr);
        }
        redraw();
    }

    void TextEditor::finish() {
        if (!alive()) {
            drop();
            return;
        }
        SketchDocument& document = context_.document;
        const std::optional<jitnodes::GraphSnapshot> before = std::move(before_);
        drop();
        UndoStack& undo = document.undoStack();
        try {
            if (model_->length() == 0 && made_ && undo.depth() == depth_) {
                undo.rollbackTo(mark_);
            } else {
                const char* step = made_ ? "Add Text" : "Edit Text";
                document.commitGraphEdit(*before, step);
                if (model_->length() == 0) {
                    document.removeItems({text_});
                    context_.say("The empty text was deleted");
                }
                undo.mergeSince(mark_, step);
            }
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
    }

    void TextEditor::setCaretShown(bool shown) {
        if (shown && active_ && RunLoop::current()) {
            blink_.start(RunLoop::current());
        } else {
            blink_.stop();
        }
        redraw();
    }

    // ---- Where things are ----

    TextLayout TextEditor::layout() const {
        return alive() ? textLayoutOf(context_.document.node(context_.document.textNodeOf(text_))) : TextLayout();
    }

    std::size_t TextEditor::characterOf(std::size_t offset) const {
        const std::u16string& all = model_->text();
        std::size_t characters = 0;
        for (std::size_t i = 0; i < std::min(offset, all.size()); ++i) {
            const bool second = i > 0 && all[i] >= 0xDC00 && all[i] <= 0xDFFF && all[i - 1] >= 0xD800 && all[i - 1] <= 0xDBFF;
            characters += second ? 0 : 1;
        }
        return characters;
    }

    std::size_t TextEditor::offsetOf(std::size_t character) const {
        const text::TextStorage& storage = model_->storage();
        std::size_t offset = 0;
        for (std::size_t i = 0; i < character && offset < storage.length(); ++i) {
            offset = text::nextCodePoint(storage, offset);
        }
        return offset;
    }

    std::size_t TextEditor::offsetAt(const BLPoint& document) const {
        const jitnodes::Matrix2D m = context_.document.textToDocument(text_);
        const TextCarets carets(layout());
        const std::size_t offset = offsetOf(carets.characterAt(apply(m.inverse(), document.x, document.y)));
        // Between the parts of what reads as one character there is no caret.
        const text::TextStorage& storage = model_->storage();
        const std::size_t before = offset > 0 ? storage.previousCaretStop(offset) : 0;
        const std::size_t after = storage.nextCaretStop(before);
        return offset > before && offset < after ? before : offset;
    }

    Rect TextEditor::caretScreenBounds(std::size_t offset) const {
        if (!alive()) {
            return Rect();
        }
        const jitnodes::Matrix2D m = context_.document.textToDocument(text_);
        const BLBox at = TextCarets(layout()).caretAt(characterOf(offset));
        const BLPoint top = context_.canvas.toView(apply(m, at.x0, at.y0)), bottom = context_.canvas.toView(apply(m, at.x1, at.y1));
        const Rect canvas = context_.canvas.screenBounds();
        return Rect(canvas.left() + float(std::min(top.x, bottom.x)), canvas.top() + float(std::min(top.y, bottom.y)),
                    std::max(1.0f, float(std::fabs(top.x - bottom.x))), std::max(1.0f, float(std::fabs(top.y - bottom.y))));
    }

    std::size_t TextEditor::nextWord(std::size_t offset) const {
        const text::TextStorage& storage = model_->storage();
        const std::size_t length = storage.length();
        if (offset >= length) {
            return length;
        }
        const CharacterKind kind = kindOf(text::codePointAt(storage, offset));
        while (offset < length && kind != CharacterKind::Space && kindOf(text::codePointAt(storage, offset)) == kind) {
            offset = storage.nextCaretStop(offset);
        }
        while (offset < length && kindOf(text::codePointAt(storage, offset)) == CharacterKind::Space) {
            offset = storage.nextCaretStop(offset);
        }
        return offset;
    }

    std::size_t TextEditor::previousWord(std::size_t offset) const {
        const text::TextStorage& storage = model_->storage();
        if (offset == 0) {
            return 0;
        }
        std::size_t before = storage.previousCaretStop(offset);
        while (before > 0 && kindOf(text::codePointAt(storage, before)) == CharacterKind::Space) {
            before = storage.previousCaretStop(before);
        }
        const CharacterKind kind = kindOf(text::codePointAt(storage, before));
        while (before > 0 && kindOf(text::codePointAt(storage, storage.previousCaretStop(before))) == kind) {
            before = storage.previousCaretStop(before);
        }
        return before;
    }

    // An accent goes before its letter, an emoji goes whole: as in newui's text controls.
    std::size_t TextEditor::backspaceStart(std::size_t offset) const {
        const text::TextStorage& storage = model_->storage();
        const std::size_t start = storage.previousCaretStop(offset);
        for (std::size_t at = start; at < offset; at = text::nextCodePoint(storage, at)) {
            if (isEmoji(text::codePointAt(storage, at))) {
                return start;
            }
        }
        return text::previousCodePoint(storage, offset);
    }

    // ---- Caret and selection ----

    void TextEditor::moveTo(std::size_t offset, bool extend) {
        caret_ = std::min(offset, model_->length());
        if (!extend) {
            anchor_ = caret_;
        }
        column_.reset();
        model_->breakCoalescing();
        blink_.setPosition(text::TextPosition(caret_));
        redraw();
    }

    void TextEditor::moveLines(int lines, bool extend) {
        const TextCarets carets(layout());
        const std::size_t character = characterOf(caret_);
        const std::size_t line = carets.lineAt(character);
        const double column = column_.value_or(carets.caretAt(character).x0);
        if ((lines < 0 && line == 0) || (lines > 0 && line + 1 >= carets.lineCount())) {
            moveTo(lines < 0 ? 0 : model_->length(), extend);
        } else {
            moveTo(offsetOf(carets.characterInLine(lines < 0 ? line - 1 : line + 1, column)), extend);
        }
        column_ = column;
    }

    void TextEditor::pressAt(const BLPoint& document, bool extend) {
        if (alive()) {
            moveTo(offsetAt(document), extend);
        }
    }

    void TextEditor::selectWordAt(const BLPoint& document) {
        if (!alive() || model_->length() == 0) {
            return;
        }
        const text::TextStorage& storage = model_->storage();
        std::size_t at = offsetAt(document);
        const auto isWord = [&storage](std::size_t offset) {
            return offset < storage.length() && kindOf(text::codePointAt(storage, offset)) == CharacterKind::Word;
        };
        if (!isWord(at) && at > 0 && isWord(storage.previousCaretStop(at))) {
            at = storage.previousCaretStop(at);
        }
        if (!isWord(at)) {
            moveTo(at, false);
            return;
        }
        std::size_t start = at, end = at;
        while (start > 0 && isWord(storage.previousCaretStop(start))) {
            start = storage.previousCaretStop(start);
        }
        while (isWord(end)) {
            end = storage.nextCaretStop(end);
        }
        moveTo(start, false);
        moveTo(end, true);
    }

    void TextEditor::selectAll() {
        moveTo(0, false);
        moveTo(model_->length(), true);
    }

    std::u16string TextEditor::selected() const {
        return model_->storage().substring(inputSelection());
    }

    // ---- Changes ----

    void TextEditor::write() {
        if (!alive()) {
            return;
        }
        SketchDocument& document = context_.document;
        const NodeRef inner = document.textNodeOf(text_);
        try {
            const std::string kerning = kerningToText(kerning_);
            if (document.node(inner).getString("kerning") != kerning) {
                document.setGraphStringLive(inner, "kerning", kerning);
            }
            document.setGraphStringLive(inner, "text", utf16ToUtf8(model_->text()));
        } catch (const std::runtime_error& problem) {
            context_.say(problem.what());
        }
        redraw();
    }

    void TextEditor::replace(std::size_t from, std::size_t to, const std::u16string& text) {
        const std::size_t length = model_->length();
        from = std::min(from, length);
        to = std::clamp(to, from, length);
        if (from == to && text.empty()) {
            return;
        }
        unkerned_.clear();
        flash_.hide();
        if (!kerning_.empty()) {
            const std::size_t at = characterOf(from), removed = characterOf(to) - at;
            kerning_ = kerningAfterEdit(kerning_, at, removed, std::size_t(std::count_if(text.begin(), text.end(), [](char16_t c) { return c < 0xDC00 || c > 0xDFFF; })));
        }
        if (from == to) {
            model_->insert(from, text);
        } else if (text.empty()) {
            model_->remove(text::TextRange(from, to - from));
        } else {
            model_->replace(text::TextRange(from, to - from), text);
        }
        if (!kerningOf_.empty()) {
            kerningOf_[model_->text()] = kerning_;
        }
    }

    void TextEditor::replaceSelection(const std::u16string& text) {
        const text::TextRange range = inputSelection();
        replace(range.start(), range.end(), text);
        caret_ = anchor_ = range.start() + text.size();
        column_.reset();
        blink_.setPosition(text::TextPosition(caret_));
        write();
    }

    void TextEditor::insert(const std::u16string& text) {
        if (alive()) {
            model_->breakCoalescing();
            replaceSelection(plain(text));
            model_->breakCoalescing();
        }
    }

    void TextEditor::typed(char32_t character) {
        if (alive() && character >= 0x20 && character != 0x7F && character <= 0x10FFFF && (character < 0xD800 || character > 0xDFFF)) {
            replaceSelection(unitsOf(character));
        }
    }

    void TextEditor::setKerning(const KerningOverrides& kerning) {
        kerning_ = kerning;
        kerningOf_[model_->text()] = kerning;
        write();
    }

    void TextEditor::kern(double amount) {
        if (!alive()) {
            return;
        }
        const TextCarets carets(layout());
        const text::TextRange range = inputSelection();
        std::vector<TextCarets::Gap> gaps;
        if (range.isEmpty()) {
            if (const TextCarets::Gap* gap = carets.gapAtCaret(characterOf(caret_))) {
                gaps.push_back(*gap);
            }
        } else {
            const std::size_t from = characterOf(range.start()), to = characterOf(range.end());
            std::copy_if(carets.gaps().begin(), carets.gaps().end(), std::back_inserter(gaps),
                         [&](const TextCarets::Gap& gap) { return std::min(gap.left, gap.right) >= from && std::max(gap.left, gap.right) < to; });
        }
        if (gaps.empty()) {
            context_.say(range.isEmpty() ? "Put the caret between two letters to kern them" : "Select two letters or more to space them");
            return;
        }
        KerningOverrides kerning = kerning_;
        for (const TextCarets::Gap& gap : gaps) {
            kerning = kerningWith(kerning, gap.character, std::clamp(kerningAt(kerning, gap.character) + amount, kLowestKerning, kHighestKerning));
        }
        model_->breakCoalescing();
        unkerned_.clear();
        kerned_.push_back({kerning_, kerning, model_->undoStepCount()});
        setKerning(kerning);
        column_.reset();
        if (range.isEmpty()) {
            flash_.show(text_, gaps.front().character);
            context_.say("Kerning " + kerningLabel(utf16ToUtf8(model_->text()), gaps.front(), kerningAt(kerning, gaps.front().character)));
        } else {
            context_.say(std::string("Letters spaced ") + (amount > 0.0 ? "wider" : "closer"));
        }
    }

    void TextEditor::step(bool forward) {
        if (!alive()) {
            return;
        }
        std::vector<KerningStep>& from = forward ? unkerned_ : kerned_;
        if (!from.empty() && from.back().depth == model_->undoStepCount()) {
            const KerningStep step = from.back();
            from.pop_back();
            (forward ? kerned_ : unkerned_).push_back(step);
            setKerning(forward ? step.after : step.before);
            return;
        }
        text::TextRange affected;
        if (!(forward ? model_->redo(&affected) : model_->undo(&affected))) {
            context_.say(forward ? "Nothing to redo in the text" : "Nothing to undo in the text; Esc ends the editing");
            return;
        }
        const auto known = kerningOf_.find(model_->text());
        kerning_ = known != kerningOf_.end() ? known->second : KerningOverrides();
        caret_ = anchor_ = std::min(affected.end(), model_->length());
        column_.reset();
        blink_.setPosition(text::TextPosition(caret_));
        write();
    }

    void TextEditor::undo() {
        step(false);
    }

    void TextEditor::redo() {
        step(true);
    }

    bool TextEditor::keyDown(const ToolKeyEvent& event) {
        if (!alive()) {
            return false;
        }
        const bool shift = (event.mask & kmShift) != 0, control = (event.mask & kmCtrl) != 0;
        if ((event.mask & kmAlt) != 0 && (event.vk == vkLeftArrow || event.vk == vkRightArrow)) {
            kern((event.vk == vkLeftArrow ? -kKernStep : kKernStep) * (control ? kKernLeap : 1.0));
            return true;
        }
        if ((event.mask & kmAlt) != 0) {
            return false;   // AltGr's characters arrive as typed ones
        }
        const text::TextStorage& storage = model_->storage();
        const text::TextRange range = inputSelection();
        const auto edge = [&](bool end) {
            const TextCarets carets(layout());
            const std::size_t line = carets.lineAt(characterOf(caret_));
            return offsetOf(end ? carets.endOfLine(line) : carets.startOfLine(line));
        };
        const auto erase = [&](std::size_t from, std::size_t to) {
            if (!range.isEmpty()) {
                replaceSelection(std::u16string());
            } else if (to > from) {
                anchor_ = from;
                caret_ = to;
                replaceSelection(std::u16string());
            }
        };
        switch (event.vk) {
            case vkLeftArrow:
                moveTo(control ? previousWord(caret_) : !range.isEmpty() && !shift ? range.start() : storage.previousCaretStop(caret_), shift);
                return true;
            case vkRightArrow:
                moveTo(control ? nextWord(caret_) : !range.isEmpty() && !shift ? range.end() : storage.nextCaretStop(caret_), shift);
                return true;
            case vkUpArrow:
                moveLines(-1, shift);
                return true;
            case vkDownArrow:
                moveLines(1, shift);
                return true;
            case vkHome:
                moveTo(control ? 0 : edge(false), shift);
                return true;
            case vkEnd:
                moveTo(control ? model_->length() : edge(true), shift);
                return true;
            case vkBackSpace:
                if (caret_ > 0 || !range.isEmpty()) {
                    erase(control ? previousWord(caret_) : backspaceStart(caret_), caret_);
                }
                return true;
            case vkDelete:
                erase(caret_, control ? nextWord(caret_) : storage.nextCaretStop(caret_));
                return true;
            case vkReturn:
                if (control) {
                    return false;
                }
                insert(u"\n");
                return true;
            default:
                break;
        }
        if (!control) {
            return true;   // a letter comes as a typed character
        }
        switch (event.vk) {
            case vkLetterA:
                selectAll();
                return true;
            case vkLetterC:
            case vkLetterX:
                if (!range.isEmpty() && context_.copyText) {
                    context_.copyText(selected());
                    if (event.vk == vkLetterX) {
                        insert(std::u16string());
                    }
                }
                return true;
            case vkLetterV:
                if (const std::u16string text = context_.pasteText ? plain(context_.pasteText()) : std::u16string(); !text.empty()) {
                    insert(text);
                }
                return true;
            default:
                return false;
        }
    }

    // ---- Input methods ----

    text::TextRange TextEditor::inputSelection() const {
        return text::TextRange(std::min(caret_, anchor_), std::max(caret_, anchor_) - std::min(caret_, anchor_));
    }

    void TextEditor::selectInput(const text::TextRange& range) {
        anchor_ = std::min(range.start(), model_->length());
        caret_ = std::min(range.end(), model_->length());
        column_.reset();
        blink_.setPosition(text::TextPosition(caret_));
        redraw();
    }

    void TextEditor::replaceInput(const text::TextRange& range, const std::u16string& text) {
        replace(range.start(), range.end(), text);
        caret_ = std::min(caret_, model_->length());
        anchor_ = std::min(anchor_, model_->length());
        write();
    }

    void TextEditor::beginComposition() {
        model_->beginGroup();
    }

    void TextEditor::endComposition() {
        model_->endGroup();
    }

    void TextEditor::markComposition(const text::TextRange& composed, const text::TextRange& clause) {
        composed_ = composed;
        clause_ = clause;
        redraw();
    }

    // ---- Drawing ----

    void TextEditor::paint(BLContext& ctx) const {
        if (!alive()) {
            return;
        }
        SketchDocument& document = context_.document;
        const jitnodes::Matrix2D m = document.textToDocument(text_);
        const auto at = [&](double x, double y) { return context_.canvas.toView(apply(m, x, y)); };
        const Theme& theme = Theme::current();
        const BLRgba32 accent(Theme::argb(theme.accent));
        const TextLayout laid = layout();
        const TextCarets carets(laid);
        const auto line = [&](double x0, double y0, double x1, double y1, double width) {
            ctx.set_stroke_width(width);
            ctx.stroke_line(at(x0, y0), at(x1, y1), accent);
        };

        if (document.isAreaText(text_)) {
            const BLBox box = document.textBox(text_);
            line(box.x0, box.y0, box.x1, box.y0, 1.0);
            line(box.x1, box.y0, box.x1, box.y1, 1.0);
            line(box.x1, box.y1, box.x0, box.y1, 1.0);
            line(box.x0, box.y1, box.x0, box.y0, 1.0);
        } else {
            for (const LaidLine& each : laid.lines) {
                line(each.left, each.baseline, each.left + each.width, each.baseline, 1.0);
            }
        }

        const text::TextRange range = inputSelection();
        if (!range.isEmpty()) {
            BLPath path;
            for (const BLBox& box : carets.boxes(characterOf(range.start()), characterOf(range.end()))) {
                path.move_to(at(box.x0, box.y0));
                path.line_to(at(box.x1, box.y0));
                path.line_to(at(box.x1, box.y1));
                path.line_to(at(box.x0, box.y1));
                path.close();
            }
            ctx.fill_path(path, BLRgba32((Theme::argb(theme.accent) & 0x00FFFFFFu) | 0x59000000u));
        }

        const auto underline = [&](std::size_t from, std::size_t to, double width) {
            if (to > from) {
                for (const BLBox& box : carets.boxes(characterOf(from), characterOf(to))) {
                    line(box.x0, box.y1 - laid.descent * 0.5, box.x1, box.y1 - laid.descent * 0.5, width);
                }
            }
        };
        underline(composed_.start(), clause_.start(), 1.25);
        underline(clause_.start(), clause_.end(), 2.5);
        underline(clause_.end(), composed_.end(), 1.25);
        flash_.paint(ctx);

        if (blink_.isVisible()) {
            const BLBox caret = carets.caretAt(characterOf(caret_));
            line(caret.x0, caret.y0, caret.x1, caret.y1, 2.0);
        }
        ctx.set_stroke_width(1.0);
    }

}
