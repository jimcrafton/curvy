#include "curvy/graphview.h"
#include "curvy/inputassetlibrary.h"
#include "curvy/librarydocument.h"
#include "curvy/scriptconsole.h"

#include "testsupport.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

    std::filesystem::path scratchFolder(const char* name) {
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(folder);
        return folder;
    }

    bool installed(const std::string& type) {
        for (const auto& entry : curvy::InputAssetLibrary::list()) {
            if (entry.name == type) {
                return true;
            }
        }
        return false;
    }

}

TEST(LibraryDocument, aNewAssetIsASubnetThatPassesTheStrokeThrough) {
    const auto folder = scratchFolder("curvyLibraryNew");
    curvy::LibraryDocument library(folder / "assets", folder / "library.curvy");
    const curvy::NodeRef subnet = library.newAsset("passThrough");
    ASSERT_TRUE(subnet.valid());
    EXPECT_EQ("passThrough", library.node(subnet).name());
    ASSERT_NE(nullptr, library.node(subnet).childNetwork());
    EXPECT_EQ(1u, library.subnets().size());
    EXPECT_EQ("", library.assetOf(subnet));
    library.undoStack().undo();
    EXPECT_TRUE(library.subnets().empty()) << "one undo step";
    EXPECT_THROW(library.newAsset(""), std::runtime_error);
    std::filesystem::remove_all(folder);
}

TEST(LibraryDocument, publishingWritesTheFileRegistersTheAssetAndTagsTheSubnet) {
    const auto folder = scratchFolder("curvyLibraryPublish");
    curvy::LibraryDocument library(folder / "assets", folder / "library.curvy");
    const curvy::NodeRef subnet = library.newAsset("libTestPublish");
    EXPECT_EQ("", library.publish(subnet));
    EXPECT_TRUE(std::filesystem::exists(folder / "assets" / "libTestPublish.asset.json"));
    EXPECT_TRUE(installed("libTestPublish"));
    EXPECT_EQ("libTestPublish", library.assetOf(subnet));
    EXPECT_EQ(subnet, library.subnetOf("libTestPublish"));

    EXPECT_NE("", library.publish(subnet, "9bad name"));
    EXPECT_NE("", library.publish(curvy::NodeRef(), "x"));
    jitnodes::AssetLibrary::instance().uninstall("libTestPublish");
    std::filesystem::remove_all(folder);
}

TEST(LibraryDocument, revertPutsThePublishedContentsBackAndDuplicateMakesAnUnpublishedCopy) {
    const auto folder = scratchFolder("curvyLibraryRevert");
    curvy::LibraryDocument library(folder / "assets", folder / "library.curvy");
    const curvy::NodeRef subnet = library.newAsset("libTestRevert");
    ASSERT_EQ("", library.publish(subnet));
    EXPECT_NE("", library.revert(library.newAsset("neverPublished"))) << "an unpublished subnet cannot be reverted";

    jitnodes::Network* inner = library.node(subnet).childNetwork();
    const std::size_t published = inner->nodeCount();
    inner->addNode("wrangle", "extra");
    EXPECT_EQ(published + 1, inner->nodeCount());
    EXPECT_EQ("", library.revert(subnet));
    EXPECT_EQ(published, library.node(subnet).childNetwork()->nodeCount());

    const curvy::NodeRef copy = library.duplicate(subnet);
    ASSERT_TRUE(copy.valid());
    EXPECT_NE(copy, subnet);
    EXPECT_EQ("", library.assetOf(copy)) << "a copy is not published";
    EXPECT_EQ(published, library.node(copy).childNetwork()->nodeCount());
    jitnodes::AssetLibrary::instance().uninstall("libTestRevert");
    std::filesystem::remove_all(folder);
}

TEST(LibraryDocument, theGraphIsSavedAndLoadedBesideTheAssets) {
    const auto folder = scratchFolder("curvyLibrarySave");
    {
        curvy::LibraryDocument library(folder / "assets", folder / "library.curvy");
        library.newAsset("keptAsset");
        ASSERT_TRUE(library.saveGraph());
    }
    curvy::LibraryDocument again(folder / "assets", folder / "library.curvy");
    ASSERT_TRUE(again.loadGraph());
    ASSERT_EQ(1u, again.subnets().size());
    EXPECT_EQ("keptAsset", again.node(again.subnets()[0]).name());
    std::filesystem::remove_all(folder);
}

namespace {

    class LibraryWorkspaceTest : public curvytest::WorkspaceTest {
    protected:
        std::string settingsPath() const override {
            return (std::filesystem::temp_directory_path() / "curvyLibraryWorkspace" / "settings.json").u8string();
        }
        void SetUp() override {
            std::filesystem::remove_all(std::filesystem::temp_directory_path() / "curvyLibraryWorkspace");
            WorkspaceTest::SetUp();
            window().newDocument("Library", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }
        void TearDown() override {
            WorkspaceTest::TearDown();
            std::filesystem::remove_all(std::filesystem::temp_directory_path() / "curvyLibraryWorkspace");
        }
    };

}

TEST_F(LibraryWorkspaceTest, theLibraryGraphReplacesTheDocumentGraphInTheViewAndBackAgain) {
    EXPECT_FALSE(window().libraryGraphShown());
    window().runCommand("library.show");
    ASSERT_TRUE(window().libraryGraphShown());
    ASSERT_NE(nullptr, window().libraryDocument());
    EXPECT_EQ(window().libraryDocument(), window().graph().document());
    EXPECT_EQ(nullptr, window().graph().sketchDocument());

    window().runCommand("library.newAsset");
    EXPECT_EQ(1u, window().libraryDocument()->subnets().size());

    window().runCommand("library.back");
    EXPECT_FALSE(window().libraryGraphShown());
    EXPECT_EQ(&window().document(), window().graph().sketchDocument());
    window().runCommand("library.publish");
    EXPECT_FALSE(window().libraryGraphShown()) << "the library commands need the library graph";
}
