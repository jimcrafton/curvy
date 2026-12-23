#include "curvy/ui/canvas/canvasview.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"
#include "testowner.h"

#include <blend2d/blend2d.h>

#include <gtest/gtest.h>

namespace {

    // The canvas shows the render node's picture: a 300 x 200 view of a 120 x 80 page (centred, so the page's top-left is at (90, 60)) with a red
    // circle at (40, 40).
    class CanvasRenderTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Canvas", 120.0f, 80.0f);
            layer_ = document_.addLayer();
            document_.addCircle(layer_, 40.0f, 40.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            canvas_.setDocument(&document_);
            canvas_.setBounds(newui::Rect(0.0f, 0.0f, 300.0f, 200.0f));
            canvas_.setRulersVisible(false);
        }

        jitnodes::NodeId renderId() { return curvy::objecttree::rootRenderOf(document_.network()); }

        std::vector<std::uint32_t> paint() {
            BLImage image(300, 200, BL_FORMAT_PRGB32);
            BLContext ctx(image);
            ctx.clear_all();
            canvas_.paint(ctx);
            ctx.end();
            BLImageData data;
            image.get_data(&data);
            std::vector<std::uint32_t> pixels(300 * 200);
            for (int y = 0; y < 200; ++y) {
                const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
                std::copy(row, row + 300, pixels.begin() + std::ptrdiff_t(y) * 300);
            }
            return pixels;
        }
        static std::uint32_t at(const std::vector<std::uint32_t>& pixels, int x, int y) { return pixels[std::size_t(y) * 300u + std::size_t(x)]; }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        curvy::NodeRef layer_;
        curvy::CanvasView& canvas_ = *owner_.make<curvy::CanvasView>();
    };

}

TEST_F(CanvasRenderTest, theCanvasShowsWhatTheRenderNodeDrew) {
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_EQ(at(pixels, 90 + 40, 60 + 40) & 0xFFFFFFu, 0xFF0000u) << "the red circle";
    EXPECT_EQ(at(pixels, 90 + 5, 60 + 5) & 0xFFFFFFu, 0xFFFFFFu) << "the page colour is the render node's background";
    EXPECT_TRUE(document_.network().node(renderId()).cookCount() > 0);
}

TEST_F(CanvasRenderTest, aPanInsideTheDrawnRegionDoesNotCookTheRenderNodeAgain) {
    paint();
    const std::size_t cooks = document_.network().node(renderId()).cookCount();
    canvas_.setPan(canvas_.panX() + 20.0f, canvas_.panY() + 10.0f);
    const std::vector<std::uint32_t> moved = paint();
    EXPECT_EQ(document_.network().node(renderId()).cookCount(), cooks);
    EXPECT_EQ(at(moved, 110 + 40, 70 + 40) & 0xFFFFFFu, 0xFF0000u) << "the picture moved with the page";
}

TEST_F(CanvasRenderTest, anEditCooksTheRenderNodeAgainAndShowsTheChange) {
    paint();
    const std::size_t cooks = document_.network().node(renderId()).cookCount();
    document_.addCircle(layer_, 90.0f, 40.0f, 15.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_GT(document_.network().node(renderId()).cookCount(), cooks);
    EXPECT_EQ(at(pixels, 90 + 90, 60 + 40) & 0xFFFFFFu, 0x0000FFu);
}

TEST_F(CanvasRenderTest, aZoomBeyondTheToleranceRendersAgainAtTheNewScale) {
    paint();
    const std::size_t cooks = document_.network().node(renderId()).cookCount();
    canvas_.setZoom(2.0f);
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_GT(document_.network().node(renderId()).cookCount(), cooks);
    const BLPoint circle = canvas_.toView(BLPoint(40.0, 40.0));
    EXPECT_EQ(at(pixels, int(circle.x), int(circle.y)) & 0xFFFFFFu, 0xFF0000u);
}

TEST_F(CanvasRenderTest, withNoRenderNodeNothingOfTheArtworkIsShownAndNothingCanBePicked) {
    document_.network().removeNode(renderId());
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_NE(at(pixels, 90 + 40, 60 + 40) & 0xFFFFFFu, 0xFF0000u);
    EXPECT_NE(at(pixels, 90 + 5, 60 + 5) & 0xFFFFFFu, 0xFFFFFFu);
    EXPECT_FALSE(canvas_.shapeAt(newui::Point(90.0f + 40.0f, 60.0f + 40.0f)).has_value());
}

TEST_F(CanvasRenderTest, aDocumentWithAnEmptyGraphShowsAPlainPageAndNoNotice) {
    TestOwner owner;
    auto& blank = *owner.make<curvy::SketchDocument>();
    blank.newBlank("Blank", 120.0f, 80.0f);
    auto& canvas = *owner.make<curvy::CanvasView>();
    canvas.setDocument(&blank);
    canvas.setBounds(newui::Rect(0.0f, 0.0f, 300.0f, 200.0f));
    canvas.setRulersVisible(false);
    BLImage image(300, 200, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    ctx.clear_all();
    canvas.paint(ctx);
    ctx.end();
    BLImageData data;
    image.get_data(&data);
    const auto pixel = [&](int x, int y) {
        return reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride)[x] & 0xFFFFFFu;
    };
    EXPECT_EQ(pixel(90 + 5, 60 + 5), 0xFFFFFFu) << "the page colour";
    EXPECT_EQ(pixel(90 + 60, 60 + 40), 0xFFFFFFu) << "nothing is written on it: no notice, no buttons";
}

TEST_F(CanvasRenderTest, creatingARenderNodeBringsTheArtworkBackInOneUndoStep) {
    document_.network().removeNode(renderId());
    ASSERT_EQ(renderId(), jitnodes::invalidNodeId);
    const jitnodes::NodeId made = document_.createRenderNode();
    ASSERT_NE(made, jitnodes::invalidNodeId);
    EXPECT_EQ(document_.rendererNode(), made);
    EXPECT_EQ(document_.network().displayNode(), made);
    EXPECT_EQ(document_.network().inputOf(made, 0), curvy::objecttree::rootMergeOf(document_.network()));
    EXPECT_EQ(at(paint(), 90 + 40, 60 + 40) & 0xFFFFFFu, 0xFF0000u);
    EXPECT_EQ(document_.createRenderNode(), made) << "one exists, so nothing is added";
}

TEST_F(CanvasRenderTest, theProxyRendererCanBeCreatedInstead) {
    document_.network().removeNode(renderId());
    const jitnodes::NodeId made = document_.createRenderNode(true);
    EXPECT_EQ(document_.network().node(made).typeName(), std::string(curvy::proxyRenderNodeType));
    EXPECT_TRUE(document_.network().node(made).hasTag(curvy::rootRenderTag));
    EXPECT_FLOAT_EQ(document_.pageWidth(), 120.0f);
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_EQ(at(pixels, 90 + 40, 60 + 40) & 0xFFFFFFu, 0xFFFFFFu) << "outlines only: the inside of the circle is not filled";
}

TEST_F(CanvasRenderTest, isolatingAGroupFadesTheRestOnTheCanvas) {
    const curvy::NodeRef group = document_.addGroup(layer_);
    document_.addCircle(group, 10.0f, 10.0f, 8.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    const std::uint32_t uid = document_.node(group).uid();
    newui::Connection isolating = canvas_.isolatedUid.add([uid](curvy::CanvasView&, std::uint32_t& isolated) {
        isolated = uid;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_EQ(at(pixels, 90 + 10, 60 + 10) & 0xFFFFFFu, 0x000000u);
    EXPECT_NEAR(int((at(pixels, 90 + 40, 60 + 40) >> 8) & 0xFFu), int(0.7 * 255.0), 4);
    isolating.disconnect();
    EXPECT_EQ(at(paint(), 90 + 40, 60 + 40) & 0xFFFFFFu, 0xFF0000u);
}

TEST_F(CanvasRenderTest, everyArtboardIsDrawnWithItsOutlineTheActiveOneInTheAccentColour) {
    const std::uint32_t accent = curvy::Theme::current().accent & 0xFFFFFFu, border = curvy::Theme::current().border & 0xFFFFFFu;
    const curvy::NodeRef second = document_.addArtboard(BLRect(130.0, 0.0, 40.0, 80.0));
    document_.setArtboardBackground(second, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    const curvy::NodeRef third = document_.addArtboard(BLRect(-40.0, 0.0, 30.0, 80.0));
    document_.setArtboardBackground(third, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
    std::vector<std::uint32_t> pixels = paint();
    EXPECT_EQ(at(pixels, 90 + 5, 60 + 40) & 0xFFFFFFu, 0xFFFFFFu);
    EXPECT_EQ(at(pixels, 90 + 150, 60 + 40) & 0xFFFFFFu, 0x00FF00u);
    EXPECT_EQ(at(pixels, 90 - 25, 60 + 40) & 0xFFFFFFu, 0x0000FFu);
    EXPECT_EQ(at(pixels, 90 - 1, 60 + 60) & 0xFFFFFFu, accent) << "the pixel left of the active one";
    EXPECT_EQ(at(pixels, 90 + 129, 60 + 60) & 0xFFFFFFu, border);

    document_.setActiveArtboard(second);
    canvas_.setPan(90.0f, 60.0f);
    pixels = paint();
    EXPECT_EQ(at(pixels, 90 - 1, 60 + 60) & 0xFFFFFFu, border);
    EXPECT_EQ(at(pixels, 90 + 129, 60 + 60) & 0xFFFFFFu, accent);
}

TEST_F(CanvasRenderTest, aBleedIsADashedOutlineAroundTheArtboard) {
    const std::uint32_t accent = curvy::Theme::current().accent & 0xFFFFFFu;
    document_.setArtboardBleed(document_.activeArtboard(), 10.0);
    const std::vector<std::uint32_t> pixels = paint();
    int drawn = 0;
    for (int y = 50; y < 150; ++y) {
        drawn += (at(pixels, 79, y) & 0xFFFFFFu) == accent ? 1 : 0;
    }
    EXPECT_GT(drawn, 40);
    EXPECT_LT(drawn, 80) << "with gaps";
}

TEST_F(CanvasRenderTest, artworkOutsideEveryArtboardShowsAndCanBePicked) {
    document_.addCircle(layer_, 160.0f, 40.0f, 15.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
    EXPECT_EQ(at(paint(), 90 + 160, 60 + 40) & 0xFFFFFFu, 0x0000FFu);
    EXPECT_TRUE(canvas_.shapeAt(newui::Point(90.0f + 160.0f, 60.0f + 40.0f)).has_value());
}

TEST_F(CanvasRenderTest, aFadedLayerOutsideTheArtboardsIsCompositedWhereItWasDrawn) {
    document_.addCircle(layer_, 160.0f, 40.0f, 15.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    document_.setGraphParam(layer_, "opacity", 0.5f);
    const std::vector<std::uint32_t> pixels = paint();
    EXPECT_NEAR(int((at(pixels, 90 + 40, 60 + 40) >> 8) & 0xFFu), 128, 3);
    EXPECT_NE(at(pixels, 90 + 160, 60 + 40), at(pixels, 90 + 190, 60 + 40)) << "it shows on the pasteboard";
}

TEST_F(CanvasRenderTest, fittingAllShowsEveryArtboardAndFittingOneCentresTheActiveOne) {
    const curvy::NodeRef second = document_.addArtboard(BLRect(400.0, 300.0, 100.0, 100.0));
    canvas_.zoomToFitAll();
    paint();
    const BLPoint from = canvas_.toView(BLPoint(0.0, 0.0)), to = canvas_.toView(BLPoint(500.0, 400.0));
    EXPECT_NEAR(from.y, 40.0, 0.5);
    EXPECT_NEAR(to.y, 160.0, 0.5);
    EXPECT_NEAR((from.x + to.x) * 0.5, 150.0, 0.5);

    document_.setActiveArtboard(second);
    canvas_.zoomToFit();
    paint();
    const BLPoint centre = canvas_.toView(BLPoint(450.0, 350.0));
    EXPECT_NEAR(centre.x, 150.0, 0.5);
    EXPECT_NEAR(centre.y, 100.0, 0.5);

    document_.setActiveArtboard(document_.artboards().front());
    paint();
    EXPECT_NEAR(canvas_.toView(BLPoint(450.0, 350.0)).x, 150.0, 0.5) << "another becoming active does not move the view";
}
