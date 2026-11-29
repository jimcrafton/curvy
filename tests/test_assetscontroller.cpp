#include "pythonconsole.h"
#include "testsupport.h"

#include <jitnodes/graph/assetLibrary.h>

#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

    // The asset folders live beside the settings file, so a folder of its own keeps the user's assets out of the test.
    class AssetsControllerTest : public curvytest::WorkspaceTest {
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

        curvy::AssetsController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::AssetsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no AssetsController");
        }

        std::string said() {
            return window().workspace().hintKeys();
        }

        const std::filesystem::path folder_ = curvytest::tempFile("curvyAssetsController");
    };

}

TEST_F(AssetsControllerTest, theAssetFoldersAreBesideTheSettingsFile) {
    EXPECT_EQ(controller().userAssetsFolder(), folder_ / "assets");
    EXPECT_EQ(controller().userInputAssetsFolder(), folder_ / "library" / "assets");
}

TEST_F(AssetsControllerTest, theEventsAndTheTrustGateComeAndGoWithTheConsole) {
    EXPECT_EQ(controller().events(), nullptr);
    EXPECT_EQ(controller().pythonNodeTrust(), nullptr);
    controller().setConsole(&curvytest::sharedConsole());
    EXPECT_NE(controller().events(), nullptr);
    EXPECT_NE(controller().pythonNodeTrust(), nullptr);
    controller().setConsole(nullptr);
    EXPECT_EQ(controller().events(), nullptr);
    EXPECT_EQ(controller().pythonNodeTrust(), nullptr);
}

TEST_F(AssetsControllerTest, editingNeedsASelectedAsset) {
    controller().editAsset();
    EXPECT_EQ(said(), "Select an asset first");
}

TEST_F(AssetsControllerTest, updatingAnAssetWithNoInstancesChangesNothing) {
    window().newDocument("Assets", 612.0f, 792.0f);
    const std::size_t depth = window().document().undoStack().depth();
    std::size_t count = 7;
    EXPECT_EQ(controller().updateInstances("noSuchAsset", count), "");
    EXPECT_EQ(count, 0u);
    EXPECT_EQ(window().document().undoStack().depth(), depth);
}

TEST_F(AssetsControllerTest, aRequestOnlyTheLibraryCanServeIsPassedOn) {
    std::string asked;
    controller().onLibraryActionRequested += [&asked](curvy::AssetsController&, const std::string& what, const std::string& name) {
        asked = what + " " + name;
        return newui::SyncReturn::Handled;
    };
    window().assetPanel().onAssetActionRequested(window().assetPanel(), "revert", "brush");
    EXPECT_EQ(asked, "revert brush");
}

TEST_F(AssetsControllerTest, aFreedControllerLeavesTheDocumentAndTheLibraryAlone) {
    controller().setConsole(&curvytest::sharedConsole());
    window().newDocument("Free", 612.0f, 792.0f);
    controller().free();
    EXPECT_EQ(window().assetEvents(), nullptr);
    window().document().addGraphNode("circle");
    EXPECT_TRUE(window().undo());
}
