#include "curvy/ui/workspace/autosavecontroller.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <newui/dialogs.h>
#include <newui/filelock.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr const char* kSourceSuffix = ".source";   // beside each autosave: the path of the file it is a copy of
        constexpr const char* kLockSuffix = ".lock";       // beside each autosave: held while a running curvy keeps it

        std::string lockOf(const std::filesystem::path& autosave) {
            return std::filesystem::path(autosave).concat(kLockSuffix).u8string();
        }

        // Another running curvy (or this one) keeps this autosave: it is not left over from a crash, and not free to take.
        bool inUse(const std::filesystem::path& autosave) {
            return fileLockHeld(lockOf(autosave));
        }

        std::filesystem::path pathOf(const std::string& text) {
            return std::filesystem::u8path(text);
        }

        std::string normalizedKey(const std::string& path) {
            std::error_code problem;
            std::filesystem::path full = std::filesystem::absolute(pathOf(path), problem);
            std::string text = (problem ? pathOf(path) : full.lexically_normal()).u8string();
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        bool samePath(const std::string& a, const std::string& b) {
            return !a.empty() && !b.empty() && normalizedKey(a) == normalizedKey(b);
        }

        std::string readSource(const std::filesystem::path& autosave) {
            std::ifstream in(std::filesystem::path(autosave).concat(kSourceSuffix), std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
                text.pop_back();
            }
            return text;
        }

        void removeAutosave(const std::filesystem::path& autosave) {
            std::error_code problem;
            std::filesystem::remove(autosave, problem);
            std::filesystem::remove(std::filesystem::path(autosave).concat(kSourceSuffix), problem);
            std::filesystem::remove(pathOf(lockOf(autosave)), problem);   // one a crash left: nobody holds it
        }

    }

    AutosaveController::AutosaveController(WorkspaceContext& context, DocumentsController& documents, std::string folder)
        : context_(context), documents_(documents), folder_(std::move(folder)), lastWrite_(Clock::now()) {
        connect(documents_.onShown, [this](DocumentsController&) {   // an Open, a recovery
            documentShown();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(documents_.onPageChanged, [this](DocumentsController&) {   // a New (and Setup, which replaces nothing)
            documentShown();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(documents_.onRecentDocumentsChanged, [this](DocumentsController&) {   // after a save or an open that worked
            if (!context_.document.isModified()) {
                removeCurrent();
                writtenEdits_ = context_.document.editCount();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(documents_.onCopySaved, [this](DocumentsController&, const std::string& path, bool ok) {
            written(path, ok);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(documents_.onRecovered, [this](DocumentsController&, const std::string& copy, bool ok) {
            if (ok) {
                current_ = copy;   // it goes on being this document's autosave: a save or a close deletes it
                lock_.acquire(lockOf(pathOf(current_)));
                replaceCount_ = context_.document.replaceCount();
                writtenEdits_ = context_.document.editCount();
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(Dialog::onFileDialogOpening(), [this](FileDialogRequest&) {
            autosaveAtOnce();
            return SyncReturn(SyncReturn::Ignored);
        });
        replaceCount_ = context_.document.replaceCount();
        writtenEdits_ = context_.document.editCount();
        if (!folder_.empty()) {
            context_.loop.post(this, [this]() { startTimer(); });
        }
    }

    void AutosaveController::startTimer() {
        timer_ = context_.loop.postDelayed(this, std::chrono::seconds(15), [this]() {
            autosaveIfDue(Clock::now());
            return false;
        });
    }

    void AutosaveController::beforeDestruction() {
        context_.loop.cancelPosts(this);
        timer_ = RunLoop::kInvalidTimerHandle;
        Controller::beforeDestruction();
    }

    void AutosaveController::documentShown() {
        if (context_.document.replaceCount() == replaceCount_) {
            return;
        }
        removeCurrent();   // the document it belonged to was replaced, after its changes were saved or discarded
        replaceCount_ = context_.document.replaceCount();
        writtenEdits_ = context_.document.editCount();
        lastWrite_ = Clock::now();
    }

    bool AutosaveController::canWrite() const {
        if (folder_.empty() || !context_.settings.autosave || !context_.model.documentOpen() || !context_.document.isModified()) {
            return false;
        }
        if (writtenEdits_ && *writtenEdits_ == context_.document.editCount()) {
            return false;
        }
        return !documents_.busy() && context_.tasks.pending() == 0;
    }

    bool AutosaveController::autosaveIfDue(Clock::time_point now) {
        if (now - lastWrite_ < std::chrono::minutes((std::max)(context_.settings.autosaveMinutes, 1)) || !canWrite()) {
            return false;
        }
        return autosaveNow();
    }

    bool AutosaveController::autosaveNow() {
        if (!canWrite() || !prepare()) {
            return false;
        }
        documents_.saveCopy(current_);
        return documents_.busy();
    }

    bool AutosaveController::autosaveAtOnce() {
        if (!canWrite() || !prepare()) {
            return false;
        }
        documents_.saveCopyNow(current_);
        return writtenEdits_ == writingEdits_;
    }

    bool AutosaveController::prepare() {
        std::error_code problem;
        std::filesystem::create_directories(pathOf(folder_), problem);
        const std::string source = context_.document.filePath();
        if (current_.empty()) {
            current_ = fileFor(source);
            if (samePath(current_, source)) {
                current_.clear();   // the document was saved into the autosave folder under this very name: never write over it
                return false;
            }
            if (!lock_.acquire(lockOf(pathOf(current_)))) {
                current_.clear();   // another curvy took the name a moment ago: the next tick picks another
                return false;
            }
        }
        {
            std::ofstream out(pathOf(current_ + kSourceSuffix), std::ios::binary | std::ios::trunc);
            out << source;
        }
        writingEdits_ = context_.document.editCount();
        return true;
    }

    void AutosaveController::written(const std::string& path, bool ok) {
        lastWrite_ = Clock::now();
        if (ok && path == current_) {
            writtenEdits_ = writingEdits_;
        }
    }

    void AutosaveController::removeCurrent() {
        if (!current_.empty()) {
            lock_.release();
            removeAutosave(pathOf(current_));
            current_.clear();
        }
    }

    void AutosaveController::documentClosed() {
        removeCurrent();
    }

    std::string AutosaveController::fileFor(const std::string& documentPath) const {
        const std::filesystem::path folder = pathOf(folder_);
        if (!documentPath.empty()) {
            std::uint32_t hash = 2166136261u;   // FNV-1a of the full path, so the same file always gets the same autosave
            for (const char c : normalizedKey(documentPath)) {
                hash = (hash ^ std::uint8_t(c)) * 16777619u;
            }
            char hex[9];
            std::snprintf(hex, sizeof(hex), "%08x", unsigned(hash));
            const std::string stem = pathOf(documentPath).stem().u8string() + "-" + hex;
            for (int n = 1;; ++n) {   // the same file open in two copies of curvy: the second gets <stem>-2
                const std::filesystem::path candidate = folder / pathOf(stem + (n == 1 ? std::string() : "-" + std::to_string(n)) + ".curvy");
                if (samePath(candidate.u8string(), current_) || !inUse(candidate)) {   // the lock this copy holds is its own
                    return candidate.u8string();
                }
            }
        }
        for (int n = 1;; ++n) {
            const std::filesystem::path candidate = folder / ("Untitled-" + std::to_string(n) + ".curvy");
            std::error_code problem;
            if (!std::filesystem::exists(candidate, problem) && !inUse(candidate)) {
                return candidate.u8string();
            }
        }
    }

    std::vector<AutosaveFile> AutosaveController::leftovers() const {
        std::vector<AutosaveFile> files;
        if (folder_.empty()) {
            return files;
        }
        std::error_code problem;
        for (const auto& entry : std::filesystem::directory_iterator(pathOf(folder_), problem)) {
            if (!entry.is_regular_file(problem) || entry.path().extension() != ".curvy" || samePath(entry.path().u8string(), current_) ||
                inUse(entry.path())) {
                continue;   // not a leftover: this copy's own, or one another running curvy keeps
            }
            AutosaveFile file;
            file.path = entry.path().u8string();
            file.source = readSource(entry.path());
            file.name = file.source.empty() ? entry.path().stem().u8string() : pathOf(file.source).filename().u8string();
            file.written = entry.last_write_time(problem);
            files.push_back(std::move(file));
        }
        std::sort(files.begin(), files.end(), [](const AutosaveFile& a, const AutosaveFile& b) { return a.written > b.written; });
        return files;
    }

    bool AutosaveController::keptByRunningCurvy(const std::string& documentPath) const {
        if (folder_.empty()) {
            return false;
        }
        std::error_code problem;
        for (const auto& entry : std::filesystem::directory_iterator(pathOf(folder_), problem)) {
            if (entry.is_regular_file(problem) && entry.path().extension() == ".curvy" && samePath(readSource(entry.path()), documentPath) &&
                inUse(entry.path())) {
                return true;
            }
        }
        return false;
    }

    void AutosaveController::offerRecovery() {
        const std::vector<AutosaveFile> files = leftovers();
        if (files.empty()) {
            return;
        }
        bool recover = false;
        if (!askRecover.syncCallFirst(*this, files, recover).handled()) {
            std::ostringstream text;
            text << "curvy did not close normally. "
                 << (files.size() == 1 ? "An autosaved document was left:\n\n" : std::to_string(files.size()) + " autosaved documents were left:\n\n");
            for (const AutosaveFile& file : files) {
                text << "    " << file.name << (file.source.empty() ? " (never saved)" : "") << "\n";
            }
            text << "\nRecover " << (files.size() == 1 ? "it" : "the newest, " + files.front().name + " (the others are offered again next time)")
                 << "? No discards " << (files.size() == 1 ? "it." : "them all.");
            recover = Dialog::showMessageBox(context_.frame.frameHandle(), text.str(), "Recover autosaved documents", MessageBoxButtons::YesNo,
                                             MessageBoxIcon::Question) == DialogResult::Yes;
        }
        if (!recover) {
            for (const AutosaveFile& file : files) {
                removeAutosave(pathOf(file.path));
            }
            context_.model.say(files.size() == 1 ? "Discarded the autosaved document" : "Discarded " + std::to_string(files.size()) + " autosaved documents");
            return;
        }
        documents_.recoverFile(files.front().path, files.front().source);
    }

}
