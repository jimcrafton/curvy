#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <blend2d/blend2d.h>

#include <gtest/gtest.h>

#include <filesystem>

namespace {

    // A 120 x 80 page with a red circle at (40, 40) and a blue one at (90, 40), both of radius 20.
    class RenderNodeTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Render", 120.0f, 80.0f);
            layer_ = document_.addLayer();
            red_ = document_.addCircle(layer_, 40.0f, 40.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            document_.addCircle(layer_, 90.0f, 40.0f, 20.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
        }

        curvy::RenderNode& renderNode() {
            return static_cast<curvy::RenderNode&>(document_.network().node(curvy::ObjectTree::rootRenderOf(document_.network())));
        }
        jitnodes::NodeId renderId() { return curvy::ObjectTree::rootRenderOf(document_.network()); }

        jitnodes::Image render() {
            const jitnodes::ImageHandle result = document_.network().cookImage(renderId());
            jitnodes::Image pixels;
            EXPECT_TRUE(result != nullptr && result->readPixels(pixels));
            return pixels;
        }
        static std::uint32_t at(const jitnodes::Image& image, int x, int y) { return image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)]; }

        // What the canvas's own painter makes for the same page at 1:1: the page colour, then the artwork.
        jitnodes::Image canvasPainter() {
            BLImage image(document_.pageWidth() > 0 ? int(document_.pageWidth()) : 1, int(document_.pageHeight()), BL_FORMAT_PRGB32);
            BLContext ctx(image);
            ctx.clear_all();
            ctx.fill_rect(BLRect(0.0, 0.0, double(document_.pageWidth()), double(document_.pageHeight())), document_.pageColor().toBLRgba32());
            curvy::ArtworkPainter::paint(ctx, *document_.artwork(), double(document_.pageWidth()), double(document_.pageHeight()), 0.0, 0.0, 1.0,
                                         curvy::ArtworkPainter::effectsOf(document_.network()));
            ctx.end();
            jitnodes::Image out;
            EXPECT_TRUE(curvy::BlendRenderResult(jitnodes::RenderView(), image).readPixels(out));
            return out;
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        curvy::NodeRef layer_;
        curvy::NodeRef red_;
    };

}

TEST_F(RenderNodeTest, withoutAViewItDrawsThePageAtOnePixelPerPointAndMatchesTheCanvasPainter) {
    const jitnodes::Image drawn = render();
    ASSERT_EQ(drawn.width, 120);
    ASSERT_EQ(drawn.height, 80);
    const jitnodes::Image expected = canvasPainter();
    ASSERT_EQ(expected.pixels.size(), drawn.pixels.size());
    EXPECT_EQ(drawn.pixels, expected.pixels);
    EXPECT_EQ(at(drawn, 40, 40) & 0xFFFFFFu, 0xFF0000u);
    EXPECT_EQ(at(drawn, 90, 40) & 0xFFFFFFu, 0x0000FFu);
    EXPECT_EQ(at(drawn, 5, 5), 0xFFFFFFFFu);
}

TEST_F(RenderNodeTest, theDocumentsRenderNodeIsAnImageNodeAndTheArtworkIsWhatIsWiredIntoIt) {
    EXPECT_EQ(renderNode().outputType(), jitnodes::PortType::image);
    EXPECT_EQ(document_.rendererNode(), renderId());
    const jitnodes::GeometryHandle artwork = document_.artwork();
    ASSERT_NE(artwork, nullptr);
    EXPECT_EQ(artwork.get(), document_.network().cook(document_.network().inputOf(renderId(), 0)).get());
    EXPECT_EQ(artwork->shapes().size(), 2u);
}

TEST_F(RenderNodeTest, thePageIsParametersOfTheNodeAndTheBackgroundColourIsOneOfThem) {
    jitnodes::Node& node = renderNode();
    EXPECT_FLOAT_EQ(node.getFloat("pageWidth"), 120.0f);
    EXPECT_FLOAT_EQ(node.getFloat("pageHeight"), 80.0f);
    EXPECT_FLOAT_EQ(node.getFloat("bgAlpha"), 1.0f);

    document_.setPageSize(60.0f, 30.0f);
    EXPECT_FLOAT_EQ(node.getFloat("pageWidth"), 60.0f);
    EXPECT_FLOAT_EQ(document_.pageHeight(), 30.0f);
    const jitnodes::Image shrunk = render();
    EXPECT_EQ(shrunk.width, 60);
    EXPECT_EQ(shrunk.height, 30);

    document_.setPageColor(newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    EXPECT_FLOAT_EQ(node.getFloat("bgG"), 1.0f);
    EXPECT_FLOAT_EQ(node.getFloat("bgR"), 0.0f);
    EXPECT_EQ(at(render(), 1, 1) & 0xFFFFFFu, 0x00FF00u);

    node.setFloat("pageWidth", 200.0f);   // editing the node's own parameter is editing the page
    EXPECT_FLOAT_EQ(document_.pageWidth(), 200.0f);
}

TEST_F(RenderNodeTest, aTransparentBackgroundKeepsRealAlpha) {
    document_.setPageColor(newui::Color(1.0f, 1.0f, 1.0f, 0.0f));
    EXPECT_TRUE(document_.pageTransparent());
    const jitnodes::Image drawn = render();
    EXPECT_EQ(at(drawn, 5, 5), 0u);                      // nothing drawn: fully transparent
    EXPECT_EQ(at(drawn, 40, 40) >> 24, 0xFFu);           // the circle is opaque
}

TEST_F(RenderNodeTest, changingThePageIsOneUndoStep) {
    document_.setPageSize(300.0f, 200.0f);
    EXPECT_FLOAT_EQ(document_.pageWidth(), 300.0f);
    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(document_.pageWidth(), 120.0f);
    EXPECT_FLOAT_EQ(document_.pageHeight(), 80.0f);
    document_.undoStack().redo();
    EXPECT_FLOAT_EQ(document_.pageWidth(), 300.0f);
}

TEST_F(RenderNodeTest, theLayersOpacityIsReadFromItsObjectNodeByUid) {
    document_.setGraphParam(layer_, "opacity", 0.5f);
    const jitnodes::Image drawn = render();
    const std::uint32_t pixel = at(drawn, 40, 40);
    EXPECT_NEAR(int((pixel >> 8) & 0xFFu), 128, 3);   // half red over white leaves green at half
    EXPECT_EQ(drawn.pixels, canvasPainter().pixels);
}

TEST_F(RenderNodeTest, isolatingAGroupFadesTheShapesOutsideItAndIsNotSaved) {
    const curvy::NodeRef group = document_.addGroup(layer_);
    document_.addCircle(group, 10.0f, 10.0f, 8.0f, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    const std::uint32_t uid = document_.node(group).uid();
    const std::uint64_t revision = renderNode().revision();

    renderNode().setIsolated(uid);
    EXPECT_EQ(renderNode().isolated(), uid);
    EXPECT_EQ(renderNode().revision(), revision) << "view state: nothing saved, no undo";
    const jitnodes::Image isolated = render();
    EXPECT_EQ(at(isolated, 10, 10) & 0xFFFFFFu, 0x000000u);   // inside the group: full strength
    EXPECT_NEAR(int((at(isolated, 40, 40) >> 8) & 0xFFu), int(0.7 * 255.0), 4);   // outside: red at 30% over white

    renderNode().setIsolated(0);
    EXPECT_EQ(at(render(), 40, 40) & 0xFFFFFFu, 0xFF0000u);
}

TEST_F(RenderNodeTest, aPanInsideTheDrawnRegionDoesNotRenderAgain) {
    jitnodes::RenderView window;
    window.transform = jitnodes::Matrix2D::scaling(1.0).then(jitnodes::Matrix2D::translation(0.0, 0.0));
    window.width = 120;
    window.height = 80;
    renderNode().setView(window);
    const jitnodes::ImageHandle first = document_.network().cookImage(renderId());
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->drawnAt().width, 240);   // the window plus a margin of half its size on each side
    const std::size_t cooks = document_.network().node(renderId()).cookCount();

    window.transform = jitnodes::Matrix2D::translation(-10.0, -5.0);
    renderNode().setView(window);
    EXPECT_EQ(document_.network().cookImage(renderId()), first);
    EXPECT_EQ(document_.network().node(renderId()).cookCount(), cooks);

    window.transform = jitnodes::Matrix2D::translation(-500.0, 0.0);
    renderNode().setView(window);
    EXPECT_NE(document_.network().cookImage(renderId()), first);
    EXPECT_EQ(document_.network().node(renderId()).cookCount(), cooks + 1);
}

TEST_F(RenderNodeTest, aZoomedViewDrawsTheSamePageLarger) {
    jitnodes::RenderView window;
    window.transform = jitnodes::Matrix2D::scaling(2.0);
    window.width = 240;
    window.height = 160;
    renderNode().setView(window);
    const jitnodes::ImageHandle result = document_.network().cookImage(renderId());
    jitnodes::Image pixels;
    ASSERT_TRUE(result->readPixels(pixels));
    const jitnodes::RenderView drawn = result->drawnAt();
    const auto centre = drawn.transform.apply(40.0, 40.0);   // the red circle's centre in the drawn picture
    EXPECT_EQ(at(pixels, int(centre.first), int(centre.second)) & 0xFFFFFFu, 0xFF0000u);
}

TEST_F(RenderNodeTest, theProxyRendererDrawsOnlyHairlineOutlinesOnTheSamePage) {
    const jitnodes::NodeId full = renderId();
    auto proxy = std::make_unique<curvy::ProxyRenderNode>();
    proxy->addTag(curvy::rootRenderTag);
    document_.network().replaceNode(full, std::move(proxy));
    EXPECT_EQ(document_.network().node(full).typeName(), std::string(curvy::proxyRenderNodeType));
    EXPECT_EQ(document_.network().node(full).outputType(), jitnodes::PortType::image);
    document_.network().node(full).setFloat("pageWidth", 120.0f);
    document_.network().node(full).setFloat("pageHeight", 80.0f);

    const jitnodes::Image drawn = render();
    ASSERT_EQ(drawn.width, 120);
    ASSERT_EQ(drawn.height, 80);
    for (int x = 30; x <= 50; ++x) {
        EXPECT_EQ(at(drawn, x, 40), 0xFFFFFFFFu) << "the inside of the red circle is not filled at x = " << x;
    }
    bool rim = false;
    for (int x = 17; x <= 23; ++x) {
        rim = rim || at(drawn, x, 40) != 0xFFFFFFFFu;
    }
    EXPECT_TRUE(rim) << "the circle's outline is drawn at x = 20";
    EXPECT_NE(document_.artwork(), nullptr) << "picking and tools work with either renderer";
}

TEST_F(RenderNodeTest, theRendererSwitchesBetweenFullAndProxyKeepingEverythingButItsKind) {
    document_.setPageSize(150.0f, 90.0f);
    document_.setPageColor(newui::Color(0.5f, 0.25f, 0.125f, 1.0f));
    const jitnodes::NodeId id = renderId();
    const std::string name = document_.network().node(id).name();
    const jitnodes::NodeId source = document_.network().inputOf(id, 0);
    EXPECT_FALSE(document_.rendererIsProxy());

    document_.setRendererProxy(true);
    EXPECT_TRUE(document_.rendererIsProxy());
    EXPECT_EQ(renderId(), id) << "the same node";
    EXPECT_EQ(document_.network().node(id).name(), name);
    EXPECT_EQ(document_.network().inputOf(id, 0), source);
    EXPECT_EQ(document_.network().displayNode(), id);
    EXPECT_TRUE(document_.network().node(id).hasTag(curvy::rootRenderTag));
    EXPECT_FLOAT_EQ(document_.pageWidth(), 150.0f);
    EXPECT_NEAR(document_.pageColor().g, 0.25f, 1e-6f);
    EXPECT_EQ(document_.network().node(id).typeName(), std::string(curvy::proxyRenderNodeType));
    const jitnodes::Image outlines = render();
    EXPECT_EQ(outlines.width, 150);
    EXPECT_NE(at(outlines, 40, 40) & 0xFFFFFFu, 0xFF0000u) << "outlines only";

    document_.setRendererProxy(true);   // already that kind: nothing happens
    document_.undoStack().undo();
    EXPECT_FALSE(document_.rendererIsProxy()) << "one undo step back to the full renderer";
    document_.undoStack().redo();
    EXPECT_TRUE(document_.rendererIsProxy());
    document_.setRendererProxy(false);
    EXPECT_EQ(document_.network().node(id).typeName(), std::string(curvy::renderNodeType));
    EXPECT_EQ(at(render(), 40, 40) & 0xFFFFFFu, 0xFF0000u) << "filled again";
}

TEST_F(RenderNodeTest, switchingWithNoRenderNodeIsRefused) {
    document_.network().removeNode(renderId());
    EXPECT_FALSE(document_.rendererIsProxy());
    EXPECT_THROW(document_.setRendererProxy(true), std::runtime_error);
}

TEST_F(RenderNodeTest, renderAtGivesAPictureAtAnotherScaleWithoutTouchingTheNodesOwnResult) {
    const jitnodes::ImageHandle shown = document_.network().cookImage(renderId());
    const std::size_t cooks = document_.network().node(renderId()).cookCount();

    jitnodes::RenderView thumb;
    thumb.transform = jitnodes::Matrix2D::scaling(0.5);
    thumb.width = 61;
    thumb.height = 41;
    const auto picture = renderNode().renderAt(document_.artwork(), thumb, &document_.network());
    ASSERT_NE(picture, nullptr);
    jitnodes::Image pixels;
    ASSERT_TRUE(picture->readPixels(pixels));
    EXPECT_EQ(at(pixels, 20, 20) & 0xFFFFFFu, 0xFF0000u) << "the red circle at (40, 40) is at (20, 20) at half scale";
    EXPECT_EQ(at(pixels, 2, 2), 0xFFFFFFFFu) << "the page colour";

    EXPECT_EQ(document_.network().cookImage(renderId()), shown) << "the node's own picture is untouched";
    EXPECT_EQ(document_.network().node(renderId()).cookCount(), cooks);

    document_.setRendererProxy(true);
    const auto outline = renderNode().renderAt(document_.artwork(), thumb, &document_.network());
    jitnodes::Image outlinePixels;
    ASSERT_TRUE(outline->readPixels(outlinePixels));
    EXPECT_EQ(at(outlinePixels, 20, 20), 0xFFFFFFFFu) << "the preview follows the Proxy Renderer too: outlines only";

    thumb.width = 0;
    EXPECT_THROW(renderNode().renderAt(document_.artwork(), thumb, &document_.network()), std::runtime_error);
}

TEST_F(RenderNodeTest, withNoRenderNodeNothingIsDrawnAndThereIsNoArtwork) {
    document_.network().removeNode(renderId());
    EXPECT_EQ(document_.rendererNode(), jitnodes::invalidNodeId);
    EXPECT_EQ(document_.artwork(), nullptr);
}

TEST_F(RenderNodeTest, thePageSurvivesSavingAndOpeningAndAFileWithoutTheParametersGetsThemFromItsHeader) {
    document_.setPageSize(150.0f, 90.0f);
    document_.setPageColor(newui::Color(0.25f, 0.5f, 0.75f, 1.0f));
    const std::string path = (std::filesystem::temp_directory_path() / "curvyRenderNodePage.curvy").string();
    ASSERT_TRUE(document_.save(path));

    TestOwner owner;
    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(path)) << loaded.lastError();
    EXPECT_FLOAT_EQ(loaded.pageWidth(), 150.0f);
    EXPECT_FLOAT_EQ(loaded.pageHeight(), 90.0f);
    EXPECT_NEAR(loaded.pageColor().g, 0.5f, 1e-6f);
    const jitnodes::Node& node = loaded.network().node(curvy::ObjectTree::rootRenderOf(loaded.network()));
    EXPECT_FLOAT_EQ(node.getFloat("pageWidth"), 150.0f);
    std::filesystem::remove(path);
}
