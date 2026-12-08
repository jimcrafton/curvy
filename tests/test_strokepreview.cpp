#include "curvy/document/userassetlibrary.h"
#include "curvy/document/librarydocument.h"
#include "curvy/document/strokepreview.h"
#include "curvy/document/teststrokes.h"

#include "testowner.h"
#include "testsupport.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

    void installShipped() {
        static const bool done = [] {
            curvy::UserAssetLibrary::load(curvy::executableDirectory() / "Resources" / "inputassets");
            return true;
        }();
        (void)done;
    }

}

TEST(TestStrokes, everyNamedStrokeHasTimeAndOnlyTheMouseOneLacksPressure) {
    for (const std::string& name : curvy::TestStrokes::names()) {
        const curvy::StrokeData stroke = curvy::TestStrokes::make(name);
        EXPECT_GE(stroke.size(), 20u) << name;
        EXPECT_GT(stroke.duration(), 0.1) << name;
        EXPECT_GT(stroke.length(), 50.0) << name;
        EXPECT_EQ(name != "Circle, mouse", stroke.pen()) << name;
    }
    EXPECT_TRUE(curvy::TestStrokes::make("no such stroke").empty());
}

TEST(StrokePreview, aStrokeWithNoAssetIsTheSameBeforeAndAfter) {
    curvy::StrokePreview preview;
    preview.setStroke(curvy::TestStrokes::make("Slow curve"));
    ASSERT_TRUE(preview.before());
    preview.computeAsset("");
    EXPECT_EQ(preview.before(), preview.after());
    const std::vector<std::string> names = curvy::StrokePreview::attributeNames(preview.before());
    EXPECT_NE(names.end(), std::find(names.begin(), names.end(), "pressure"));
    EXPECT_EQ(preview.before()->pointCount(), curvy::StrokePreview::column(preview.before(), "speed").size());
    EXPECT_TRUE(curvy::StrokePreview::column(preview.before(), "noSuchAttribute").empty());
}

TEST(StrokePreview, anInstalledAssetChangesTheWidthAttribute) {
    installShipped();
    curvy::StrokePreview preview;
    preview.setStroke(curvy::TestStrokes::make("Synthetic ramp"));
    preview.computeAsset("inputSpeedToWidth");
    ASSERT_EQ("", preview.error());
    ASSERT_TRUE(preview.after());
    EXPECT_NE(curvy::StrokePreview::column(preview.before(), "w"), curvy::StrokePreview::column(preview.after(), "w"));
    preview.computeAsset("noSuchInputAsset");
    EXPECT_NE("", preview.error());
    EXPECT_FALSE(preview.after());
}

TEST(StrokePreview, anUnpublishedSubnetIsCookedWithItsCurrentEdits) {
    installShipped();
    TestOwner owner;
    auto& library = *owner.make<curvy::LibraryDocument>(std::filesystem::temp_directory_path() / "curvyPreviewLib" / "assets", std::filesystem::temp_directory_path() / "curvyPreviewLib" / "library.curvy");
    const curvy::NodeRef subnet = library.openAsset("inputPressureCurve");
    ASSERT_TRUE(subnet.valid());
    curvy::StrokePreview preview;
    preview.setStroke(curvy::TestStrokes::make("Slow curve"));
    preview.compute(library.network(), subnet.id);
    ASSERT_EQ("", preview.error());
    ASSERT_TRUE(preview.after());
    const std::vector<float> same = curvy::StrokePreview::column(preview.after(), "w");

    jitnodes::Network* inner = library.node(subnet).childNetwork();
    ASSERT_NE(nullptr, inner);
    for (const jitnodes::NodeId id : inner->nodeIds()) {
        if (inner->node(id).typeName() == "remap") {
            inner->node(id).setString("ramp", "0 1 linear, 1 0 linear");
        }
    }
    preview.compute(library.network(), subnet.id);
    ASSERT_EQ("", preview.error());
    EXPECT_NE(same, curvy::StrokePreview::column(preview.after(), "w")) << "an edit that is not published shows at once";
    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "curvyPreviewLib");
}
