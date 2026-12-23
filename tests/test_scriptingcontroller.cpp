#include "pythonconsole.h"
#include "testsupport.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

    class ScriptingControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            curvytest::sharedConsole().setMainThreadPoster(nullptr);
            std::filesystem::remove_all(folder_);
        }

        std::string settingsPath() const override {
            return (folder_ / "settings.json5").u8string();
        }

        curvy::ScriptingController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::ScriptingController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no ScriptingController");
        }

        const std::filesystem::path folder_ = curvytest::tempFile("curvyScriptingController");
    };

    // A window opened with a console and the script editor's file from the last session, as the app starts.
    class ScriptingControllerRestoreTest : public ScriptingControllerTest {
    protected:
        void SetUp() override {
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            std::ofstream(folder_ / "kept.py") << "print('kept')\n";
            settings_.editorFile = (folder_ / "kept.py").u8string();
            WorkspaceTest::SetUp();
        }

        curvy::ScriptConsole* startupConsole() override {
            return &curvytest::sharedConsole();
        }
    };

}

TEST_F(ScriptingControllerRestoreTest, theEditorsFileComesBackWhenTheWindowOpens) {
    EXPECT_NE(window().rightDock().panel("pyeditor"), nullptr);
    auto* editor = dynamic_cast<curvy::ScriptEditorPanel*>(window().rightDock().panel("pyeditor"));
    ASSERT_NE(editor, nullptr);
    EXPECT_EQ(editor->script(), "print('kept')\n");
}

TEST_F(ScriptingControllerTest, theScriptFoldersAreBesideTheSettingsFile) {
    EXPECT_EQ(controller().userScriptsFolder(), folder_ / "scripts");
    EXPECT_EQ(controller().startupScriptsFolder(), folder_ / "startup");
}

TEST_F(ScriptingControllerTest, aWindowBuiltWithoutAConsoleHasNoPythonPanels) {
    EXPECT_EQ(window().rightDock().panel("pyconsole"), nullptr);
    EXPECT_EQ(window().rightDock().panel("pyeditor"), nullptr);
    EXPECT_FALSE(controller().cancelRunning());
}

TEST_F(ScriptingControllerTest, aRunWithoutPythonEndsWithItsExitCode) {
    int code = -1;
    controller().onExitCode += [&code](curvy::ScriptingController&, int result) {
        code = result;
        return newui::SyncReturn::Handled;
    };
    window().runScriptFile((folder_ / "missing.py").u8string(), {}, false);
    EXPECT_EQ(code, 4);
    EXPECT_EQ(window().exitCode(), 4);
    EXPECT_FALSE(controller().closingAfterRun());
}

TEST_F(ScriptingControllerTest, theTimelineCatchesUpWhenAScriptIsDone) {
    window().newDocument("Script", 100.0f, 100.0f);
    curvy::SketchDocument& document = window().document();
    bool running = true;
    window().timeline().canMoveTime += [&running](curvy::TimelineController&, bool& can) {
        can = can && !running;
        return newui::SyncReturn::Ignored;
    };
    const std::size_t rows = window().timeline().rows().rows().size();
    document.addCamera(document.activeArtboard());
    EXPECT_EQ(window().timeline().rows().rows().size(), rows) << "not while it runs";
    running = false;
    controller().onScriptExecuted(controller());
    EXPECT_EQ(window().timeline().rows().rows().size(), rows + 1);
    EXPECT_TRUE(window().timeline().view().cameraButton().isVisible());
}

TEST_F(ScriptingControllerTest, theScriptsMenuAlwaysOffersTheUsersFolder) {
    EXPECT_FALSE(controller().menuEntries().empty());
}
