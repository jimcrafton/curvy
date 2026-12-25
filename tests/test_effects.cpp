#include "curvy/document/camerapicture.h"
#include "curvy/document/effectnodes.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/core/threadPool.h>
#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::SketchDocument;
using jitnodes::FloatImage;

namespace {

    FloatImage filled(int width, int height, float r, float g, float b, float a = 1.0f) {
        FloatImage image;
        image.linear = true;
        image.width = width;
        image.height = height;
        for (int i = 0; i < width * height; ++i) {
            image.rgba.insert(image.rgba.end(), {r * a, g * a, b * a, a});
        }
        return image;
    }

    std::shared_ptr<const jitnodes::FloatImageResult> handleOf(FloatImage image) {
        return std::make_shared<const jitnodes::FloatImageResult>(jitnodes::RenderView(), std::move(image));
    }

    const float* at(const FloatImage& image, int x, int y) {
        return image.rgba.data() + (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4;
    }

    FloatImage through(const jitnodes::ImageNode& node, const FloatImage& picture, jitnodes::ThreadPool* pool = nullptr) {
        const jitnodes::ImageHandle result = node.apply(handleOf(picture), jitnodes::ImageCook{0.0, pool});
        const auto* floats = dynamic_cast<const jitnodes::FloatImageResult*>(result.get());
        EXPECT_NE(floats, nullptr);
        return floats != nullptr ? floats->image() : FloatImage();
    }

    void expectColour(const FloatImage& image, float r, float g, float b, int x = 0, int y = 0) {
        const float* px = at(image, x, y);
        EXPECT_NEAR(px[0], r, 1e-4f);
        EXPECT_NEAR(px[1], g, 1e-4f);
        EXPECT_NEAR(px[2], b, 1e-4f);
    }

}

TEST(GradeNode, exposureMultipliesByStopsAndKeepsValuesAboveOne) {
    curvy::GradeNode grade;
    grade.setFloat("exposure", 1.0f);
    expectColour(through(grade, filled(2, 2, 0.25f, 1.0f, 3.0f)), 0.5f, 2.0f, 6.0f);
}

TEST(GradeNode, contrastTurnsAroundThePivot) {
    curvy::GradeNode grade;
    grade.setFloat("contrast", 2.0f);
    expectColour(through(grade, filled(1, 1, 0.18f, 0.36f, 1.8f)), 0.18f, 0.72f, 18.0f);
    grade.setFloat("pivot", 0.36f);
    expectColour(through(grade, filled(1, 1, 0.18f, 0.36f, 0.72f)), 0.09f, 0.36f, 1.44f);
}

TEST(GradeNode, saturationWorksAroundTheBrightnessOfThePixel) {
    curvy::GradeNode grade;
    grade.setFloat("saturation", 0.0f);
    const float grey = 0.2126f * 2.0f + 0.7152f * 0.5f + 0.0722f * 0.25f;
    expectColour(through(grade, filled(1, 1, 2.0f, 0.5f, 0.25f)), grey, grey, grey);
}

TEST(GradeNode, temperatureAndTintMoveTheChannels) {
    curvy::GradeNode warm;
    warm.setFloat("temperature", 1.0f);
    expectColour(through(warm, filled(1, 1, 0.5f, 0.5f, 0.5f)), 0.5f * std::sqrt(2.0f), 0.5f, 0.5f / std::sqrt(2.0f));
    curvy::GradeNode magenta;
    magenta.setFloat("tint", 1.0f);
    expectColour(through(magenta, filled(1, 1, 0.5f, 0.5f, 0.5f)), 0.5f, 0.5f / std::sqrt(2.0f), 0.5f);
}

TEST(GradeNode, liftGammaAndGainWorkPerChannel) {
    curvy::GradeNode grade;
    grade.setFloat("liftR", 1.0f);
    grade.setFloat("gammaG", 1.0f);
    grade.setFloat("gainB", 1.0f);
    expectColour(through(grade, filled(1, 1, 0.2f, 0.25f, 2.0f)), 0.3f, 0.5f, 4.0f);
}

TEST(GradeNode, worksOnTheColourUnderTheAlpha) {
    curvy::GradeNode grade;
    grade.setFloat("contrast", 2.0f);
    const FloatImage result = through(grade, filled(1, 1, 0.36f, 0.36f, 0.36f, 0.5f));
    expectColour(result, 0.36f, 0.36f, 0.36f);   // 0.72 under an alpha of a half
    EXPECT_FLOAT_EQ(at(result, 0, 0)[3], 0.5f);
}

TEST(VignetteNode, darkensTheEdgeAndLeavesTheMiddle) {
    curvy::VignetteNode vignette;
    vignette.setFloat("amount", 1.0f);
    vignette.setFloat("size", 0.5f);
    vignette.setFloat("softness", 0.5f);
    const FloatImage result = through(vignette, filled(101, 51, 4.0f, 2.0f, 1.0f));
    expectColour(result, 4.0f, 2.0f, 1.0f, 50, 25);
    expectColour(result, 0.0f, 0.0f, 0.0f, 0, 0);
    // Three quarters of the way out it is halfway along the soft edge.
    const float d = (88.0f + 0.5f - 50.5f) / 50.5f, t = (d - 0.5f) / 0.5f, mix = t * t * (3.0f - 2.0f * t);
    expectColour(result, 4.0f * (1.0f - mix), 2.0f * (1.0f - mix), 1.0f - mix, 88, 25);
}

TEST(VignetteNode, sizesAreFractionsOfThePicture) {
    curvy::VignetteNode vignette;
    vignette.setFloat("amount", 0.8f);
    const FloatImage little = through(vignette, filled(50, 30, 1.0f, 1.0f, 1.0f)), large = through(vignette, filled(500, 300, 1.0f, 1.0f, 1.0f));
    EXPECT_NEAR(at(little, 2, 15)[0], at(large, 25, 155)[0], 0.01f);
    EXPECT_NEAR(at(little, 45, 3)[0], at(large, 455, 35)[0], 0.01f);
}

TEST(VignetteNode, roundnessMakesACircleAndTheCentreMoves) {
    curvy::VignetteNode vignette;
    vignette.setFloat("amount", 1.0f);
    vignette.setFloat("size", 1.0f);
    vignette.setFloat("softness", 0.0f);
    vignette.setFloat("roundness", 1.0f);
    const FloatImage circle = through(vignette, filled(200, 100, 1.0f, 1.0f, 1.0f));
    expectColour(circle, 0.0f, 0.0f, 0.0f, 40, 50);
    expectColour(circle, 1.0f, 1.0f, 1.0f, 60, 50);
    vignette.setFloat("centreX", 0.25f);
    expectColour(through(vignette, filled(200, 100, 1.0f, 1.0f, 1.0f)), 1.0f, 1.0f, 1.0f, 40, 50);
}

TEST(VignetteNode, mixesTowardsItsColourInLinearLightAndKeepsTheAlpha) {
    curvy::VignetteNode vignette;
    vignette.setFloat("amount", 1.0f);
    vignette.setFloat("size", 0.0f);
    vignette.setFloat("softness", 0.01f);
    vignette.setFloat("colourR", 0.5f);
    const FloatImage result = through(vignette, filled(10, 10, 1.0f, 1.0f, 1.0f, 0.5f));
    expectColour(result, FloatImage::srgbToLinear(0.5f) * 0.5f, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(at(result, 0, 0)[3], 0.5f);
}

TEST(EffectNodes, aNodeWithNothingToDoOrBypassedHandsOnTheSamePicture) {
    const jitnodes::ImageHandle picture = handleOf(filled(4, 4, 0.5f, 2.0f, 0.1f));
    curvy::GradeNode grade;
    EXPECT_EQ(grade.apply(picture, {}), picture) << "a new grade changes nothing";
    grade.setFloat("exposure", 1.0f);
    EXPECT_NE(grade.apply(picture, {}), picture);
    grade.setBypassed(true);
    EXPECT_EQ(grade.apply(picture, {}), picture);
    curvy::VignetteNode vignette;
    EXPECT_NE(vignette.apply(picture, {}), picture);
    vignette.setFloat("amount", 0.0f);
    EXPECT_EQ(vignette.apply(picture, {}), picture);
}

TEST(EffectNodes, thePoolGivesTheSamePixels) {
    jitnodes::ThreadPool pool(4);
    curvy::GradeNode grade;
    grade.setFloat("exposure", 0.7f);
    grade.setFloat("contrast", 1.3f);
    curvy::VignetteNode vignette;
    const FloatImage picture = filled(300, 200, 0.4f, 1.5f, 0.2f);
    EXPECT_EQ(through(grade, picture).rgba, through(grade, picture, &pool).rgba);
    EXPECT_EQ(through(vignette, picture).rgba, through(vignette, picture, &pool).rgba);
}

namespace {

    // A 100 x 80 white page with a red circle.
    class Effects : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Effects", 100.0f, 80.0f);
            document_.addCircle(document_.addLayer(), 30.0f, 40.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            render_ = NodeRef(document_.rendererNode());
        }

        jitnodes::Network& net() { return document_.network(); }
        NodeRef source(const NodeRef& node) { return NodeRef(net().inputOf(node.id, 0)); }
        bool tagged(const NodeRef& node) { return document_.node(node).hasTag(curvy::imageDisplayTag); }
        std::size_t tags() {
            std::size_t count = 0;
            for (const jitnodes::NodeId id : net().nodeIds()) {
                count += net().node(id).hasTag(curvy::imageDisplayTag) ? 1 : 0;
            }
            return count;
        }
        std::vector<NodeRef> effects() { return document_.imageEffects(); }
        static std::uint32_t pixel(const BLImage& image, int x, int y) {
            BLImageData data;
            image.get_data(&data);
            return *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + data.stride * y + x * 4);
        }

        SketchDocument document_;
        NodeRef render_;
    };

}

TEST_F(Effects, aNewDocumentsImageDisplayNodeIsItsRenderNode) {
    EXPECT_EQ(document_.imageDisplay(), render_);
    EXPECT_EQ(net().imageDisplayNode(), render_.id);
    EXPECT_TRUE(tagged(render_));
    EXPECT_TRUE(effects().empty());
    EXPECT_TRUE(document_.imageEffectsJoined());
}

TEST_F(Effects, anAddedEffectGoesAtTheEndAndIsOneUndoStep) {
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    const NodeRef vignette = document_.addImageEffect(curvy::vignetteNodeType);
    EXPECT_EQ(effects(), (std::vector<NodeRef>{grade, vignette}));
    EXPECT_EQ(source(grade), render_);
    EXPECT_EQ(source(vignette), grade);
    EXPECT_EQ(document_.imageDisplay(), vignette);
    EXPECT_TRUE(tagged(vignette));
    EXPECT_EQ(tags(), 1u);
    document_.undoStack().undo();
    EXPECT_EQ(effects(), (std::vector<NodeRef>{grade}));
    EXPECT_EQ(document_.imageDisplay(), grade);
    document_.undoStack().undo();
    EXPECT_TRUE(effects().empty());
    EXPECT_TRUE(tagged(render_));
    document_.undoStack().redo();
    document_.undoStack().redo();
    EXPECT_EQ(effects(), (std::vector<NodeRef>{grade, vignette}));
}

TEST(EmptyDocumentEffects, theFirstEffectMakesTheRenderNodeInTheSameStep) {
    SketchDocument document;
    document.newBlank("Empty", 100.0f, 80.0f);
    ASSERT_TRUE(document.graphIsEmpty());
    const NodeRef grade = document.addImageEffect(curvy::gradeNodeType);
    EXPECT_EQ(document.imageEffects(), (std::vector<NodeRef>{grade}));
    EXPECT_TRUE(document.imageEffectsJoined());
    document.addCircle(document.addLayer(), 30.0f, 40.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_EQ(document.imageEffects(), (std::vector<NodeRef>{grade}));
    while (document.undoStack().canUndo()) {
        document.undoStack().undo();
    }
    EXPECT_TRUE(document.graphIsEmpty());
}

TEST_F(Effects, theSameKindAgainGetsANumber) {
    document_.addImageEffect(curvy::gradeNodeType);
    const NodeRef second = document_.addImageEffect(curvy::gradeNodeType);
    EXPECT_EQ(curvy::objectLabel(document_.node(second)), "Colour grade 2");
}

TEST_F(Effects, theOrderFollowsAMoveAndUndo) {
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType), b = document_.addImageEffect(curvy::vignetteNodeType),
                  c = document_.addImageEffect(curvy::gradeNodeType);
    document_.moveImageEffect(c, 0);
    EXPECT_EQ(effects(), (std::vector<NodeRef>{c, a, b}));
    EXPECT_EQ(source(c), render_);
    EXPECT_EQ(document_.imageDisplay(), b);
    EXPECT_EQ(tags(), 1u);
    document_.moveImageEffect(c, 2);
    EXPECT_EQ(effects(), (std::vector<NodeRef>{a, b, c}));
    document_.undoStack().undo();
    EXPECT_EQ(effects(), (std::vector<NodeRef>{c, a, b}));
    EXPECT_THROW(document_.moveImageEffect(a, 3), std::runtime_error);
}

TEST_F(Effects, removingOneJoinsItsNeighbours) {
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType), b = document_.addImageEffect(curvy::vignetteNodeType),
                  c = document_.addImageEffect(curvy::gradeNodeType);
    document_.removeImageEffect(b);
    EXPECT_EQ(effects(), (std::vector<NodeRef>{a, c}));
    document_.removeGraphNode(c);   // as the graph view does
    EXPECT_EQ(effects(), (std::vector<NodeRef>{a}));
    EXPECT_EQ(document_.imageDisplay(), a);
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(effects(), (std::vector<NodeRef>{a, b, c}));
    document_.removeGraphNodes({a, b, c});
    EXPECT_TRUE(effects().empty());
    EXPECT_EQ(document_.imageDisplay(), render_);
    EXPECT_TRUE(tagged(render_));
}

TEST_F(Effects, outputsAtTheEndFollowItAndOthersStay) {
    const NodeRef output = document_.ensureOutputNode("out.png");
    EXPECT_EQ(source(output), render_);
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType);
    EXPECT_EQ(source(output), a);
    const NodeRef plain = document_.addGraphNode("imageOut");
    document_.connectGraphNodes(render_, plain);
    const NodeRef b = document_.addImageEffect(curvy::vignetteNodeType);
    EXPECT_EQ(source(output), b);
    EXPECT_EQ(source(plain), render_) << "wired elsewhere by hand";
    EXPECT_EQ(document_.outputNode(), output);
    document_.moveImageEffect(b, 0);
    EXPECT_EQ(source(output), a);
    document_.removeImageEffect(a);
    EXPECT_EQ(source(output), b);
}

TEST_F(Effects, theImageDisplayNodeIsSavedAndLoaded) {
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType);
    const NodeRef b = document_.addImageEffect(curvy::vignetteNodeType);
    document_.setGraphParam(a, "exposure", 1.5f);
    document_.setNodeBypassed(b, true);
    document_.setImageDisplay(a);
    SketchDocument other;
    ASSERT_TRUE(other.graphFromText(document_.graphToText()));
    ASSERT_EQ(other.imageEffects().size(), 1u);
    const NodeRef read = other.imageEffects().front();
    EXPECT_EQ(other.imageDisplay(), read);
    EXPECT_EQ(curvy::objectLabel(other.node(read)), "Colour grade");
    EXPECT_FLOAT_EQ(other.node(read).getFloat("exposure"), 1.5f);
}

TEST_F(Effects, theDisplayCanBeSetToAnEffectOrTheRenderNodeOnly) {
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType);
    document_.addImageEffect(curvy::vignetteNodeType);
    document_.setNodeDisplayed(a);
    EXPECT_EQ(document_.imageDisplay(), a);
    EXPECT_EQ(net().displayNode(), render_.id) << "the canvas's display node stays";
    document_.setImageDisplay(NodeRef());
    EXPECT_EQ(document_.imageDisplay(), render_);
    EXPECT_THROW(document_.setImageDisplay(document_.addGraphNode("circle")), std::runtime_error);
    EXPECT_THROW(document_.setGraphTags(a, {curvy::imageDisplayTag}), std::runtime_error);
}

TEST_F(Effects, wiresThatDoNotLeadToTheRenderNodeShowThePlainPicture) {
    const NodeRef a = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(a, "exposure", -4.0f);
    net().disconnect(a.id, 0);
    EXPECT_FALSE(document_.imageEffectsJoined());
    curvy::CameraPicture picture;
    EXPECT_EQ(pixel(picture.page(document_, 1.0), 80, 10), 0xFFFFFFFFu);
}

TEST_F(Effects, thePictureGoesThroughTheEffectsUnlessTheyAreOff) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    curvy::CameraPicture picture;
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80), 80, 10), 0xFFFFFFFFu);
    document_.setGraphParam(grade, "exposure", -1.0f);
    const std::uint32_t half = std::uint32_t(std::lround(FloatImage::linearToSrgb(0.5f) * 255.0f));
    EXPECT_NEAR(pixel(picture.at(document_, camera, 100, 80), 80, 10) & 0xFFu, half, 1.0) << "dithered";
    EXPECT_TRUE(picture.holds(document_, camera, 100, 80));
    EXPECT_FALSE(picture.holds(document_, camera, 100, 80, 0, false));
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80, 0, false), 80, 10), 0xFFFFFFFFu);
    EXPECT_NEAR(pixel(picture.page(document_, 1.0), 80, 10) & 0xFFu, half, 1.0);
    document_.setNodeBypassed(grade, true);
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80), 80, 10), 0xFFFFFFFFu);
}

TEST_F(Effects, whatIsAboveWhiteIsClampedOnlyOnTheScreen) {
    const NodeRef bright = document_.addImageEffect(curvy::gradeNodeType), dark = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(bright, "exposure", 3.0f);
    curvy::CameraPicture picture;
    EXPECT_EQ(pixel(picture.page(document_, 1.0), 80, 10), 0xFFFFFFFFu);
    document_.setGraphParam(dark, "exposure", -3.0f);
    EXPECT_EQ(pixel(picture.page(document_, 1.0), 80, 10), 0xFFFFFFFFu) << "back to white, not to an eighth of it";
}

TEST_F(Effects, aKeyedParameterFollowsTheTime) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    document_.setTime(0.0);
    document_.setGraphKey(grade, "exposure", 0.0f);
    document_.setTime(1.0);
    document_.setGraphKey(grade, "exposure", -2.0f);
    curvy::CameraPicture picture;
    document_.setTime(0.0);
    const std::uint32_t before = pixel(picture.at(document_, camera, 100, 80), 80, 10) & 0xFFu;
    document_.setTime(1.0);
    EXPECT_LT(pixel(picture.at(document_, camera, 100, 80), 80, 10) & 0xFFu, before);
}

TEST_F(Effects, anExrRenderGoesThroughTheChainAndKeepsValuesAboveOne) {
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(grade, "exposure", 2.0f);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyEffectsTest";
    std::filesystem::create_directories(folder);
    const NodeRef output = document_.ensureOutputNode((folder / "graded.$F4.exr").u8string());
    EXPECT_EQ(source(output), grade);
    curvy::RenderOverrides overrides;
    overrides.start = 1;
    overrides.end = 1;
    curvy::RenderJob job(document_, output.id, overrides);
    const std::vector<std::string> written = job.run(nullptr);
    ASSERT_EQ(written.size(), 1u);
    const FloatImage image = jitnodes::ExrImage::read(written.front()).toFloatImage();
    EXPECT_NEAR(at(image, image.width * 8 / 10, image.height / 8)[0], 4.0f, 0.01f) << "white, two stops up";
    std::filesystem::remove_all(folder);
}

TEST_F(Effects, theSummarySaysWhatIsSet) {
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    EXPECT_EQ(curvy::effectSummary(net(), grade.id), "changes nothing yet");
    document_.setGraphParam(grade, "exposure", 0.4f);
    document_.setGraphParam(grade, "contrast", 1.15f);
    document_.setGraphParam(grade, "liftR", 0.6f);
    document_.setGraphParam(grade, "liftG", 0.6f);
    const std::string text = curvy::effectSummary(net(), grade.id);
    EXPECT_NE(text.find("exposure +0.40"), std::string::npos) << text;
    EXPECT_NE(text.find("contrast 1.15"), std::string::npos) << text;
    EXPECT_EQ(text.find("lift"), text.rfind("lift")) << text;
}
