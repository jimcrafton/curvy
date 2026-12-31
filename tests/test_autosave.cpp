#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/autosavecontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/dialogs.h>
#include <newui/filelock.h>
#include <newui/frame.h>
#include <newui/runloop.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include <windows.h>

namespace {

    using Clock = curvy::AutosaveController::Clock;

    std::string fileText(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    // The autosave folder is beside the settings file, so each test has a folder of its own (and each test process: they run in parallel).
    class AutosaveTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            const ::testing::TestInfo* info = ::testing::UnitTest::GetInstance()->current_test_info();
            folder_ = std::filesystem::temp_directory_path() / ("curvyAutosave-" + std::to_string(::GetCurrentProcessId()) + "-" + info->name());
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            prepare();
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove_all(folder_);
        }

        // Before the workspace is made (files a crash left).
        virtual void prepare() {}

        std::string settingsPath() const override { return (folder_ / "settings.json5").u8string(); }

        std::filesystem::path autosaveFolder() const { return folder_ / "autosave"; }
        curvy::AutosaveController& autosave() { return window().autosave(); }
        curvy::SketchDocument& document() { return window().document(); }

        std::vector<std::string> autosaves() const {
            std::vector<std::string> names;
            std::error_code problem;
            for (const auto& entry : std::filesystem::directory_iterator(autosaveFolder(), problem)) {
                if (entry.path().extension() == ".curvy") {
                    names.push_back(entry.path().filename().u8string());
                }
            }
            return names;
        }

        void runUntilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy()) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }

        // A New document with one edit: unsaved.
        void editedNewDocument() {
            window().newDocument("Sketch", 400.0f, 300.0f);
            document().addLayer("Ink");
            ASSERT_TRUE(document().isModified());
        }

        std::filesystem::path folder_;
        std::uint64_t lastEdits_ = 0;
    };

}

TEST_F(AutosaveTest, theFolderIsBesideTheSettingsAndNothingIsLeftAtStart) {
    EXPECT_EQ(std::filesystem::u8path(autosave().folder()), autosaveFolder());
    EXPECT_TRUE(autosave().leftovers().empty());
    EXPECT_TRUE(autosave().currentFile().empty());
}

TEST_F(AutosaveTest, anAutosaveIsWrittenOnlyWhenDueAndOnlyWhenThereAreNewEdits) {
    window().newDocument("Sketch", 400.0f, 300.0f);
    EXPECT_FALSE(autosave().autosaveIfDue(Clock::now() + std::chrono::hours(1))) << "an unmodified document is not written";

    document().addLayer("Ink");
    EXPECT_FALSE(autosave().autosaveIfDue(Clock::now())) << "autosaveMinutes have not passed";
    bool started = false;
    runUntilIdle([this, &started]() { started = autosave().autosaveIfDue(Clock::now() + std::chrono::minutes(settings_.autosaveMinutes)); });
    EXPECT_TRUE(started);
    EXPECT_EQ(autosaves(), std::vector<std::string>({"Untitled-1.curvy"}));
    EXPECT_EQ(fileText(autosaveFolder() / "Untitled-1.curvy.source"), "") << "never saved";
    EXPECT_TRUE(document().isModified()) << "an autosave is not a save";
    EXPECT_FALSE(document().hasFilePath());

    EXPECT_FALSE(autosave().autosaveNow()) << "no edit since the autosave";
    document().addLayer("Shade");
    runUntilIdle([this, &started]() { started = autosave().autosaveNow(); });
    EXPECT_TRUE(started);
    EXPECT_EQ(autosaves(), std::vector<std::string>({"Untitled-1.curvy"})) << "the same file again";
}

TEST_F(AutosaveTest, turnedOffNothingIsWritten) {
    settings_.autosave = false;
    editedNewDocument();
    EXPECT_FALSE(autosave().autosaveNow());
    EXPECT_FALSE(autosave().autosaveIfDue(Clock::now() + std::chrono::hours(1)));
    EXPECT_TRUE(autosaves().empty());
}

// The dialogs themselves stay closed: the listener comes after the autosave and cancels each.
TEST_F(AutosaveTest, itIsWrittenJustBeforeAnyFileDialogOpensWhenThereIsSomethingNew) {
    editedNewDocument();
    std::vector<std::string> asked;
    bool there = false;
    newui::Connection connection = newui::Dialog::onFileDialogOpening().add([&](newui::FileDialogRequest& request) {
        asked.push_back(request.options.title);
        there = !autosaves().empty() && document().editCount() == lastEdits_;
        request.cancelled = true;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const std::vector<std::string> commands = {"file.open",       "file.saveAs",    "file.import",       "file.place",        "file.placeImage", "file.placeLinkedImage",
                                               "file.export",     "file.exportSvg", "file.renderOutput", "trace.placeImage",  "rings.import",    "rings.export"};
    for (const std::string& command : commands) {
        SCOPED_TRACE(command);
        document().addLayer("Before " + command);
        ASSERT_TRUE(document().isModified());
        const std::string old = autosaves().empty() ? std::string() : fileText(autosaveFolder() / autosaves().front());
        lastEdits_ = document().editCount();
        there = false;
        const std::size_t before = asked.size();
        window().runCommand(command);
        ASSERT_EQ(before + 1, asked.size()) << "it opens a file dialog";
        EXPECT_TRUE(there);
        const std::string now = fileText(autosaveFolder() / autosaves().front());
        EXPECT_NE(old, now);
        EXPECT_NE(std::string::npos, now.find("Before " + command)) << "the last edit is in it";
        EXPECT_TRUE(document().isModified());
        EXPECT_FALSE(window().busy());
    }
    ASSERT_EQ(1u, autosaves().size());

    // Nothing new: nothing is written.
    const std::filesystem::path copy = autosaveFolder() / autosaves().front();
    { std::ofstream(copy, std::ios::binary) << "as it was"; }
    window().runCommand("file.open");
    EXPECT_EQ("as it was", fileText(copy));
    EXPECT_FALSE(autosave().autosaveAtOnce());
    document().addLayer("With autosave off");
    settings_.autosave = false;
    window().runCommand("file.open");
    EXPECT_EQ("as it was", fileText(copy));
    connection.disconnect();
}

TEST_F(AutosaveTest, aDocumentWithoutChangesIsNotWrittenBeforeADialog) {
    window().newDocument("Sketch", 400.0f, 300.0f);
    int asked = 0;
    newui::Connection connection = newui::Dialog::onFileDialogOpening().add([&asked](newui::FileDialogRequest& request) {
        ++asked;
        request.cancelled = true;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    window().runCommand("file.open");
    window().runCommand("file.saveAs");
    EXPECT_EQ(2, asked);
    EXPECT_TRUE(autosaves().empty());
    connection.disconnect();
}

TEST_F(AutosaveTest, aSavedDocumentsAutosaveIsNamedFromItsFileWhichIsNeverWrittenAndASaveDeletesIt) {
    const std::filesystem::path mine = folder_ / "logo.curvy";
    editedNewDocument();
    runUntilIdle([this, &mine]() { window().saveFile(mine.u8string()); });
    ASSERT_FALSE(document().isModified());
    const std::string onDisk = fileText(mine);

    document().addLayer("Shade");
    runUntilIdle([this]() { autosave().autosaveNow(); });
    const std::vector<std::string> names = autosaves();
    ASSERT_EQ(names.size(), 1u);
    EXPECT_EQ(names[0].rfind("logo-", 0), 0u) << names[0];
    EXPECT_EQ(autosave().fileFor(mine.u8string()), (autosaveFolder() / names[0]).u8string()) << "the same file always gets the same name";
    EXPECT_NE(autosave().fileFor((folder_ / "other" / "logo.curvy").u8string()), autosave().fileFor(mine.u8string()));
    EXPECT_EQ(fileText(autosaveFolder() / (names[0] + ".source")), mine.u8string());
    EXPECT_EQ(fileText(mine), onDisk) << "the user's own file is untouched";
    EXPECT_EQ(document().filePath(), mine.u8string());

    runUntilIdle([this]() { window().saveFile(); });
    EXPECT_TRUE(autosaves().empty()) << "a clean save deletes the autosave";
    EXPECT_TRUE(autosave().currentFile().empty());
    EXPECT_FALSE(std::filesystem::exists(autosaveFolder() / (names[0] + ".source")));
}

TEST_F(AutosaveTest, replacingOrClosingTheDocumentDeletesItsAutosave) {
    editedNewDocument();
    runUntilIdle([this]() { autosave().autosaveNow(); });
    ASSERT_EQ(autosaves().size(), 1u);
    document().markUnmodified();   // as if the user answered "don't save"
    window().newDocument("Next", 400.0f, 300.0f);
    EXPECT_TRUE(autosaves().empty());

    document().addLayer("Ink");
    runUntilIdle([this]() { autosave().autosaveNow(); });
    ASSERT_EQ(autosaves().size(), 1u);
    autosave().documentClosed();
    EXPECT_TRUE(autosaves().empty());
}

TEST_F(AutosaveTest, anAutosaveAnotherRunningCurvyKeepsIsNotLeftOverAndItsNameIsTaken) {
    std::filesystem::create_directories(autosaveFolder());
    const std::filesystem::path theirs = autosaveFolder() / "theirs-12345678.curvy";
    std::ofstream(theirs) << "another curvy's autosave";
    newui::FileLock held;
    ASSERT_TRUE(held.acquire((autosaveFolder() / "theirs-12345678.curvy.lock").u8string()));
    EXPECT_TRUE(autosave().leftovers().empty()) << "a held lock hides it";
    held.release();
    ASSERT_EQ(autosave().leftovers().size(), 1u) << "released (as when that curvy crashed), it is left over";

    const std::string mine = (folder_ / "logo.curvy").u8string();
    const std::string first = autosave().fileFor(mine);
    ASSERT_TRUE(held.acquire(first + ".lock"));
    const std::string second = autosave().fileFor(mine);
    EXPECT_NE(second, first) << "the same file open in another curvy";
    EXPECT_EQ(second.substr(second.size() - 8), "-2.curvy") << second;
}

TEST_F(AutosaveTest, theOpenDocumentsAutosaveIsLockedUntilItIsDeleted) {
    editedNewDocument();
    runUntilIdle([this]() { autosave().autosaveNow(); });
    const std::string lock = autosave().currentFile() + ".lock";
    EXPECT_TRUE(newui::fileLockHeld(lock));
    autosave().documentClosed();
    EXPECT_FALSE(newui::fileLockHeld(lock));
    EXPECT_FALSE(std::filesystem::exists(std::filesystem::u8path(lock)));
}

namespace {

    // A crash left an autosave of a saved file and one of a document never saved.
    class AutosaveRecoveryTest : public AutosaveTest {
    protected:
        void prepare() override {
            std::filesystem::create_directories(autosaveFolder());
            const std::filesystem::path sample = std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "layersAndGroups.curvy";
            std::filesystem::copy_file(sample, autosaveFolder() / "poster-0badf00d.curvy");
            std::ofstream(autosaveFolder() / "poster-0badf00d.curvy.source", std::ios::binary) << (folder_ / "poster.curvy").u8string();
            std::filesystem::copy_file(sample, autosaveFolder() / "Untitled-1.curvy");
            const auto older = std::filesystem::last_write_time(autosaveFolder() / "poster-0badf00d.curvy") - std::chrono::hours(1);
            std::filesystem::last_write_time(autosaveFolder() / "Untitled-1.curvy", older);
        }

        // Runs the start-up offer (posted by the workspace) with the given answer; returns the files it listed.
        std::vector<curvy::AutosaveFile> offer(bool recover) {
            std::vector<curvy::AutosaveFile> listed;
            int asked = 0;
            autosave().askRecover += [&listed, &asked, recover](curvy::AutosaveController&, const std::vector<curvy::AutosaveFile>& files, bool& answer) {
                listed = files;
                ++asked;
                answer = recover;
                return newui::SyncReturn::Handled;
            };
            runUntilIdle([] {});
            EXPECT_EQ(asked, 1) << "asked once";
            return listed;
        }
    };

}

TEST_F(AutosaveRecoveryTest, atStartTheLeftFilesAreListedNewestFirstAndRecoveringOpensTheNewestUnsaved) {
    const std::vector<curvy::AutosaveFile> listed = offer(true);
    ASSERT_EQ(listed.size(), 2u);
    EXPECT_EQ(listed[0].name, "poster.curvy");
    EXPECT_EQ(listed[1].name, "Untitled-1");
    EXPECT_TRUE(listed[1].source.empty());

    EXPECT_TRUE(window().documentRecovered());
    EXPECT_EQ(document().filePath(), (folder_ / "poster.curvy").u8string()) << "the document is its own file again, not the autosave";
    EXPECT_TRUE(document().isModified()) << "recovered work is unsaved";
    EXPECT_NE(frame_.getTitle().find("(recovered)"), std::string::npos) << frame_.getTitle();
    EXPECT_EQ(autosave().currentFile(), (autosaveFolder() / "poster-0badf00d.curvy").u8string()) << "it stays its autosave";
    ASSERT_EQ(autosave().leftovers().size(), 1u) << "the other is offered again next time";

    runUntilIdle([this]() { window().saveFile(); });
    EXPECT_FALSE(window().documentRecovered());
    EXPECT_EQ(frame_.getTitle().find("(recovered)"), std::string::npos);
    EXPECT_TRUE(std::filesystem::exists(folder_ / "poster.curvy"));
    EXPECT_EQ(autosaves(), std::vector<std::string>({"Untitled-1.curvy"})) << "the save deleted the recovered autosave";
}

TEST_F(AutosaveRecoveryTest, discardingDeletesThemAll) {
    EXPECT_EQ(offer(false).size(), 2u);
    EXPECT_TRUE(autosaves().empty());
    EXPECT_FALSE(std::filesystem::exists(autosaveFolder() / "poster-0badf00d.curvy.source"));
    EXPECT_FALSE(window().documentRecovered());
}
