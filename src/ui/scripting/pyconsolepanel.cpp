#include "curvy/ui/scripting/pyconsolepanel.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/base/utf8.h"

#include <newui/keyboard_constants.h>

#include <algorithm>
#include <chrono>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 6.0f;
        constexpr float kInputHeight = 26.0f;
        constexpr float kCancelWidth = 64.0f;

        // A single-line field handles Up and Down itself (the caret jumps to either end), before any listener of the field sees them,
        // so the history keys are taken here.
        class HistoryController : public TextController {
        public:
            explicit HistoryController(Control& owner) : TextController(owner) {}

            newui::Delegate<HistoryController, int> onRecall;   // Up -1, Down +1

            SyncReturn handleKeyDown(std::uint32_t keyMask, int keyCharVal, int repeatCount, std::uint32_t vkCode) override {
                if ((vkCode == vkUpArrow || vkCode == vkDownArrow) && (keyMask & (kmCtrl | kmAlt | kmShift)) == 0) {
                    onRecall.syncCall(*this, vkCode == vkUpArrow ? -1 : 1);
                    return SyncReturn::Handled;
                }
                return TextController::handleKeyDown(keyMask, keyCharVal, repeatCount, vkCode);
            }
        };
    }

    PyConsolePanel::PyConsolePanel(ScriptConsole& console, SketchDocument* document) : Panel("pyconsole", "Python Console"), console_(console), document_(document) {
        const Theme& theme = Theme::current();
        scroll_ = new ScrollView();
        scroll_->setName("pyConsoleScroll");
        body().addChild(scroll_);
        output_ = new TextControl();
        output_->setName("pyConsoleOutput");
        output_->inputTraits().setReadOnly(true);
        output_->setTextColor(theme.textColor());
        scroll_->addChild(output_);

        input_ = new TextField();
        input_->setName("pyConsoleInput");
        auto* history = new HistoryController(*input_);
        connect(history->onRecall, [this](HistoryController&, int direction) {
            recall(direction);
            return SyncReturn::Handled;
        });
        input_->setController(history);
        input_->caret().setColor(theme.textColor());
        body().addChild(input_);

        cancel_ = new Button();
        cancel_->setName("pyConsoleCancel");
        cancel_->setText("Cancel");
        body().addChild(cancel_);
        cancel_->setVisible(false);
        cancel_->onClick += [this](Control&) {
            cancelRun();
            return SyncReturn::Handled;
        };

        input_->onReturnPressed += [this](TextField&) {
            if (running_) {
                return SyncReturn::Handled;
            }
            const std::string code = input();
            setInput("");
            execute(code);
            return SyncReturn::Handled;
        };
        body().onSizeChanged += [this](View&, const Size&) {
            layoutParts();
            return SyncReturn::Ignored;
        };
        setPreferredBodyHeight(220.0f);
        layoutParts();
    }

    void PyConsolePanel::beforeDestruction() {
        if (running_) {
            console_.abort();   // the script's thread would otherwise outlive the document it edits
        }
        if (loop_ != nullptr) {
            loop_->cancelPosts(this);
        }
        Panel::beforeDestruction();
    }

    void PyConsolePanel::layoutParts() {
        const Rect own = body().bounds();
        body().setContentSize(Size(own.width(), own.height()));
        const float width = (std::max)(own.width() - 2.0f * kPad, 40.0f);
        const float outputHeight = (std::max)(own.height() - kInputHeight - 3.0f * kPad, 20.0f);
        scroll_->setBounds(Rect(kPad, kPad, width, outputHeight));
        const float cancelWidth = running_ ? kCancelWidth + kPad : 0.0f;
        input_->setBounds(Rect(kPad, kPad * 2.0f + outputHeight, (std::max)(width - cancelWidth, 20.0f), kInputHeight));
        const float cancelHeight = cancel_->desiredSize().height;
        cancel_->setBounds(Rect(kPad + width - kCancelWidth, kPad * 2.0f + outputHeight + (kInputHeight - cancelHeight) * 0.5f, kCancelWidth, cancelHeight));
        // The scroll view sizes its bar from the text's last layout, which is the old text until this; then the newest line is shown.
        output_->controller().ensureLayoutUpToDate();
        scroll_->updateLayout();
        ScrollBar* bar = scroll_->vBar();
        bar->setValue(bar->maxValue());
    }

    void PyConsolePanel::setTranscript(const std::u16string& text) {
        output_->inputTraits().setReadOnly(false);   // read-only vetoes every change, this one included
        output_->setText(text);
        output_->inputTraits().setReadOnly(true);
        layoutParts();
    }

    void PyConsolePanel::execute(const std::string& code) {
        if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
            return;
        }
        if (history_.empty() || history_.back() != code) {
            history_.push_back(code);
        }
        recallAt_ = history_.size();
        runAndShow(code, ">>> " + code + "\n");
    }

    void PyConsolePanel::runScript(const std::string& code, const std::string& name) {
        if (code.find_first_not_of(" \t\r\n") == std::string::npos) {
            return;
        }
        runAndShow(code, ">>> run " + name + "\n");
    }

    std::string PyConsolePanel::errorText(const ScriptResult& result) {
        if (result.ok) {
            return std::string();
        }
        return result.error + (result.error.empty() || result.error.back() != '\n' ? "\n" : "");
    }

    void PyConsolePanel::runAndShow(const std::string& code, const std::string& echo) {
        if (running_) {
            return;
        }
        const std::u16string before = output_->text();
        if (!console_.canRunInBackground()) {
            // The window cannot repaint while the script blocks the thread, so the "running" line is painted first and replaced afterwards.
            setTranscript(before + utf8ToUtf16(echo + "running... (Esc cancels)\n"));
            onBeforeRun(*this);
            const ScriptResult result = console_.run(code, document_, selection_);
            setTranscript(before + utf8ToUtf16(echo + result.output + errorText(result)));
            onExecuted(*this);
            onFinished(*this, result);
            return;
        }
        before_ = before;
        echo_ = echo;
        if (!console_.runInBackground(code, document_, selection_, [this](const ScriptResult& result) { finishRun(result); })) {
            setTranscript(before + utf8ToUtf16(echo + "A script is already running\n"));
            return;
        }
        running_ = true;
        cancel_->setVisible(true);
        showRunning();
        RunLoop& loop = RunLoop::current();
        if (loop) {   // no loop in a test: the transcript is refreshed when the result arrives
            timer_ = loop.postDelayed(this, std::chrono::milliseconds(100), [this]() {
                showRunning();
                return false;
            });
            loop_ = &loop;
        }
        onRunningChanged(*this, true);
    }

    void PyConsolePanel::showRunning() {
        const ScriptProgress progress = console_.progress();
        std::string status = "running...";
        if (progress.fraction >= 0.0f) {
            status += " " + std::to_string(int(progress.fraction * 100.0f + 0.5f)) + "%";
        }
        if (!progress.message.empty()) {
            status += " " + progress.message;
        }
        setTranscript(before_ + utf8ToUtf16(echo_ + console_.outputSoFar() + status + " (Esc cancels)\n"));
    }

    void PyConsolePanel::finishRun(const ScriptResult& result) {
        if (timer_ != RunLoop::kInvalidTimerHandle) {
            loop_->cancelDelayed(timer_);
            timer_ = RunLoop::kInvalidTimerHandle;
        }
        running_ = false;
        cancel_->setVisible(false);
        setTranscript(before_ + utf8ToUtf16(echo_ + result.output + errorText(result)));
        onRunningChanged(*this, false);
        onExecuted(*this);
        onFinished(*this, result);
    }

    void PyConsolePanel::cancelRun() {
        if (running_) {
            console_.cancel();
        }
    }

    void PyConsolePanel::clear() {
        setTranscript(u"");
    }

    void PyConsolePanel::setInput(const std::string& text) {
        input_->setText(utf8ToUtf16(text));
    }

    std::string PyConsolePanel::input() const {
        const std::u16string& text = input_->text();
        return utf16ToUtf8(text);
    }

    void PyConsolePanel::recall(int direction) {
        if (history_.empty()) {
            return;
        }
        const long next = long(recallAt_) + direction;
        if (next < 0) {
            return;
        }
        if (next >= long(history_.size())) {
            recallAt_ = history_.size();
            setInput("");
            return;
        }
        recallAt_ = std::size_t(next);
        setInput(history_[recallAt_]);
    }

}
