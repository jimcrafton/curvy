#include "curvy/ui/tools/freehandtool.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/document/inputstroke.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/userassetlibrary.h"
#include "curvy/ui/assets/librarycontroller.h"
#include "curvy/document/librarydocument.h"
#include "curvy/scripting/scriptconsole.h"

#include "testowner.h"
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
        for (const auto& entry : curvy::userassetlibrary::list()) {
            if (entry.name == type) {
                return true;
            }
        }
        return false;
    }

}

TEST(LibraryDocument, aNewAssetIsASubnetThatPassesTheStrokeThrough) {
    const auto folder = scratchFolder("curvyLibraryNew");
    TestOwner owner;
    auto& library = *owner.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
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
    TestOwner owner;
    auto& library = *owner.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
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

TEST(LibraryDocument, aRampEditedInTheLibraryReachesTheNextStrokeOnlyOncePublished) {
    curvytest::registerReflection();
    const auto folder = scratchFolder("curvyLibraryRampPublish");
    TestOwner owner;
    auto& library = *owner.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
    const curvy::NodeRef subnet = library.newAsset("libTestRamp");
    jitnodes::Network* inner = library.node(subnet).childNetwork();
    const jitnodes::NodeId remap = inner->addNode("remap", "curve");
    inner->connect(inner->displayNode(), remap);
    inner->setDisplayNode(remap);
    inner->node(remap).setString("attribute", "pressure");
    inner->node(remap).setString("output", "w");
    inner->node(remap).setString("ramp", "0 0.5 linear, 1 0.5 linear");
    ASSERT_EQ("", library.publish(subnet));

    auto& document = *owner.make<curvy::SketchDocument>();
    const curvy::NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    look.inputAsset = "libTestRamp";
    const auto drawnWidth = [&](double y) {
        curvy::StrokeData stroke;
        stroke.samples.resize(20);
        for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
            stroke.samples[i].x = 10.0 + 5.0 * double(i);
            stroke.samples[i].y = y;
            stroke.samples[i].time = 0.008 * double(i);
            stroke.samples[i].pressure = 0.5f;
        }
        document.addStroke(layer, curvy::InputAttributePipeline::standard().build(stroke), look);
        const jitnodes::GeometryHandle artwork = document.artwork();
        const jitnodes::AlignedArray<float>* w = artwork->findPointAttrib("w");
        return w != nullptr ? (*w)[artwork->pointCount() - 1] : -1.0f;
    };
    EXPECT_FLOAT_EQ(0.5f, drawnWidth(10.0));

    inner->node(remap).setString("ramp", "0 0.9 linear, 1 0.9 linear");
    EXPECT_FLOAT_EQ(0.5f, drawnWidth(20.0)) << "not published yet";
    ASSERT_EQ("", library.publish(subnet));
    EXPECT_FLOAT_EQ(0.9f, drawnWidth(30.0));

    jitnodes::AssetLibrary::instance().uninstall("libTestRamp");
    std::filesystem::remove_all(folder);
}

TEST(LibraryDocument, revertPutsThePublishedContentsBackAndDuplicateMakesAnUnpublishedCopy) {
    const auto folder = scratchFolder("curvyLibraryRevert");
    TestOwner owner;
    auto& library = *owner.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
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
        TestOwner scratch;
        auto& library = *scratch.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
        library.newAsset("keptAsset");
        ASSERT_TRUE(library.saveGraph());
    }
    TestOwner owner;
    auto& again = *owner.make<curvy::LibraryDocument>(folder / "assets", folder / "library.curvy");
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

TEST_F(LibraryWorkspaceTest, theLibraryControllerOwnsTheLibraryDocument) {
    EXPECT_EQ(nullptr, window().libraryDocument()) << "made the first time the library is used";
    window().runCommand("library.show");
    ASSERT_NE(nullptr, window().libraryDocument());
    EXPECT_NE(nullptr, dynamic_cast<curvy::LibraryController*>(window().libraryDocument()->owner()));
}

TEST_F(LibraryWorkspaceTest, theBannerMarksUnpublishedChangesAndItsButtonPublishesFromInsideTheAsset) {
    window().runCommand("tool.pencil");
    static_cast<curvy::FreehandTool*>(window().tools().current())->setInputAsset("inputPressureCurve");
    window().editInputAsset("inputPressureCurve");
    ASSERT_TRUE(window().libraryGraphShown());
    curvy::LibraryDocument& library = *window().libraryDocument();
    const curvy::NodeRef asset = library.subnetOf("inputPressureCurve");
    ASSERT_TRUE(asset.valid());
    auto* marker = dynamic_cast<newui::Label*>(frame_.rootView().findView("libraryUnpublished"));
    auto* publish = dynamic_cast<newui::Button*>(frame_.rootView().findView("libraryPublishButton"));
    ASSERT_NE(nullptr, marker);
    ASSERT_NE(nullptr, publish);
    EXPECT_FALSE(publish->isEnabled()) << "just opened: the same as published";
    EXPECT_NE(std::string::npos, marker->text().find("is published"));

    jitnodes::Network* inner = library.node(asset).childNetwork();
    const jitnodes::NodeId first = inner->nodeIds().front();
    library.setGraphPositionsLive(library.scopeOfSubnet(asset), {{first, {300.0f, 200.0f}}});
    EXPECT_FALSE(publish->isEnabled()) << "moving a node is not a change to publish";

    ASSERT_TRUE(window().graph().enter(asset));
    curvy::NodeRef remap;
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        if (inner->node(id).typeName() == "remap") {
            remap = curvy::NodeRef(library.scopeOfSubnet(asset), id);
        }
    }
    ASSERT_TRUE(remap.valid());
    window().graph().selectionModel().set(remap);
    library.setGraphString(remap, "ramp", "0 0.9 linear, 1 0.9 linear");
    EXPECT_TRUE(publish->isEnabled());
    EXPECT_NE(std::string::npos, marker->text().find("unpublished changes"));

    publish->onClick(*publish);
    EXPECT_FALSE(publish->isEnabled());
    EXPECT_NE(std::string::npos, marker->text().find("is published"));
    EXPECT_NE(std::string::npos, jitnodes::AssetLibrary::instance().definition("inputPressureCurve").graphText.find("0 0.9 linear"));

    library.undoStack().undo();
    EXPECT_TRUE(publish->isEnabled()) << "the graph differs from what was published again";
}

TEST_F(LibraryWorkspaceTest, theToolsEditActionOpensTheChosenAssetInTheLibrary) {
    window().runCommand("tool.pencil");
    auto* tool = static_cast<curvy::FreehandTool*>(window().tools().current());
    const auto editOption = [&]() {
        for (curvy::ToolOption& option : tool->options()) {
            if (option.id == "editInputAsset") {
                return option;
            }
        }
        return curvy::ToolOption();
    };
    curvy::ToolOption edit = editOption();
    ASSERT_EQ("editInputAsset", edit.id);
    EXPECT_FALSE(edit.enabled()) << "nothing to edit while the input asset is None";

    tool->setInputAsset("inputSpeedToWidth");
    edit = editOption();
    EXPECT_TRUE(edit.enabled());
    edit.set(0.0);
    ASSERT_TRUE(window().libraryGraphShown());
    const curvy::NodeRef subnet = window().libraryDocument()->subnetOf("inputSpeedToWidth");
    ASSERT_TRUE(subnet.valid());
    EXPECT_EQ(subnet, window().graph().selectionModel().primary());

    edit.set(0.0);
    EXPECT_EQ(1u, window().libraryDocument()->subnets().size()) << "a second Edit finds the subnet it made";
}

TEST_F(LibraryWorkspaceTest, theTestStrokeStripShowsTheSelectedAssetOnATestStrokeAndFollowsItsEdits) {
    EXPECT_EQ(nullptr, window().previewStrip());
    window().runCommand("library.show");
    curvy::GeneratorPreviewStrip* strip = window().previewStrip();
    ASSERT_NE(nullptr, strip);
    EXPECT_TRUE(strip->isVisible());
    EXPECT_FALSE(strip->preview().after() == nullptr) << "with nothing selected the stroke shows as recorded";

    const curvy::NodeRef subnet = window().libraryDocument()->openAsset("inputPressureCurve");
    window().graph().selectionModel().set(subnet);
    ASSERT_EQ("", strip->message());
    ASSERT_NE(nullptr, strip->plots());
    EXPECT_FALSE(strip->plots()->series().empty());
    const std::vector<float> first = curvy::StrokePreview::column(strip->preview().after(), "w");

    jitnodes::Network* inner = window().libraryDocument()->node(subnet).childNetwork();
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        if (inner->node(id).typeName() == "remap") {
            window().libraryDocument()->setGraphString(curvy::NodeRef(window().libraryDocument()->scopeOfSubnet(subnet), id), "ramp", "0 1 linear, 1 0 linear");
        }
    }
    EXPECT_NE(first, curvy::StrokePreview::column(strip->preview().after(), "w")) << "an edit in the library graph recooks the test stroke";

    EXPECT_TRUE(strip->chooseStroke("Quick flick"));
    EXPECT_LT(strip->preview().stroke().duration(), 0.5);
    EXPECT_FALSE(strip->chooseStroke("nope"));
    strip->showAttribute("speed", false);
    strip->showAttribute("pressure", false);
    strip->showBefore(false);
    EXPECT_EQ(1u, strip->plots()->series().size()) << "only w is left, and no before line";

    window().runCommand("library.back");
    EXPECT_FALSE(strip->isVisible());
}

TEST_F(LibraryWorkspaceTest, theStripIsAViewOfTheGraphAreaThatHoldsItsOwnContent) {
    window().runCommand("library.show");
    curvy::GeneratorPreviewStrip* strip = window().previewStrip();
    ASSERT_NE(nullptr, strip);
    EXPECT_EQ("generatorPreview", strip->name());
    ASSERT_NE(nullptr, strip->parent());
    EXPECT_EQ("graphMain", strip->parent()->name());
    EXPECT_NE(nullptr, strip->findView("generatorPreviewContent"));
    EXPECT_NE(nullptr, strip->findView("previewStrokeChoice"));
    EXPECT_GT(strip->bounds().height(), 100.0f) << "the graph area's layout keeps the strip's own height";

    window().runCommand("library.back");
    window().runCommand("library.show");
    EXPECT_EQ(strip, window().previewStrip()) << "the strip is made once and shown again";
    EXPECT_TRUE(strip->isVisible());
}

TEST_F(LibraryWorkspaceTest, theStripFollowsEditsWhileANodeInsideTheSubnetIsSelected) {
    window().runCommand("library.show");
    curvy::GeneratorPreviewStrip* strip = window().previewStrip();
    ASSERT_NE(nullptr, strip);
    const curvy::NodeRef subnet = window().libraryDocument()->openAsset("inputPressureCurve");
    const std::uint32_t scope = window().libraryDocument()->scopeOfSubnet(subnet);
    jitnodes::Network* inner = window().libraryDocument()->node(subnet).childNetwork();
    curvy::NodeRef remap;
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        if (inner->node(id).typeName() == "remap") {
            remap = curvy::NodeRef(scope, id);
        }
    }
    ASSERT_TRUE(remap.valid());
    window().graph().selectionModel().set(remap);
    ASSERT_EQ("", strip->message());
    const std::vector<float> first = curvy::StrokePreview::column(strip->preview().after(), "w");
    ASSERT_FALSE(first.empty()) << "the strip shows the asset the selected node belongs to";

    window().libraryDocument()->setGraphStringLive(remap, "ramp", "0 1 linear, 1 0 linear");
    EXPECT_NE(first, curvy::StrokePreview::column(strip->preview().after(), "w"));
}

TEST_F(LibraryWorkspaceTest, theNodePanelShowsAndEditsTheNodesOfTheLibraryGraph) {
    window().runCommand("library.show");
    const curvy::NodeRef subnet = window().libraryDocument()->openAsset("inputSpeedToWidth");
    ASSERT_TRUE(subnet.valid());
    window().graph().selectionModel().set(subnet);
    EXPECT_EQ(window().libraryDocument()->node(subnet).name(), window().nodePanel().title());

    window().nodePanel().rename("renamedInLibrary");
    EXPECT_EQ("renamedInLibrary", window().libraryDocument()->node(subnet).name());

    window().runCommand("library.back");
    EXPECT_NE("renamedInLibrary", window().nodePanel().title());
}

TEST_F(LibraryWorkspaceTest, theAssetsPanelActsOnTheSelectedAssetWithoutShowingTheLibraryGraph) {
    window().libraryCommand("revert", "inputSpeedToWidth");
    EXPECT_FALSE(window().libraryGraphShown());
    ASSERT_NE(nullptr, window().libraryDocument());
    const curvy::NodeRef subnet = window().libraryDocument()->subnetOf("inputSpeedToWidth");
    ASSERT_TRUE(subnet.valid()) << "the subnet is made from the installed definition";
    const std::size_t shipped = window().libraryDocument()->node(subnet).childNetwork()->nodeCount();

    window().libraryDocument()->node(subnet).childNetwork()->addNode("wrangle", "extra");
    window().libraryCommand("publish", "inputSpeedToWidth");
    EXPECT_EQ("Input", jitnodes::AssetLibrary::instance().definition("inputSpeedToWidth").category) << "a published asset keeps its category";
    EXPECT_EQ(shipped + 1, window().libraryDocument()->node(subnet).childNetwork()->nodeCount());

    window().libraryCommand("restore", "inputSpeedToWidth");
    EXPECT_EQ(shipped, window().libraryDocument()->node(subnet).childNetwork()->nodeCount());
}

TEST_F(LibraryWorkspaceTest, restoreDefaultPutsTheShippedAssetBackAndUpdateStrokesFollowsAPublish) {
    window().runCommand("library.show");
    const curvy::NodeRef subnet = window().libraryDocument()->openAsset("inputSpeedToWidth");
    ASSERT_TRUE(subnet.valid());
    window().graph().selectionModel().set(subnet);
    const std::size_t shipped = window().libraryDocument()->node(subnet).childNetwork()->nodeCount();

    window().libraryDocument()->node(subnet).childNetwork()->addNode("wrangle", "extra");
    window().runCommand("library.publish");
    EXPECT_EQ(shipped + 1, window().libraryDocument()->node(subnet).childNetwork()->nodeCount());

    window().runCommand("library.restoreDefault");
    EXPECT_EQ(shipped, window().libraryDocument()->node(subnet).childNetwork()->nodeCount());

    window().runCommand("library.updateStrokes");
    window().runCommand("library.back");
    window().runCommand("library.restoreDefault");
    EXPECT_FALSE(window().libraryGraphShown()) << "restoring needs the library graph";
}

TEST_F(LibraryWorkspaceTest, selectingInsideALibrarySubnetLeavesTheOutlineOfTheDocumentAlone) {
    curvy::StrokeData stroke;
    for (int i = 0; i <= 80; ++i) {
        curvy::InputSample sample;
        sample.x = 100.0 + 5.0 * double(i);
        sample.y = 300.0;
        sample.time = 0.001 * double(i);
        sample.pen = true;
        stroke.samples.push_back(sample);
    }
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    look.inputAsset = "inputSpeedToWidth";
    const curvy::NodeRef drawn = document.addStroke(layer, curvy::InputAttributePipeline::standard().build(stroke), look);
    window().graph().selectionModel().set(document.itemOf(drawn));
    frame_.rootView().updateLayout();

    window().runCommand("library.show");
    const curvy::NodeRef subnet = window().libraryDocument()->openAsset("inputSpeedToWidth");
    ASSERT_TRUE(subnet.valid());
    window().graph().selectionModel().set(subnet);
    ASSERT_NO_THROW(window().graph().enter(subnet)) << "the outline walks the document, not the library the selection is in";
    const std::uint32_t scope = window().libraryDocument()->scopeOfSubnet(subnet);
    jitnodes::Network* inner = window().libraryDocument()->node(subnet).childNetwork();
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        ASSERT_NO_THROW(window().graph().selectionModel().set(curvy::NodeRef(scope, id)));
        frame_.rootView().updateLayout();
    }
    window().runCommand("library.back");
    EXPECT_TRUE(document.hasNode(drawn));
}
