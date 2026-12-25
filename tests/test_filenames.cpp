#include "testsupport.h"

#include "curvy/app/curvycli.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/autosavecontroller.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/workspace/recentdocumentscontroller.h"
#include "curvy/ui/workspace/workspacecontroller.h"

#include <blend2d/blend2d.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <windows.h>

namespace {

    const std::string kFolder = "\xD0\x96";                                       // Zhe
    const std::string kStem = "\xE6\x97\xA5\xE6\x9C\xAC \xCE\xA9";                // two kanji, a space, omega
    const std::wstring kWideStem = L"\u65e5\u672c \u03a9";

    // Everything here, the settings file included, is in a folder with a name outside every one-byte code page.
    class FileNames : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            const ::testing::TestInfo* info = ::testing::UnitTest::GetInstance()->current_test_info();
            base_ = std::filesystem::temp_directory_path() / ("curvyFileNames-" + std::to_string(::GetCurrentProcessId()) + "-" + info->name());
            folder_ = base_ / std::filesystem::u8path(kFolder);
            std::filesystem::remove_all(base_);
            std::filesystem::create_directories(folder_);
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            std::error_code ignored;
            std::filesystem::remove_all(base_, ignored);
        }

        std::string settingsPath() const override { return path("settings.json5"); }

        std::string path(const std::string& name) const { return (folder_ / std::filesystem::u8path(name)).u8string(); }

        // The names Windows has for the files, read wide.
        static std::set<std::wstring> filesIn(const std::filesystem::path& folder) {
            std::set<std::wstring> names;
            for (const auto& entry : std::filesystem::directory_iterator(folder)) {
                if (entry.is_regular_file()) {
                    names.insert(entry.path().filename().wstring());
                }
            }
            return names;
        }

        curvy::DocumentsController& documents() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::DocumentsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no DocumentsController");
        }

        std::string said() { return window().workspace().hintKeys(); }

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

        // A page with a red circle, saved as the document of the tests.
        std::string savedDocument() {
            window().newDocument(kStem, 40.0f, 30.0f);
            curvy::SketchDocument& document = window().document();
            document.addCircle(document.addLayer("Ink"), 20.0f, 15.0f, 8.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            const std::string file = path(kStem + ".curvy");
            runUntilIdle([this, &file]() { window().saveFile(file); });
            return file;
        }

        std::filesystem::path base_;
        std::filesystem::path folder_;
    };

}

TEST(CodePage, aNarrowPathIsUtf8) {
    EXPECT_EQ(::GetACP(), UINT(CP_UTF8));
    EXPECT_EQ(std::filesystem::path(kStem).wstring(), kWideStem);
    EXPECT_EQ(std::filesystem::path(kWideStem).string(), kStem);
}

TEST_F(FileNames, aDocumentIsSavedOpenedAndListedUnderItsName) {
    const std::string file = savedDocument();
    EXPECT_EQ(said(), "Saved " + kStem + ".curvy");
    EXPECT_EQ(filesIn(folder_).count(kWideStem + L".curvy"), 1u);
    window().newDocument("Other", 10.0f, 10.0f);

    runUntilIdle([this, &file]() { window().openFile(file); });
    EXPECT_EQ(said(), "Opened " + kStem + ".curvy");
    EXPECT_EQ(window().document().filePath(), file);
    EXPECT_FLOAT_EQ(window().document().pageWidth(), 40.0f);
    EXPECT_NE(frame_.getTitle().find(kStem), std::string::npos) << frame_.getTitle();
    ASSERT_FALSE(settings_.recentDocuments.empty());
    EXPECT_EQ(std::filesystem::u8path(settings_.recentDocuments[0]).filename().wstring(), kWideStem + L".curvy");
    const auto list = window().recentDocuments()->listMenuEntries();
    ASSERT_FALSE(list.empty());
    EXPECT_EQ(list[0].text, kStem);

    ASSERT_TRUE(settings_.save(settingsPath()));
    EXPECT_EQ(curvy::Settings::load(settingsPath()).recentDocuments, settings_.recentDocuments);
}

TEST_F(FileNames, anAutosaveKeepsTheNameAndSaysWhoseCopyItIs) {
    const std::string file = savedDocument();
    window().document().addLayer("Shade");
    runUntilIdle([this]() { window().autosave().autosaveNow(); });
    const std::filesystem::path autosave = std::filesystem::u8path(window().autosave().currentFile());
    ASSERT_TRUE(std::filesystem::exists(autosave));
    EXPECT_EQ(autosave.parent_path(), folder_ / "autosave");
    EXPECT_EQ(autosave.filename().wstring().rfind(kWideStem + L"-", 0), 0u);
    std::ifstream in(std::filesystem::path(autosave).concat(".source"), std::ios::binary);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), {}), file);
    in.close();
    runUntilIdle([this]() { window().saveFile(); });
    EXPECT_FALSE(std::filesystem::exists(autosave));
}

TEST_F(FileNames, exportedFilesAreImportedAndPlacedByTheirNames) {
    savedDocument();
    for (const std::string extension : {".svg", ".pdf"}) {
        const std::string file = path(kStem + extension);
        runUntilIdle([&]() { documents().exportFile(file, {}); });
        EXPECT_EQ(said(), "Exported " + kStem + extension);
        EXPECT_EQ(filesIn(folder_).count(kWideStem + std::filesystem::path(extension).wstring()), 1u);
        runUntilIdle([&]() { documents().placeFile(file, BLPoint(20.0, 15.0)); });
        EXPECT_EQ(said(), "Placed " + kStem + extension);
    }
    runUntilIdle([this]() { window().saveFile(); });   // no changes left: the import has nothing to ask
    runUntilIdle([&]() { documents().importFile(path(kStem + ".svg")); });
    EXPECT_EQ(said(), "Opened " + kStem + ".svg");
    EXPECT_EQ(window().document().name(), kStem);
}

TEST_F(FileNames, theCommandLineRendererReadsAndWritesThem) {
    const std::string file = savedDocument();
    std::ostringstream out, err;
    const auto run = [&](const std::vector<std::string>& args) {
        curvy::CliOptions options;
        std::string error;
        EXPECT_TRUE(curvy::parseCliOptions(args, options, error)) << error;
        return curvy::runCli(options, out, err);
    };
    EXPECT_EQ(run({file, "--range", "0"}), curvy::CliExit::ok) << err.str();
    EXPECT_EQ(filesIn(folder_ / "render"), std::set<std::wstring>({kWideStem + L".0000.exr"}));
    const std::string png = path(kStem + ".$F4.png");
    EXPECT_EQ(run({file, "--range", "2", "--out", png}), curvy::CliExit::ok) << err.str();
    EXPECT_EQ(filesIn(folder_).count(kWideStem + L".0002.png"), 1u);

    BLImage image;
    ASSERT_EQ(image.read_from_file(path(kStem + ".0002.png").c_str()), BL_SUCCESS);
    EXPECT_EQ(image.width(), 40);
}
