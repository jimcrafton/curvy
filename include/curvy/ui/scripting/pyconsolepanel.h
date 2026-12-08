#pragma once

#include "curvy/ui/workspace/panel.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/runloop.h>

#include <string>
#include <vector>

namespace curvy {

    // The Python console of the right dock: a read-only transcript above one input line. Enter runs the line in the console's scope
    // (`doc` is the document, `network` its graph); what it printed, or the traceback, is appended to the transcript. Up and Down in the
    // input walk the lines run before. The console and the document must outlive the panel's use; the owner calls setDocument() when the
    // active document changes. When the console has a main-thread poster scripts run in the background (the window stays alive, a Cancel
    // button shows, output and progress appear as they come); without one (tests) they run on the calling thread and block it.
    // @reflect ignore=true
    class PyConsolePanel : public Panel {
    public:
        PyConsolePanel(ScriptConsole& console, SketchDocument* document);

        void setDocument(SketchDocument* document) { document_ = document; }
        // The editor's selection, which scripts see as `selection`; null (the default) leaves it None.
        void setSelection(SelectionModel* selection) { selection_ = selection; }

        // Runs `code` as if typed and Entered: echoes it, runs it, shows the result. Blank code does nothing.
        void execute(const std::string& code);
        // Runs a whole script (from the script editor): the transcript shows `>>> run <name>` instead of the code, and the input history
        // is left alone.
        void runScript(const std::string& code, const std::string& name);
        void clear();

        bool running() const { return running_; }
        // Stops the script that runs in the background (the Cancel button does the same).
        void cancelRun();

        // Fired with the result of every run, once it is shown (the owner of a command-line `--run` reports it and sets the exit code).
        newui::Delegate<PyConsolePanel, const ScriptResult&> onFinished;

        // Fired with true when a background script starts and false when its result is shown.
        newui::Delegate<PyConsolePanel, bool> onRunningChanged;

        // Fired right before a script starts, after the transcript shows that it is running: the owner paints the window now, because
        // nothing is painted until the script returns.
        newui::Delegate<PyConsolePanel> onBeforeRun;
        // Fired after a script ran, so the owner can repaint what it may have changed.
        newui::Delegate<PyConsolePanel> onExecuted;

        // What the panel shows, for tests.
        const std::wstring& transcript() const { return output_->text(); }
        void setInput(const std::string& text);
        std::string input() const;
        // As the Up (-1) and Down (+1) keys do.
        void recall(int direction);

    protected:
        void beforeDestruction() override;

    private:
        static std::wstring widen(const std::string& text);
        void runAndShow(const std::string& code, const std::string& echo);
        void showRunning();
        void finishRun(const ScriptResult& result);
        static std::string errorText(const ScriptResult& result);
        void setTranscript(const std::wstring& text);
        void layoutParts();

        bool running_ = false;
        std::wstring before_;
        std::string echo_;
        newui::Button* cancel_ = nullptr;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        newui::RunLoop* loop_ = nullptr;   // the one the progress timer was queued on
        ScriptConsole& console_;
        SketchDocument* document_;
        SelectionModel* selection_ = nullptr;
        newui::ScrollView* scroll_ = nullptr;   // holds output_: scroll bar and wheel
        newui::TextControl* output_ = nullptr;
        newui::TextField* input_ = nullptr;
        std::vector<std::string> history_;
        std::size_t recallAt_ = 0;
    };

}
