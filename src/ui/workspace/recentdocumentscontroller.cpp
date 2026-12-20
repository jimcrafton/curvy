#include "curvy/ui/workspace/recentdocumentscontroller.h"

#include "curvy/base/timetext.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/autosavecontroller.h"
#include "curvy/ui/workspace/commandscontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/workspace/settingscontroller.h"
#include "curvy/ui/workspace/workspacemodel.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        std::string normalized(const std::string& path) {
            std::error_code problem;
            const std::filesystem::path full = std::filesystem::absolute(std::filesystem::u8path(path), problem);
            return problem ? path : full.lexically_normal().u8string();
        }

        std::time_t toTime(std::filesystem::file_time_type written) {
            const auto now = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(
                                                                    written - std::filesystem::file_time_type::clock::now());
            return std::chrono::system_clock::to_time_t(now);
        }

    }

    RecentDocumentsController::RecentDocumentsController(WorkspaceContext& context, DocumentsController& documents, const AutosaveController& autosave,
                                                         CommandsController& commands, SettingsController& settings, RecentDocumentsView& view)
        : context_(context), documents_(documents), autosave_(autosave), commands_(commands), settingsController_(settings), view_(view) {
        connect(view_.onOpen, [this](RecentDocumentsView&, const std::string& path) {
            open(path);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(view_.onAddMenu, [this](RecentDocumentsView&, const Point& screen) {
            onMenu(*this, addMenuEntries(), screen);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(view_.onListMenu, [this](RecentDocumentsView&, const Point& screen) {
            onMenu(*this, listMenuEntries(), screen);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(documents_.onRecentDocumentsChanged, [this](DocumentsController&) {   // an open or a save: the snapshot may be new
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(documents_.onShown, [this](DocumentsController&) {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(context_.model.onChanged, [this](Model&) {
            documentStateChanged();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(settingsController_.onApplied, [this](SettingsController&) {   // Recent files may be fewer
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    const RecentDocumentsController::FileInfo& RecentDocumentsController::infoOf(const std::string& path) {
        std::error_code problem;
        const std::filesystem::file_time_type written = std::filesystem::last_write_time(std::filesystem::u8path(path), problem);
        auto found = files_.find(path);
        if (found != files_.end() && !problem && found->second.written == written) {
            return found->second;
        }
        FileInfo info;
        info.written = written;
        if (std::optional<CurvyFileInfo> read = readCurvyFileInfo(path)) {
            info.saved = read->saved;
            info.snapshot = read->snapshot;
            info.toDraw = info.snapshot.is_empty();
        }
        if (info.saved.empty() && !problem) {
            info.saved = formatIsoUtc(toTime(written));
        }
        FileInfo& kept = files_[path];
        kept = std::move(info);
        return kept;
    }

    std::string RecentDocumentsController::currentPath() const {
        if (!context_.model.documentOpen() || context_.document.filePath().empty()) {
            return std::string();
        }
        return normalized(context_.document.filePath());
    }

    void RecentDocumentsController::refresh() {
        bool dropped = false;
        const std::vector<std::string> paths = context_.settings.existingRecentDocuments(&dropped);
        if (dropped) {
            settingsController_.save();
        }
        const std::string current = currentPath();
        const bool unsaved = context_.model.documentUnsaved();
        shownDocument_ = current + "|" + context_.model.documentName();
        shownUnsaved_ = unsaved;

        std::vector<RecentDocumentEntry> entries;
        std::vector<std::string> signature;
        for (const std::string& path : paths) {
            const FileInfo& info = infoOf(path);
            RecentDocumentEntry entry;
            entry.path = path;
            entry.name = std::filesystem::u8path(path).stem().u8string();
            entry.saved = info.saved;
            entry.snapshot = info.snapshot;
            entry.current = !current.empty() && normalized(path) == current;
            entry.unsaved = entry.current && unsaved;
            signature.push_back(path + "|" + info.saved + "|" + std::to_string(info.written.time_since_epoch().count()) + "|" +
                                (entry.current ? "c" : "") + (entry.unsaved ? "u" : "") + (entry.snapshot.is_empty() ? "" : "s"));
            entries.push_back(std::move(entry));
        }
        listed_ = paths;
        drawSnapshotsLater();
        if (signature == shownSignature_ && signature.size() == view_.entries().size()) {
            return;
        }
        shownSignature_ = std::move(signature);
        view_.setEntries(std::move(entries));
    }

    void RecentDocumentsController::drawSnapshotsLater() {
        if (drawPosted_) {
            return;
        }
        const bool anyToDraw = std::any_of(listed_.begin(), listed_.end(), [this](const std::string& path) {
            const auto found = files_.find(path);
            return found != files_.end() && found->second.toDraw;
        });
        if (!anyToDraw) {
            return;
        }
        try {
            context_.loop.postDelayed(this, std::chrono::milliseconds(50), [this]() {
                if (documents_.busy()) {
                    return false;   // a load, save or autosave runs: try again at the next tick
                }
                drawPosted_ = false;
                if (drawNextSnapshot()) {
                    refresh();   // shows it, and posts the next file's
                }
                return true;
            });
            drawPosted_ = true;
        } catch (const std::exception&) {
            // postDelayed throws before the loop runs (a window under test): drawNextSnapshot is then called directly
        }
    }

    bool RecentDocumentsController::drawNextSnapshot() {
        for (const std::string& path : listed_) {
            auto found = files_.find(path);
            if (found == files_.end() || !found->second.toDraw) {
                continue;
            }
            FileInfo& info = found->second;
            info.toDraw = false;   // drawn once per change of the file, whether or not it loads
            lastStored_.reset();
            if (scratch_ == nullptr) {
                scratch_ = createOwned<SketchDocument>();
            }
            const std::filesystem::path file = std::filesystem::u8path(path);
            std::error_code problem;
            const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, problem);
            std::string original;
            {
                std::ifstream in(file, std::ios::binary);
                original.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            if (scratch_->load(path)) {
                info.snapshot = renderPageSnapshot(*scratch_);
                const std::string current = currentPath();
                const bool openHere = !current.empty() && normalized(path) == current;
                if (!problem && !info.snapshot.is_empty() && !openHere && !documents_.busy() && !autosave_.keptByRunningCurvy(path)) {
                    lastStored_ = storeSnapshotInFile(*scratch_, path, original, written, encodePng(info.snapshot));
                }
            }
            scratch_->newBlank("scratch", 1.0f, 1.0f);   // lets the loaded graph go
            return true;
        }
        return false;
    }

    void RecentDocumentsController::beforeDestruction() {
        context_.loop.cancelPosts(this);
        drawPosted_ = false;
        Controller::beforeDestruction();
    }

    void RecentDocumentsController::documentStateChanged() {
        const std::string document = currentPath() + "|" + context_.model.documentName();
        if (document == shownDocument_ && context_.model.documentUnsaved() == shownUnsaved_) {
            return;
        }
        refresh();
    }

    void RecentDocumentsController::open(const std::string& path) {
        const std::string current = currentPath();
        if (!current.empty() && normalized(path) == current) {
            context_.model.say(std::filesystem::u8path(path).filename().u8string() + " is the open document");
            return;
        }
        documents_.openFile(path);
    }

    std::vector<PanelMenuEntry> RecentDocumentsController::addMenuEntries() {
        return {commands_.menuEntry("dialog.new", "New..."), commands_.menuEntry("file.open", "Open...")};
    }

    std::vector<PanelMenuEntry> RecentDocumentsController::listMenuEntries() {
        refresh();
        std::vector<PanelMenuEntry> entries;
        for (const RecentDocumentEntry& document : view_.entries()) {
            PanelMenuEntry entry;
            entry.text = document.name;
            entry.checked = document.current;
            entry.shortcut = savedAgoText(document.saved, std::time(nullptr));
            const std::string path = document.path;
            entry.run = [this, path] { open(path); };
            entries.push_back(std::move(entry));
        }
        if (entries.empty()) {
            PanelMenuEntry none;
            none.text = "No recent documents";
            none.run = [] {};
            entries.push_back(std::move(none));
        }
        return entries;
    }

}
