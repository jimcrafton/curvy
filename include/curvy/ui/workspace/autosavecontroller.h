#pragma once

#include "curvy/ui/workspace/workspacecontext.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/filelock.h>
#include <newui/runloop.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class DocumentsController;

    // An autosave left in the autosave folder: the copy, the file it was a copy of (empty: a document never saved), the name to show and
    // when it was written.
    // @reflect ignore=true
    struct AutosaveFile {
        std::string path;
        std::string source;
        std::string name;
        std::filesystem::file_time_type written;
    };

    // Autosave and recovery (tracker DG-19): every Settings::autosaveMinutes, when the open document has edits that are not saved and not
    // autosaved yet and nothing runs in the background, writes it with the native writer (DocumentsController::saveCopy, the background
    // save) into its own file in the autosave folder; a clean save, a New, an Open or closing the window deletes that file. At start, files
    // left there (a crash) are offered once: recover (the newest opens, unsaved, its title saying "recovered") or discard them all. The
    // documents' own files are never written. Docs: docs/architecture.md. Owned by the root view; whoever owns what it is given frees it first.
    // @reflect ignore=true
    class AutosaveController : public newui::Controller {
    public:
        using Clock = std::chrono::steady_clock;

        // `folder` is where the autosaves go (created when first needed); empty switches autosave and recovery off.
        AutosaveController(WorkspaceContext& context, DocumentsController& documents, std::string folder);

        const std::string& folder() const { return folder_; }
        // The open document's autosave file, once one was written for it (empty before).
        const std::string& currentFile() const { return current_; }

        // Starts an autosave when one is due at `now`: autosave is on, the document has edits that are neither saved nor autosaved,
        // nothing runs in the background and autosaveMinutes have passed since the document was shown or last autosaved. The timer calls
        // it every 15 seconds with Clock::now(). Returns whether it started one.
        bool autosaveIfDue(Clock::time_point now);
        // The same without the time: starts an autosave if there is anything to write.
        bool autosaveNow();
        // Writes it before returning, if there is anything to write: just before any file dialog opens, as the Windows dialog can crash
        // (tracker EX-36). Returns whether it wrote one.
        bool autosaveAtOnce();
        // The open document is gone for good (the window closes after its changes were saved or discarded): its autosave is deleted.
        void documentClosed();

        // The autosave files in the folder that are left over: not the open document's, and not one another running curvy keeps (it holds
        // the <autosave>.lock beside it), newest first.
        std::vector<AutosaveFile> leftovers() const;
        // Whether a running curvy (this one or another) keeps an autosave of `documentPath` (it holds the lock beside it): that curvy has
        // the file open with changes. A file open without changes leaves no trace here.
        bool keptByRunningCurvy(const std::string& documentPath) const;
        // When autosaves are left (a crash), asks once whether to recover them: yes opens the newest (the others are offered again at the
        // next start), no deletes them all. The workspace posts it at start.
        void offerRecovery();
        // The question offerRecovery asks, with the files; the answer: recover. A Yes/No message box unless a listener (a test) returns
        // Handled.
        newui::Delegate<AutosaveController, const std::vector<AutosaveFile>&, bool&> askRecover;

        // The file a document's autosave goes to: named from its file (stem and a hash of the full path, so two "logo.curvy" in different
        // folders do not meet; -2, -3 when another running curvy keeps that name), or the first free Untitled-<n> for a document never saved.
        std::string fileFor(const std::string& documentPath) const;

    protected:
        void beforeDestruction() override;

    private:
        bool canWrite() const;
        // Makes current_ ready for the document; false when it cannot be written now.
        bool prepare();
        void written(const std::string& path, bool ok);
        void removeCurrent();
        void documentShown();
        void startTimer();

        WorkspaceContext& context_;
        DocumentsController& documents_;
        std::string folder_;
        std::string current_;
        newui::FileLock lock_;   // on current_ + ".lock" while current_ is set: other copies of curvy leave it alone
        std::uint64_t replaceCount_ = 0;                    // the document current_ belongs to
        std::optional<std::uint64_t> writtenEdits_;        // its editCount when it was last autosaved, saved or replaced
        std::uint64_t writingEdits_ = 0;
        Clock::time_point lastWrite_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
    };

}
