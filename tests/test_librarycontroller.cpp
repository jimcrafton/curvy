#include "testsupport.h"

#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

    // The library lives beside the settings file, so a folder of its own keeps the user's input assets out of the test.
    class LibraryControllerTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            WorkspaceTest::SetUp();
        }

        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove_all(folder_);
        }

        std::string settingsPath() const override {
            return (folder_ / "settings.json5").u8string();
        }

        curvy::LibraryController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::LibraryController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no LibraryController");
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        const std::filesystem::path folder_ = curvytest::tempFile("curvyLibraryController");
    };

}

TEST_F(LibraryControllerTest, theLibraryNeedsADocumentToShow) {
    controller().showGraph();
    EXPECT_FALSE(controller().graphShown());
    EXPECT_EQ(said(), "Open or start a document first");
}

TEST_F(LibraryControllerTest, showingPutsTheLibraryInTheGraphViewAndClosingPutsTheDocumentBack) {
    window().newDocument("Library", 612.0f, 792.0f);
    EXPECT_EQ(controller().document(), nullptr);
    controller().showGraph();
    ASSERT_NE(controller().document(), nullptr);
    EXPECT_TRUE(controller().graphShown());
    EXPECT_TRUE(window().graphShown());
    EXPECT_EQ(window().graph().document(), controller().document());
    controller().closeGraph();
    EXPECT_FALSE(controller().graphShown());
    EXPECT_EQ(window().graph().document(), &window().document());
}

TEST_F(LibraryControllerTest, showingALoadedDocumentClosesTheLibrary) {
    window().newDocument("First", 612.0f, 792.0f);
    controller().showGraph();
    for (newui::Component* component : frame_.rootView().components()) {
        if (auto* documents = dynamic_cast<curvy::DocumentsController*>(component)) {
            documents->showDocument();   // what an open and a script's open do
        }
    }
    EXPECT_FALSE(controller().graphShown());
    EXPECT_EQ(window().graph().document(), &window().document());
}

TEST_F(LibraryControllerTest, aNewDocumentClosesTheLibraryAndItsBanner) {
    window().newDocument("First", 612.0f, 792.0f);
    controller().showGraph();
    newui::View* banner = frame_.rootView().findView("libraryBanner");
    ASSERT_NE(banner, nullptr);
    EXPECT_TRUE(banner->isVisible());
    window().newDocument("Second", 612.0f, 792.0f);
    EXPECT_FALSE(controller().graphShown());
    EXPECT_FALSE(banner->isVisible());
    EXPECT_EQ(window().graph().document(), &window().document());
    EXPECT_EQ(said(), "New Second");
}

TEST_F(LibraryControllerTest, aCommandThatMayChangeTheAssetsSaysSo) {
    window().newDocument("Commands", 612.0f, 792.0f);
    int changed = 0;
    controller().onAssetsChanged += [&changed](curvy::LibraryController&) {
        ++changed;
        return newui::SyncReturn::Handled;
    };
    controller().run("publish");
    EXPECT_EQ(said(), "Show the library graph first");
    EXPECT_EQ(changed, 0);
    controller().showGraph();
    controller().run("new");
    EXPECT_EQ(said(), "New input asset added");
    EXPECT_EQ(changed, 1);
}

TEST_F(LibraryControllerTest, closingTheWindowWithTheLibraryShownIsSafe) {
    window().newDocument("Close", 612.0f, 792.0f);
    controller().showGraph();
    closeWindow(CloseOrder::WindowDestroyed);
}
