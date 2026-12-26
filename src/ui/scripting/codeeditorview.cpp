#include "curvy/ui/scripting/codeeditorview.h"

#include "curvy/ui/scripting/editorfonts.h"
#include "curvy/services/settings.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/base/utf8.h"

#include <newui/fontmanager.h>
#include <newui/keyboard_constants.h>
#include <newui/uicolormanager.h>
#include <newui/utils.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <initializer_list>
#include <regex>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr std::chrono::milliseconds kHighlightDelay(60);
        constexpr std::chrono::milliseconds kSyntaxDelay(400);

        // The editing keys of a code editor, ahead of the text control's own: Ctrl+Enter and F5 execute, Enter keeps (or adds to) the line's
        // indentation, Tab inserts spaces up to the next tab stop (or indents the selected lines), Shift+Tab takes a level off the line or
        // the selected lines. Each is one edit, so one undo step. An indent level and a tab stop are indentWidth() spaces.
        class EditorController : public TextFoldingController {
        public:
            EditorController(Control& owner, std::shared_ptr<const CodeLanguage> language) :
                TextFoldingController(owner), language_(std::move(language)) {}

            void setIndentWidth(std::size_t width) {
                indentWidth_ = width;
                setTabWidth(width);   // a tab character in the text is drawn as wide as an indent
            }
            std::size_t indentWidth() const { return indentWidth_; }

            newui::Delegate<EditorController> onExecute;
            newui::Delegate<EditorController> onOpenFind;
            newui::Delegate<EditorController> onOpenReplace;
            newui::Delegate<EditorController, bool> onStepFind;   // true: backward
            // Query: true when a find bar was open and is closed now; with no answer Esc goes on to the editor.
            newui::Delegate<EditorController, bool&> closeFind;

            SyncReturn handleKeyDown(std::uint32_t keyMask, int keyCharVal, int repeatCount, std::uint32_t vkCode) override {
                const bool ctrl = (keyMask & kmCtrl) != 0;
                const bool alt = (keyMask & kmAlt) != 0;
                const bool shift = (keyMask & kmShift) != 0;
                if ((vkCode == vkReturn && ctrl && !alt && !shift) || vkCode == vkF5) {
                    onExecute.syncCall(*this);
                    return SyncReturn::Handled;
                }
                if (vkCode == vkLetterF && ctrl && !alt && !shift) {
                    onOpenFind.syncCall(*this);
                    return SyncReturn::Handled;
                }
                if (vkCode == vkLetterH && ctrl && !alt && !shift) {
                    onOpenReplace.syncCall(*this);
                    return SyncReturn::Handled;
                }
                if (vkCode == vkF3 && !ctrl && !alt) {
                    onStepFind.syncCall(*this, shift);
                    return SyncReturn::Handled;
                }
                if (vkCode == vkEscape) {
                    bool closed = false;
                    closeFind.syncCallFirst(*this, closed);
                    if (closed) {
                        return SyncReturn::Handled;
                    }
                }
                if (vkCode == vkReturn && !ctrl && !alt && !shift) {
                    return newLine();
                }
                if (vkCode == vkTab && !ctrl && !alt) {
                    return indentKey(shift);
                }
                return TextFoldingController::handleKeyDown(keyMask, keyCharVal, repeatCount, vkCode);
            }

            // The tab character that follows the Tab key is not typed: the key already did its work.
            SyncReturn handleKeyPress(std::uint32_t keyMask, int keyCharVal, int repeatCount, std::uint32_t vkCode) override {
                if (keyCharVal == u'\t') {
                    return SyncReturn::Handled;
                }
                return TextFoldingController::handleKeyPress(keyMask, keyCharVal, repeatCount, vkCode);
            }

        private:
            // The selected range, or the caret as an empty one.
            text::TextRange current() const {
                if (!selection().isEmpty()) {
                    return selection().ranges()[0];
                }
                const std::size_t at = caret().position().isValid() ? caret().position().offset() : model().length();
                return text::TextRange(at, 0);
            }

            static std::size_t lineStartOf(const std::u16string& text, std::size_t offset) {
                if (offset == 0) {
                    return 0;
                }
                const std::size_t found = text.rfind(u'\n', offset - 1);
                return found == std::u16string::npos ? 0 : found + 1;
            }

            SyncReturn newLine() {
                const text::TextRange range = current();
                const std::u16string& text = model().text();
                const std::size_t start = range.start();
                const std::size_t lineStart = lineStartOf(text, start);
                const std::u16string insert = u"\n" + language_->newLineIndent(text.substr(lineStart, start - lineStart), indentWidth_);
                selection().clear();
                if (range.length() > 0) {
                    model().replace(range, insert);
                } else {
                    model().insert(start, insert);
                }
                caret().setPosition(text::TextPosition(start + insert.size()));
                return SyncReturn::Handled;
            }

            SyncReturn indentKey(bool shift) {
                const text::TextRange range = current();
                const std::u16string text = model().text();
                const bool spansLines = range.length() > 0 && text.find(u'\n', range.start()) < range.end();
                if (!shift && !spansLines) {
                    // Spaces up to the next tab stop, replacing a selection within the line.
                    const std::size_t column = range.start() - lineStartOf(text, range.start());
                    const std::u16string spaces(indentWidth_ - column % indentWidth_, u' ');
                    selection().clear();
                    if (range.length() > 0) {
                        model().replace(range, spaces);
                    } else {
                        model().insert(range.start(), spaces);
                    }
                    caret().setPosition(text::TextPosition(range.start() + spaces.size()));
                    return SyncReturn::Handled;
                }

                // Whole lines: those the selection touches (not the one it ends at the very start of), or the caret's.
                const std::size_t blockStart = lineStartOf(text, range.start());
                std::size_t last = range.end();
                if (range.length() > 0 && text[last - 1] == u'\n') {
                    --last;
                }
                const std::size_t newline = text.find(u'\n', last);
                const std::size_t blockEnd = newline == std::u16string::npos ? text.size() : newline;
                const std::u16string block = text.substr(blockStart, blockEnd - blockStart);

                std::u16string changed;
                std::size_t from = 0;
                while (from <= block.size()) {
                    std::size_t to = block.find(u'\n', from);
                    if (to == std::u16string::npos) {
                        to = block.size();
                    }
                    std::u16string line = block.substr(from, to - from);
                    if (!shift) {
                        if (!line.empty()) {
                            line.insert(0, indentWidth_, u' ');
                        }
                    } else if (!line.empty() && line[0] == u'\t') {
                        line.erase(0, 1);
                    } else {
                        std::size_t spaces = 0;
                        while (spaces < indentWidth_ && spaces < line.size() && line[spaces] == u' ') {
                            ++spaces;
                        }
                        line.erase(0, spaces);
                    }
                    changed += line;
                    if (to < block.size()) {
                        changed += u'\n';
                    }
                    from = to + 1;
                }
                if (changed == block) {
                    return SyncReturn::Handled;
                }
                selection().clear();
                model().replace(text::TextRange(blockStart, block.size()), changed);
                if (range.length() > 0) {
                    selection().setRange(text::TextRange(blockStart, changed.size()));
                    caret().setPosition(text::TextPosition(blockStart + changed.size()));
                } else {
                    const std::size_t removed = block.size() > changed.size() ? block.size() - changed.size() : 0;
                    const std::size_t at = shift ? (std::max)(blockStart, range.start() - removed) : range.start();
                    caret().setPosition(text::TextPosition(at));
                }
                return SyncReturn::Handled;
            }

            std::shared_ptr<const CodeLanguage> language_;
            std::size_t indentWidth_ = 4;
        };

        // The find field's keys that a single-line field does not give the editor: F3 and Shift+F3 (next, previous) and Esc.
        class FindFieldController : public TextController {
        public:
            explicit FindFieldController(Control& owner) : TextController(owner) {}

            newui::Delegate<FindFieldController, bool> onStep;   // true: backward
            newui::Delegate<FindFieldController> onClose;

            SyncReturn handleKeyDown(std::uint32_t keyMask, int keyCharVal, int repeatCount, std::uint32_t vkCode) override {
                const bool shift = (keyMask & kmShift) != 0;
                if (vkCode == vkEscape) {
                    onClose.syncCall(*this);
                    return SyncReturn::Handled;
                }
                if (vkCode == vkF3) {
                    onStep.syncCall(*this, shift);
                    return SyncReturn::Handled;
                }
                return TextController::handleKeyDown(keyMask, keyCharVal, repeatCount, vkCode);
            }
        };

        std::u16string lowered(std::u16string text) {
            for (char16_t& c : text) {
                c = char16_t(std::towlower(wint_t(c)));
            }
            return text;
        }

        bool hasUpper(const std::u16string& text) {
            return std::any_of(text.begin(), text.end(), [](char16_t c) { return std::towlower(wint_t(c)) != wint_t(c); });
        }

    }

    void EditorTextControl::setPlainBackground(std::optional<std::uint32_t> rgb) {
        background_ = rgb;
        style().markDirty();
    }

    void EditorTextControl::paintStyle(BLContext& ctx) {
        if (!background_) {
            newui::TextFoldingControl::paintStyle(ctx);
            return;
        }
        const double width = bounds().width(), height = bounds().height();
        ctx.fill_rect(BLRect(0.0, 0.0, width, height), BLRgba32(0xFF000000u | *background_));
        ctx.set_stroke_width(1.0);
        ctx.stroke_rect(BLRect(0.5, 0.5, width - 1.0, height - 1.0), BLRgba32(Theme::argb(Theme::current().border)));
    }

    CodeEditorView::CodeEditorView(std::shared_ptr<const CodeLanguage> language, const std::string& namePrefix) :
        language_(language ? std::move(language) : std::make_shared<const CodeLanguage>()) {
        const Theme& theme = Theme::current();
        const auto named = [&namePrefix](const char* part) { return namePrefix + part; };
        scroll_ = new ScrollView();
        scroll_->setName(named("Scroll"));
        addChild(scroll_);

        // Line numbers, folding and colours come with the control, which starts in the monospace font. The controller is swapped in
        // first and the model after it, so the control subscribes to the model it keeps.
        text_ = new EditorTextControl();
        text_->setName(named("Text"));
        text_->setVisible(true);
        auto* controller = new EditorController(*text_, language_);
        connect(controller->onExecute, [this](EditorController&) {
            onExecuteKey.syncCall(*this);
            return SyncReturn::Handled;
        });
        connect(controller->onOpenFind, [this](EditorController&) {
            showFind();
            return SyncReturn::Handled;
        });
        connect(controller->onOpenReplace, [this](EditorController&) {
            showReplace();
            return SyncReturn::Handled;
        });
        connect(controller->onStepFind, [this](EditorController&, bool backward) {
            findNext(backward);
            return SyncReturn::Handled;
        });
        connect(controller->closeFind, [this](EditorController&, bool& closed) {
            closed = findShown_;
            hideFind();
            return SyncReturn::Handled;
        });
        text_->setController(controller);
        history_ = new text::HistoryTextModel();
        text_->setModel(history_);
        text_->setHighlightsCurrentLine(true);
        text_->setTextColor(theme.textColor());
        text_->caret().setColor(theme.textColor());
        scroll_->addChild(text_);
        applySettings(Settings());   // the defaults until the owner passes the user's

        findField_ = new TextField();
        findField_->setName(named("Find"));
        const auto makeFindController = [this](TextField& field) {
            auto* fieldController = new FindFieldController(field);
            connect(fieldController->onStep, [this](FindFieldController&, bool backward) {
                findNext(backward);
                return SyncReturn::Handled;
            });
            connect(fieldController->onClose, [this](FindFieldController&) {
                hideFind();
                return SyncReturn::Handled;
            });
            field.setController(fieldController);
        };
        makeFindController(*findField_);
        findField_->setTextColor(theme.textColor());
        findField_->caret().setColor(theme.textColor());
        findField_->setPlaceholder("Find");
        addChild(findField_);
        findLabel_ = new Label();
        findLabel_->setName(named("FindStatus"));
        findLabel_->setTextAlignment(TextAlignment::Right);
        addChild(findLabel_);
        findPrevButton_ = new Button();
        findPrevButton_->setName(named("FindPrev"));
        findPrevButton_->setText("Prev");
        addChild(findPrevButton_);
        findNextButton_ = new Button();
        findNextButton_->setName(named("FindNext"));
        findNextButton_->setText("Next");
        addChild(findNextButton_);
        findCloseButton_ = new Button();
        findCloseButton_->setName(named("FindClose"));
        findCloseButton_->setText("X");
        addChild(findCloseButton_);
        problemLabel_ = new Label();
        problemLabel_->setName(named("Problem"));
        problemLabel_->setTextColor(BLRgba32(0xFFE86A6Au));
        problemLabel_->setVisible(false);
        addChild(problemLabel_);
        const auto makeSwitch = [this](const std::string& name, const char* label) {
            Button* button = new Button();
            button->setName(name);
            button->setText(label);
            button->setToggleButton(true);
            addChild(button);
            button->onCheckedChanged += [this](Button&) {
                findOptionsChanged();
                return SyncReturn::Handled;
            };
            return button;
        };
        matchCaseButton_ = makeSwitch(named("MatchCase"), "Aa");
        wholeWordButton_ = makeSwitch(named("WholeWord"), "W");
        regexButton_ = makeSwitch(named("Regex"), ".*");
        replaceField_ = new TextField();
        replaceField_->setName(named("Replace"));
        makeFindController(*replaceField_);
        replaceField_->setTextColor(theme.textColor());
        replaceField_->caret().setColor(theme.textColor());
        replaceField_->setPlaceholder("Replace with");
        addChild(replaceField_);
        replaceButton_ = new Button();
        replaceButton_->setName(named("ReplaceOne"));
        replaceButton_->setText("Replace");
        addChild(replaceButton_);
        replaceAllButton_ = new Button();
        replaceAllButton_->setName(named("ReplaceAll"));
        replaceAllButton_->setText("All");
        addChild(replaceAllButton_);
        applyFindVisibility();
        replaceField_->onReturnPressed += [this](TextField&) {
            replaceCurrent();
            return SyncReturn::Handled;
        };
        replaceButton_->onClick += [this](Control&) {
            replaceCurrent();
            return SyncReturn::Handled;
        };
        replaceAllButton_->onClick += [this](Control&) {
            replaceAll();
            return SyncReturn::Handled;
        };
        findField_->onReturnPressed += [this](TextField&) {
            // A TextField takes Enter before its controller sees the key (and its modifiers), so Shift is read from the keyboard.
            findNext((currentKeyModifiers() & kmShift) != 0);
            return SyncReturn::Handled;
        };
        findField_->model().onChanged.add([this](Model&) {
            // Typing keeps the current match when it still fits and moves on to the next one when it does not.
            const text::TextRange range = text_->selection().isEmpty() ? text::TextRange(0, 0) : text_->selection().ranges()[0];
            if (!findText().empty()) {
                selectMatch(range.start(), false);
            }
            updateFindStatus();
            return SyncReturn::Ignored;
        });
        findPrevButton_->onClick += [this](Control&) {
            findNext(true);
            return SyncReturn::Handled;
        };
        findNextButton_->onClick += [this](Control&) {
            findNext(false);
            return SyncReturn::Handled;
        };
        findCloseButton_->onClick += [this](Control&) {
            hideFind();
            return SyncReturn::Handled;
        };

        text_->model().onChanged.add([this](Model&) {
            scheduleHighlight();
            scheduleSyntaxCheck();
            return SyncReturn::Ignored;
        });
        // After the edit is in the history: onChanged comes first and would still see the old clean state.
        text_->model().onHistoryChanged.add([this](Model&) {
            onHistoryChanged.syncCall(*this);
            return SyncReturn::Ignored;
        });
        text_->selection().onAfterSelectionChanged += [this](text::TextSelection&, const text::TextRange&) {
            onSelectionChanged.syncCall(*this);
            if (findShown_) {
                updateFindStatus();   // which match is the current one
            }
            return SyncReturn::Ignored;
        };
        onSizeChanged += [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        };
        layoutParts();
    }

    void CodeEditorView::beforeDestruction() {
        if (loop_ != nullptr) {
            loop_->cancelPosts(this);
        }
        SubView::beforeDestruction();
    }

    std::string CodeEditorView::text() const {
        return utf16ToUtf8(text_->text());
    }

    void CodeEditorView::setText(const std::string& text) {
        text_->setText(utf8ToUtf16(text));
        history_->markClean();
        refreshHighlight();
        layoutParts();
        scheduleSyntaxCheck();
    }

    bool CodeEditorView::isClean() const {
        return history_->isClean();
    }

    void CodeEditorView::markClean() {
        history_->markClean();
    }

    void CodeEditorView::themeChanged() {
        SubView::themeChanged();
        applySettings(settings_);
    }

    void CodeEditorView::applySettings(const Settings& settings) {
        settings_ = settings;
        text_->setFont(scriptEditorFont(settings.editorFont, settings.editorFontSize));
        if (newui::TextStyleSheet* sheet = language_->styleSheet(settings.darkTheme(), settings.editorColors)) {
            text_->setStyleSheet(sheet);
        }

        // The plain-text and background colours are overrides on top of the app theme's look; when one is cleared the look that was there is
        // put back (kept when the override first replaced it).
        const auto textColor = settings.editorColors.find("text");
        const BLRgba32 text = textColor != settings.editorColors.end() ? BLRgba32(0xFF000000u | textColor->second) : UIColorManager::colorFor(UIColorRole::ControlText).toBLRgba32();
        text_->setTextColor(text);
        text_->caret().setColor(text);
        const auto background = settings.editorColors.find("background");
        if (background != settings.editorColors.end()) {
            if (!themeBackground_) {
                const auto saved = [](View& view) {
                    const gfx::Fill& fill = view.style().backgroundFill();
                    return SavedFill{fill.kind(), fill.color()};
                };
                themeBackground_ = std::make_pair(saved(*text_), saved(*scroll_));
            }
            const Color color(0xFF000000u | background->second, true);
            text_->style().setBackgroundColor(color);
            scroll_->style().setBackgroundColor(color);
        } else if (themeBackground_) {
            const auto restore = [](View& view, const SavedFill& saved) {
                gfx::Fill& fill = view.style().backgroundFill();
                fill.setColor(saved.color);
                fill.setKind(saved.kind);
            };
            restore(*text_, themeBackground_->first);
            restore(*scroll_, themeBackground_->second);
            themeBackground_.reset();
        }
        text_->setPlainBackground(background != settings.editorColors.end() ? std::optional<std::uint32_t>(background->second) : std::nullopt);
        text_->style().markDirty();
        scroll_->style().markDirty();
        if (auto* controller = dynamic_cast<EditorController*>(&text_->controller())) {
            controller->setIndentWidth(std::size_t(settings.editorTabWidth));
        }
        text_->controller().ensureLayoutUpToDate();
        scroll_->updateLayout();
    }

    void CodeEditorView::layoutParts() {
        const Rect own = bounds();
        const float width = (std::max)(own.width() - 2.0f * kPad, 40.0f);
        const float buttonHeight = findNextButton_->desiredSize().height;
        const float findRow = findShown_ ? (buttonHeight + kPad) * (replaceShown_ ? 3.0f : 2.0f) : 0.0f;
        const float problemRow = problem_ ? kProblemHeight : 0.0f;
        const float textHeight = (std::max)(own.height() - 2.0f * kPad - findRow - problemRow, 20.0f);
        scroll_->setBounds(Rect(kPad, kPad, width, textHeight));
        problemLabel_->setBounds(Rect(kPad, kPad + textHeight + 2.0f, width, kProblemHeight - 2.0f));
        if (findShown_) {
            const float y = kPad * 2.0f + textHeight + problemRow;
            const float closeWidth = buttonHeight;
            const float buttonWidth = 44.0f;
            const float statusWidth = 64.0f;
            float right = kPad + width;
            findCloseButton_->setBounds(Rect(right - closeWidth, y, closeWidth, buttonHeight));
            right -= closeWidth + kPad;
            findNextButton_->setBounds(Rect(right - buttonWidth, y, buttonWidth, buttonHeight));
            right -= buttonWidth + kPad;
            findPrevButton_->setBounds(Rect(right - buttonWidth, y, buttonWidth, buttonHeight));
            right -= buttonWidth + kPad;
            findLabel_->setBounds(Rect(right - statusWidth, y, statusWidth, buttonHeight));
            right -= statusWidth + kPad;
            findField_->setBounds(Rect(kPad, y, (std::max)(right - kPad, 30.0f), buttonHeight));
            const float switchY = y + buttonHeight + kPad;
            const float switchWidth = 34.0f;
            float switchX = kPad;
            for (Button* button : {matchCaseButton_, wholeWordButton_, regexButton_}) {
                button->setBounds(Rect(switchX, switchY, switchWidth, buttonHeight));
                switchX += switchWidth + kPad;
            }
            if (replaceShown_) {
                const float y2 = switchY + buttonHeight + kPad;
                const float allWidth = 36.0f;
                const float oneWidth = 60.0f;
                float edge = kPad + width - closeWidth - kPad;   // the right edge of the Next button
                replaceAllButton_->setBounds(Rect(edge - allWidth, y2, allWidth, buttonHeight));
                edge -= allWidth + kPad;
                replaceButton_->setBounds(Rect(edge - oneWidth, y2, oneWidth, buttonHeight));
                edge -= oneWidth + kPad;
                replaceField_->setBounds(Rect(kPad, y2, (std::max)(edge - kPad, 30.0f), buttonHeight));
            }
        }
        text_->controller().ensureLayoutUpToDate();
        scroll_->updateLayout();
    }

    bool CodeEditorView::hasSelection() const {
        for (const text::TextRange& range : text_->selection().ranges()) {
            if (range.isValid() && range.length() > 0) {
                return true;
            }
        }
        return false;
    }

    void CodeEditorView::refreshHighlight() {
        if (loop_ != nullptr && highlightTimer_ != RunLoop::kInvalidTimerHandle) {
            loop_->cancelDelayed(highlightTimer_);
            highlightTimer_ = RunLoop::kInvalidTimerHandle;
        }
        const std::u16string& text = text_->text();
        text_->setStyledRanges(language_->styleRanges(text));

        // The folds the text has now, keeping closed the ones that were closed (matched by where they start).
        std::vector<text::TextFold> folds = language_->folds(text);
        const std::vector<text::TextFold>& current = text_->folds();
        for (text::TextFold& fold : folds) {
            fold.collapsed = std::any_of(current.begin(), current.end(), [&fold](const text::TextFold& old) {
                return old.collapsed && old.start == fold.start;
            });
        }
        if (folds != current) {
            text_->setFolds(std::move(folds));
        }
        if (findShown_) {
            updateFindStatus();   // the marks and the count follow the edit
        }
    }

    void CodeEditorView::scheduleHighlight() {
        RunLoop& loop = RunLoop::current();
        if (!loop) {
            refreshHighlight();   // no run loop (a test): there is nothing to wait for
            return;
        }
        loop_ = &loop;
        if (highlightTimer_ != RunLoop::kInvalidTimerHandle) {
            loop.cancelDelayed(highlightTimer_);
        }
        highlightTimer_ = loop.postDelayed(this, kHighlightDelay, [this]() {
            highlightTimer_ = RunLoop::kInvalidTimerHandle;
            refreshHighlight();
            return true;   // once
        });
    }

    void CodeEditorView::scheduleSyntaxCheck() {
        if (onCheckSyntax.empty()) {
            return;
        }
        RunLoop& loop = RunLoop::current();
        if (!loop) {
            checkSyntax();   // no run loop (a test): there is nothing to wait for
            return;
        }
        loop_ = &loop;
        if (syntaxTimer_ != RunLoop::kInvalidTimerHandle) {
            loop.cancelDelayed(syntaxTimer_);
        }
        syntaxTimer_ = loop.postDelayed(this, kSyntaxDelay, [this]() {
            syntaxTimer_ = RunLoop::kInvalidTimerHandle;
            checkSyntax();
            return true;   // once
        });
    }

    void CodeEditorView::checkSyntax() {
        if (loop_ != nullptr && syntaxTimer_ != RunLoop::kInvalidTimerHandle) {
            loop_->cancelDelayed(syntaxTimer_);
            syntaxTimer_ = RunLoop::kInvalidTimerHandle;
        }
        std::optional<SyntaxProblem> found;
        onCheckSyntax.syncCallFirst(*this, text(), found);
        problem_ = found;
        problemLabel_->setText(found ? "Line " + std::to_string(found->line) + ", col " + std::to_string(found->column) + ": " + found->message : std::string());
        problemLabel_->setVisible(found.has_value());
        onProblemChanged.syncCall(*this);
        layoutParts();
        applyMarks(findMarks_);
    }

    void CodeEditorView::applyMarks(std::vector<text::TextDecoration> findMarks) {
        findMarks_ = findMarks;
        if (problem_) {
            // From the reported column to its end (or the end of that line), at least one character and never past the text.
            const std::u16string& text = text_->text();
            const auto lineStart = [&text](int line) {
                std::size_t at = 0;
                for (int i = 1; i < line && at != std::u16string::npos; ++i) {
                    const std::size_t newline = text.find(u'\n', at);
                    at = newline == std::u16string::npos ? std::u16string::npos : newline + 1;
                }
                return at;
            };
            const std::size_t first = lineStart(problem_->line);
            if (first != std::u16string::npos) {
                const std::size_t lineEnd = (std::min)(text.find(u'\n', first), text.size());
                const std::size_t start = (std::min)(first + std::size_t(problem_->column - 1), lineEnd > first ? lineEnd - 1 : first);
                std::size_t end = lineEnd;
                const std::size_t lastStart = lineStart(problem_->endLine);
                if (problem_->endLine == problem_->line && lastStart != std::u16string::npos && problem_->endColumn - 1 > problem_->column - 1) {
                    end = (std::min)(lastStart + std::size_t(problem_->endColumn - 1), lineEnd);
                }
                text::TextDecoration mark;
                mark.start = start;
                mark.length = (std::max)(end, start + 1) - start;
                mark.kind = text::TextDecorationKind::Squiggle;
                mark.color = Color(BLRgba32(0xFFE86A6Au));
                mark.thickness = 1.5f;
                findMarks.push_back(mark);
            }
        }
        if (!findMarks.empty() || !text_->decorations().empty()) {
            text_->setDecorations(std::move(findMarks));
        }
    }

    void CodeEditorView::showFind() {
        openFindBar(replaceShown_);
    }

    void CodeEditorView::showReplace() {
        openFindBar(true);
    }

    void CodeEditorView::openFindBar(bool withReplace) {
        // A selection within one line is what the user wants to look for.
        if (hasSelection()) {
            const text::TextRange range = text_->selection().ranges()[0];
            const std::u16string picked = text_->text().substr(range.start(), range.length());
            if (picked.find(u'\n') == std::u16string::npos) {
                findField_->setText(picked);
            }
        }
        findShown_ = true;
        replaceShown_ = withReplace;
        applyFindVisibility();
        layoutParts();
        updateFindStatus();
        if (RootView* root = rootView()) {
            root->setFocusedSubView(findField_);
        }
        findField_->selectAll();
    }

    void CodeEditorView::applyFindVisibility() {
        for (View* view : std::initializer_list<View*>{findField_, findLabel_, findPrevButton_, findNextButton_, findCloseButton_, matchCaseButton_,
                                                       wholeWordButton_, regexButton_}) {
            view->setVisible(findShown_);
        }
        for (View* view : std::initializer_list<View*>{replaceField_, replaceButton_, replaceAllButton_}) {
            view->setVisible(findShown_ && replaceShown_);
        }
    }

    void CodeEditorView::hideFind() {
        if (!findShown_) {
            return;
        }
        findShown_ = false;
        applyFindVisibility();
        layoutParts();
        updateFindStatus();   // takes the marks off the text
        if (RootView* root = rootView()) {
            root->setFocusedSubView(text_);
        }
    }

    void CodeEditorView::setReplaceText(const std::string& text) {
        replaceField_->setText(utf8ToUtf16(text));
    }

    std::string CodeEditorView::replaceText() const {
        return utf16ToUtf8(replaceField_->text());
    }

    bool CodeEditorView::collectMatches(std::vector<FindMatch>& matches, bool withReplacements, bool& badPattern) const {
        matches.clear();
        badPattern = false;
        const std::u16string query = findField_->text();
        if (query.empty()) {
            return true;
        }
        const std::u16string& text = text_->text();
        const std::u16string with = replaceField_->text();
        const auto isWord = [](char16_t c) { return c == u'_' || std::iswalnum(wint_t(c)) != 0; };
        // Whole word: the edges of the match that are word characters must not touch another one.
        const auto wordOk = [&](std::size_t start, std::size_t length) {
            if (!wholeWord_) {
                return true;
            }
            const bool leftOk = !isWord(text[start]) || start == 0 || !isWord(text[start - 1]);
            const std::size_t end = start + length;
            const bool rightOk = !isWord(text[end - 1]) || end >= text.size() || !isWord(text[end]);
            return leftOk && rightOk;
        };

        if (regex_) {
            try {
                // The standard library has no char16_t regex; the wide copy has the same offsets.
                const std::wstring wide = toWideString(text);
                const std::wstring wideWith = toWideString(with);
                std::wregex pattern(toWideString(query), matchCase_ ? std::regex::ECMAScript : std::regex::ECMAScript | std::regex::icase);
                for (std::wsregex_iterator it(wide.begin(), wide.end(), pattern), end; it != end; ++it) {
                    const std::wsmatch& found = *it;
                    if (found.length(0) == 0 || !wordOk(std::size_t(found.position(0)), std::size_t(found.length(0)))) {
                        continue;
                    }
                    FindMatch match;
                    match.start = std::size_t(found.position(0));
                    match.length = std::size_t(found.length(0));
                    if (withReplacements) {
                        match.replacement = fromWide(found.format(wideWith));
                    }
                    matches.push_back(std::move(match));
                }
            } catch (const std::regex_error&) {
                matches.clear();
                badPattern = true;
                return false;
            }
            return true;
        }

        const bool exact = matchCase_ || hasUpper(query);
        const std::u16string hay = exact ? text : lowered(text);
        const std::u16string needle = exact ? query : lowered(query);
        for (std::size_t at = hay.find(needle); at != std::u16string::npos; at = hay.find(needle, at + needle.size())) {
            if (!wordOk(at, needle.size())) {
                continue;
            }
            FindMatch match;
            match.start = at;
            match.length = needle.size();
            if (withReplacements) {
                match.replacement = with;
            }
            matches.push_back(std::move(match));
        }
        return true;
    }

    void CodeEditorView::setFindOptions(bool matchCase, bool wholeWord, bool regex) {
        matchCase_ = matchCase;
        wholeWord_ = wholeWord;
        regex_ = regex;
        matchCaseButton_->setChecked(matchCase);
        wholeWordButton_->setChecked(wholeWord);
        regexButton_->setChecked(regex);
        findOptionsChanged();
    }

    void CodeEditorView::findOptionsChanged() {
        matchCase_ = matchCaseButton_->isChecked();
        wholeWord_ = wholeWordButton_->isChecked();
        regex_ = regexButton_->isChecked();
        if (!findText().empty() && findShown_) {
            const text::TextRange range = text_->selection().isEmpty() ? text::TextRange(0, 0) : text_->selection().ranges()[0];
            selectMatch(range.start(), false);
        }
        updateFindStatus();
    }

    bool CodeEditorView::replaceCurrent() {
        if (findField_->text().empty()) {
            return false;
        }
        std::vector<FindMatch> matches;
        bool bad = false;
        collectMatches(matches, true, bad);
        if (hasSelection()) {
            const text::TextRange range = text_->selection().ranges()[0];
            const auto current = std::find_if(matches.begin(), matches.end(), [&](const FindMatch& match) {
                return match.start == range.start() && match.length == range.length();
            });
            if (current != matches.end()) {
                text_->selection().clear();
                text_->model().replace(range, current->replacement);
                text_->caret().setPosition(text::TextPosition(range.start() + current->replacement.size()));
            }
        }
        return findNext(false);
    }

    std::size_t CodeEditorView::replaceAll() {
        std::vector<FindMatch> matches;
        bool bad = false;
        collectMatches(matches, true, bad);
        if (matches.empty()) {
            return 0;
        }
        text_->selection().clear();
        history_->beginGroup();
        for (auto it = matches.rbegin(); it != matches.rend(); ++it) {   // from the end, so the earlier offsets stay right
            text_->model().replace(text::TextRange(it->start, it->length), it->replacement);
        }
        history_->endGroup();
        updateFindStatus();
        return matches.size();
    }

    void CodeEditorView::setFindText(const std::string& text) {
        findField_->setText(utf8ToUtf16(text));
    }

    std::string CodeEditorView::findText() const {
        return utf16ToUtf8(findField_->text());
    }

    std::string CodeEditorView::findStatus() const {
        return findLabel_->text();
    }

    bool CodeEditorView::selectMatch(std::size_t from, bool backward) {
        std::vector<FindMatch> matches;
        bool bad = false;
        collectMatches(matches, false, bad);
        if (matches.empty()) {
            return false;
        }
        const FindMatch* chosen = nullptr;
        if (backward) {
            for (const FindMatch& match : matches) {
                if (match.start < from) {
                    chosen = &match;
                }
            }
            if (chosen == nullptr) {
                chosen = &matches.back();
            }
        } else {
            for (const FindMatch& match : matches) {
                if (match.start >= from) {
                    chosen = &match;
                    break;
                }
            }
            if (chosen == nullptr) {
                chosen = &matches.front();
            }
        }
        text_->selection().setRange(text::TextRange(chosen->start, chosen->length));
        text_->caret().setPosition(text::TextPosition(chosen->start + chosen->length));
        revealCaret();
        return true;
    }

    bool CodeEditorView::findNext(bool backward) {
        std::size_t from = 0;
        if (hasSelection()) {
            const text::TextRange range = text_->selection().ranges()[0];
            from = backward ? range.start() : range.end();
        } else if (text_->caret().position().isValid()) {
            from = text_->caret().position().offset();
        }
        const bool found = selectMatch(from, backward);
        updateFindStatus();
        return found;
    }

    void CodeEditorView::updateFindStatus() {
        const std::u16string query = findField_->text();
        if (query.empty() || !findShown_) {
            findLabel_->setText("");
            applyMarks({});
            return;
        }
        std::vector<FindMatch> matches;
        bool bad = false;
        collectMatches(matches, false, bad);
        if (bad) {
            applyMarks({});
            findLabel_->setText("Bad pattern");
            return;
        }
        const std::size_t selected = hasSelection() ? text_->selection().ranges()[0].start() : std::u16string::npos;
        std::size_t total = 0;
        std::size_t index = 0;
        std::vector<text::TextDecoration> marks;
        for (const FindMatch& found : matches) {
            ++total;
            const bool current = found.start == selected;
            if (current) {
                index = total;
            }
            text::TextDecoration mark;
            mark.start = found.start;
            mark.length = found.length;
            mark.kind = text::TextDecorationKind::Background;
            mark.color = Color(BLRgba32(current ? 0xB0FF9A1Au : 0x70E6C229u));
            marks.push_back(mark);
            if (current) {
                text::TextDecoration frame = mark;
                frame.kind = text::TextDecorationKind::Box;
                frame.color = Color(BLRgba32(0xFFFF9A1Au));
                frame.thickness = 1.5f;
                marks.push_back(frame);
            }
        }
        applyMarks(std::move(marks));
        if (total == 0) {
            findLabel_->setText("No match");
        } else if (index == 0) {
            findLabel_->setText(std::to_string(total) + " found");
        } else {
            findLabel_->setText(std::to_string(index) + " of " + std::to_string(total));
        }
    }

    // Scrolls the view just enough to show the caret's line (centred when it was off screen).
    void CodeEditorView::revealCaret() {
        text_->controller().ensureLayoutUpToDate();
        const Rect caret = text_->controller().caretDocumentRect();
        if (caret.height() <= 0.0f) {
            return;
        }
        ScrollBar* bar = scroll_->vBar();
        const float view = scroll_->bounds().height();
        if (caret.top() < bar->value() || caret.bottom() > bar->value() + view) {
            bar->setValue((std::max)(caret.top() - view * 0.5f, 0.0f));
        }
    }

}
