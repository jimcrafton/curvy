#include "curvy/document/camerapicture.h"
#include "curvy/document/effectnodes.h"
#include "curvy/document/flarenode.h"
#include "curvy/document/imagechain.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/core/threadPool.h>
#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>
#include <jitnodes/geo/imageFilters.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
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

    // A black picture with a square of light in the middle, `part` of its height across.
    FloatImage lit(int width, int height, float light, float part) {
        FloatImage image = filled(width, height, 0.0f, 0.0f, 0.0f);
        const int side = int(std::lround(float(height) * part)), left = (width - side) / 2, top = (height - side) / 2;
        for (int y = top; y < top + side; ++y) {
            for (int x = left; x < left + side; ++x) {
                float* px = image.rgba.data() + (std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4;
                px[0] = px[1] = px[2] = light;
            }
        }
        return image;
    }

    FloatImage atFrame(const jitnodes::ImageNode& node, const FloatImage& picture, int frame, jitnodes::ThreadPool* pool = nullptr) {
        FloatImage out;
        EXPECT_TRUE(node.apply(handleOf(picture), jitnodes::ImageCook{double(frame) / 24.0, pool, 24.0})->readFloatPixels(out));
        return out;
    }

    // The mean and the deviation of the square root of a channel.
    std::pair<double, double> grainOf(const FloatImage& image, int channel = 0) {
        double sum = 0.0, squares = 0.0;
        const double count = double(image.width) * double(image.height);
        for (std::size_t i = std::size_t(channel); i < image.rgba.size(); i += 4) {
            const double v = std::sqrt(double(image.rgba[i]));
            sum += v;
            squares += v * v;
        }
        return {sum / count, std::sqrt((std::max)(squares / count - (sum / count) * (sum / count), 0.0))};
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

TEST(BloomNode, keepsValuesAboveOneAndGlowsMoreFromBrighterLight) {
    curvy::BloomNode bloom;
    const FloatImage white = through(bloom, lit(240, 160, 1.0f, 0.1f)), bright = through(bloom, lit(240, 160, 8.0f, 0.1f));
    EXPECT_GT(at(bright, 120, 80)[0], 8.0f);
    EXPECT_GT(at(white, 120, 95)[0], 0.0f) << "outside the light";
    EXPECT_GT(at(bright, 120, 95)[0], at(white, 120, 95)[0] * 8.0f) << "more than in proportion: less of it lies under the threshold";
    const auto reach = [](const FloatImage& image) {
        int x = 120;
        while (x < 239 && at(image, x, 80)[0] > 0.01f) {
            ++x;
        }
        return x;
    };
    EXPECT_GT(reach(bright), reach(white) + 5) << "a bigger glow";
    EXPECT_FLOAT_EQ(at(bright, 0, 0)[3], 1.0f);
}

TEST(BloomNode, addsTheLightAboveTheThresholdAndNoMore) {
    curvy::BloomNode bloom;
    bloom.setFloat("threshold", 1.0f);
    bloom.setFloat("knee", 0.0f);
    bloom.setFloat("radius", 0.1f);
    bloom.setFloat("intensity", 0.5f);
    const FloatImage before = lit(300, 300, 5.0f, 0.1f), after = through(bloom, before);
    double added = 0.0;
    for (std::size_t i = 0; i < before.rgba.size(); i += 4) {
        added += double(after.rgba[i]) - double(before.rgba[i]);
    }
    EXPECT_NEAR(added, 30.0 * 30.0 * 4.0 * 0.5, 5.0);
    const FloatImage dim = lit(50, 50, 0.9f, 0.2f);
    EXPECT_EQ(through(bloom, dim).rgba, dim.rgba) << "nothing above the threshold";
}

TEST(BloomNode, theKneeSetsInSoftlyBelowTheThreshold) {
    curvy::BloomNode bloom;
    bloom.setFloat("threshold", 1.0f);
    bloom.setFloat("knee", 0.5f);
    bloom.setFloat("radius", 0.0f);
    expectColour(through(bloom, filled(4, 4, 0.4f, 0.4f, 0.4f)), 0.4f, 0.4f, 0.4f);
    expectColour(through(bloom, filled(4, 4, 1.0f, 1.0f, 1.0f)), 1.125f, 1.125f, 1.125f);
    expectColour(through(bloom, filled(4, 4, 3.0f, 3.0f, 3.0f)), 5.0f, 5.0f, 5.0f);
}

TEST(BloomNode, theTintColoursTheGlowOnly) {
    curvy::BloomNode bloom;
    bloom.setFloat("tintG", 0.0f);
    bloom.setFloat("tintB", 0.0f);
    const FloatImage result = through(bloom, lit(100, 100, 4.0f, 0.1f));
    EXPECT_GT(at(result, 50, 60)[0], 0.0f);
    EXPECT_EQ(at(result, 50, 60)[1], 0.0f);
    EXPECT_FLOAT_EQ(at(result, 50, 50)[2], 4.0f);
}

TEST(BloomNode, halfSizeLooksLikeFullSizeMadeSmall) {
    curvy::BloomNode bloom;
    for (const float radius : {0.02f, 0.15f, 0.6f}) {
        bloom.setFloat("radius", radius);
        const FloatImage full = lit(480, 320, 6.0f, 0.125f);
        const FloatImage shrunk = jitnodes::imageFilters::halved(through(bloom, full));
        const FloatImage half = through(bloom, jitnodes::imageFilters::halved(full));
        ASSERT_EQ(half.rgba.size(), shrunk.rgba.size());
        float worst = 0.0f;
        double squares = 0.0;
        for (std::size_t i = 0; i < half.rgba.size(); ++i) {
            const float difference = std::fabs(half.rgba[i] - shrunk.rgba[i]);
            worst = (std::max)(worst, difference);
            squares += double(difference) * double(difference);
        }
        EXPECT_LT(std::sqrt(squares / double(half.rgba.size())), 0.006 * 6.0) << "radius " << radius;
        EXPECT_LT(worst, 0.05f * 6.0f) << "at the hard edge of the light, where the narrowest blurs are under a pixel; radius " << radius;
    }
}

TEST(BloomNode, theGlowShowsWhereThePictureIsSeeThrough) {
    curvy::BloomNode bloom;
    FloatImage picture = lit(100, 100, 4.0f, 0.1f);
    for (std::size_t i = 0; i < picture.rgba.size(); i += 4) {
        picture.rgba[i + 3] = picture.rgba[i] > 0.0f ? 1.0f : 0.0f;
    }
    const FloatImage result = through(bloom, picture);
    const float* px = at(result, 50, 60);
    EXPECT_GT(px[3], 0.0f);
    EXPECT_NEAR(px[3], (std::min)(px[0], 1.0f), 1e-5f);
}

TEST(FringeNode, movesRedOutAndBlueInAndLeavesTheCentreAlone) {
    curvy::FringeNode fringe;
    fringe.setFloat("amount", 0.1f);
    FloatImage picture = filled(201, 101, 0.2f, 0.2f, 0.2f);
    for (const int x : {100, 150}) {
        float* px = picture.rgba.data() + (std::size_t(50) * 201u + std::size_t(x)) * 4;
        px[0] = px[1] = px[2] = 3.0f;
    }
    const FloatImage result = through(fringe, picture);
    expectColour(result, 3.0f, 3.0f, 3.0f, 100, 50);
    EXPECT_NEAR(at(result, 155, 50)[0], 3.0f, 0.4f) << "red: 50 pixels from the centre to 55";
    EXPECT_NEAR(at(result, 145, 50)[2], 3.0f, 0.4f) << "blue: to 45";
    expectColour(result, 0.2f, 3.0f, 0.2f, 150, 50);
    EXPECT_FLOAT_EQ(at(result, 0, 0)[3], 1.0f);
}

TEST(GrainNode, isTheSameForAFrameAndChangesWithTheFrameAndTheSeed) {
    jitnodes::ThreadPool pool(4);
    curvy::GrainNode grain;
    const FloatImage grey = filled(120, 80, 0.2f, 0.2f, 0.2f);
    const FloatImage first = atFrame(grain, grey, 7);
    EXPECT_EQ(first.rgba, atFrame(grain, grey, 7, &pool).rgba);
    EXPECT_NE(first.rgba, atFrame(grain, grey, 8).rgba);
    grain.setFloat("seed", 1.0f);
    EXPECT_NE(first.rgba, atFrame(grain, grey, 7).rgba);
    EXPECT_TRUE(grain.dependsOnPlayhead());
}

TEST(GrainNode, isAsStrongAsItsAmountWhateverItsSize) {
    curvy::GrainNode grain;
    grain.setFloat("response", 0.0f);
    grain.setFloat("amount", 0.2f);
    const FloatImage grey = filled(400, 400, 0.25f, 0.25f, 0.25f);
    for (const float size : {0.005f, 0.0125f, 0.02f}) {
        grain.setFloat("size", size);
        const auto [mean, deviation] = grainOf(atFrame(grain, grey, 1));
        EXPECT_NEAR(mean, 0.5, 0.005) << size;
        EXPECT_NEAR(deviation, 0.05, 0.008) << size;
    }
}

TEST(GrainNode, theResponseTakesItOutOfTheLights) {
    curvy::GrainNode grain;
    grain.setFloat("response", 1.0f);
    const auto deviation = [&](float light) { return grainOf(atFrame(grain, filled(200, 200, light, light, light), 1)).second; };
    EXPECT_GT(deviation(0.04f), deviation(0.5f) * 2.0);
    EXPECT_NEAR(deviation(1.0f), 0.0, 1e-4);
    EXPECT_NEAR(deviation(9.0f), 0.0, 1e-4) << "above white";
}

TEST(GrainNode, isGreyOrColoured) {
    curvy::GrainNode grain;
    const FloatImage grey = filled(50, 50, 0.2f, 0.2f, 0.2f);
    const auto channelsDiffer = [&] {
        const FloatImage result = atFrame(grain, grey, 3);
        for (std::size_t i = 0; i < result.rgba.size(); i += 4) {
            if (std::fabs(result.rgba[i] - result.rgba[i + 1]) > 1e-6f) {
                return true;
            }
        }
        return false;
    };
    EXPECT_FALSE(channelsDiffer());
    grain.setFloat("colour", 1.0f);
    EXPECT_TRUE(channelsDiffer());
}

TEST(GrainNode, thePatternIsTheSameAtHalfTheSize) {
    curvy::GrainNode grain;
    grain.setFloat("size", 0.02f);
    const FloatImage half = atFrame(grain, filled(200, 150, 0.25f, 0.25f, 0.25f), 5);
    const FloatImage shrunk = jitnodes::imageFilters::halved(atFrame(grain, filled(400, 300, 0.25f, 0.25f, 0.25f), 5));
    double difference = 0.0;
    for (std::size_t i = 0; i < half.rgba.size(); i += 4) {
        const double d = std::sqrt(double(half.rgba[i])) - std::sqrt(double(shrunk.rgba[i]));
        difference += d * d;
    }
    difference = std::sqrt(difference / (200.0 * 150.0));
    EXPECT_LT(difference, grainOf(half).second * 0.25);
}

TEST(HighlightBoost, raisesOnlyWhatIsAboveTheThreshold) {
    BLImage image(4, 1, BL_FORMAT_PRGB32);
    BLImageData data;
    ASSERT_EQ(image.make_mutable(&data), BL_SUCCESS);
    auto* pixels = static_cast<std::uint32_t*>(data.pixel_data);
    pixels[0] = 0xFFFFFFFFu;
    pixels[1] = 0xFF808080u;
    pixels[2] = 0x80800000u;   // full red under half an alpha
    pixels[3] = 0u;
    FloatImage plain, boosted;
    const curvy::BlendRenderResult off(jitnodes::RenderView(), image);
    EXPECT_FALSE(off.holdsFloat());
    ASSERT_TRUE(off.readFloatPixels(plain));
    EXPECT_FALSE(plain.linear) << "as every 8-bit picture is read";
    EXPECT_FLOAT_EQ(plain.rgba[0], 1.0f);

    curvy::HighlightBoost boost;
    boost.gain = 2.0f;
    const curvy::BlendRenderResult on(jitnodes::RenderView(), image, boost);
    EXPECT_TRUE(on.holdsFloat());
    ASSERT_TRUE(on.readFloatPixels(boosted));
    ASSERT_TRUE(boosted.linear);
    plain = plain.asLinear();
    EXPECT_NEAR(boosted.rgba[0], 4.0f, 1e-4f) << "white, two stops up";
    EXPECT_NEAR(boosted.rgba[4], plain.rgba[4], 1e-5f) << "under the threshold";
    EXPECT_NEAR(boosted.rgba[8], 4.0f * 128.0f / 255.0f, 1e-3f);
    EXPECT_EQ(boosted.rgba[9], 0.0f);
    EXPECT_NEAR(boosted.rgba[11], 128.0f / 255.0f, 1e-5f);
    EXPECT_EQ(boosted.rgba[12], 0.0f);
    jitnodes::Image bytes;
    ASSERT_TRUE(on.readPixels(bytes));
    EXPECT_EQ(bytes.pixels[0], 0xFFFFFFFFu);
    EXPECT_EQ(bytes.pixels[1], 0xFF808080u);
    EXPECT_FLOAT_EQ(boost.factorAt(0.8f), 1.0f);
    EXPECT_FLOAT_EQ(boost.factorAt(0.9f), 2.0f);
    EXPECT_FLOAT_EQ(boost.factorAt(7.0f), 4.0f);
}

TEST(EffectNodes, theNewOnesAtZeroOrBypassedHandOnTheSamePicture) {
    const jitnodes::ImageHandle picture = handleOf(filled(8, 8, 0.5f, 2.0f, 0.1f));
    curvy::BloomNode bloom;
    curvy::FringeNode fringe;
    curvy::GrainNode grain;
    const std::vector<std::pair<jitnodes::ImageNode*, const char*>> all = {{&bloom, "intensity"}, {&fringe, "amount"}, {&grain, "amount"}};
    for (const auto& [node, strength] : all) {
        EXPECT_NE(node->apply(picture, {}), picture) << node->typeName();
        node->setBypassed(true);
        EXPECT_EQ(node->apply(picture, {}), picture) << node->typeName();
        node->setBypassed(false);
        node->setFloat(strength, 0.0f);
        EXPECT_EQ(node->apply(picture, {}), picture) << node->typeName();
    }
}

TEST(EffectNodes, theNewOnesWorkOnTinyPicturesAndTheSameOnAPool) {
    jitnodes::ThreadPool pool(4);
    curvy::BloomNode bloom;
    curvy::FringeNode fringe;
    for (const jitnodes::ImageNode* node : std::vector<const jitnodes::ImageNode*>{&bloom, &fringe}) {
        const FloatImage picture = lit(211, 133, 5.0f, 0.3f);
        EXPECT_EQ(through(*node, picture).rgba, through(*node, picture, &pool).rgba) << node->typeName();
        for (const auto& [width, height] : std::vector<std::pair<int, int>>{{1, 1}, {2, 1}, {1, 300}, {3, 5}}) {
            const FloatImage tiny = through(*node, filled(width, height, 2.0f, 2.0f, 2.0f));
            EXPECT_EQ(tiny.rgba.size(), std::size_t(width * height * 4)) << node->typeName();
            EXPECT_TRUE(std::isfinite(tiny.rgba[0]));
        }
    }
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

TEST_F(Effects, grainChangesFromFrameToFrameAndComesBack) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    const NodeRef grain = document_.addImageEffect(curvy::grainNodeType);
    document_.setGraphParam(grain, "response", 0.0f);
    document_.setGraphParam(grain, "size", 0.02f);
    curvy::CameraPicture picture;
    const auto rowAt = [&](int frame) {
        document_.setTime(double(frame) / document_.frameRate());
        const BLImage& image = picture.at(document_, camera, 100, 80);
        std::vector<std::uint32_t> row;
        for (int x = 0; x < 100; ++x) {
            row.push_back(pixel(image, x, 5));
        }
        return row;
    };
    const std::vector<std::uint32_t> first = rowAt(1), second = rowAt(2);
    EXPECT_NE(first, second);
    EXPECT_EQ(rowAt(1), first);
    document_.setNodeBypassed(grain, true);
    const std::vector<std::uint32_t> plain = rowAt(1);
    EXPECT_EQ(plain, rowAt(2));
}

TEST_F(Effects, theHighlightBoostReachesTheEffectsAndNotThePlainPicture) {
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    const NodeRef dark = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(dark, "exposure", -2.0f);
    curvy::CameraPicture picture;
    const std::uint32_t quarter = pixel(picture.at(document_, camera, 100, 80), 80, 10) & 0xFFu;
    document_.setGraphParam(render_, "highlightGain", 2.0f);
    EXPECT_GT(quarter, 100u);
    EXPECT_LT(quarter, 200u);
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80), 80, 10), 0xFFFFFFFFu) << "two stops up, two down";
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80, 0, false), 80, 10), 0xFFFFFFFFu);
    document_.setTime(0.0);
    document_.setGraphKey(render_, "highlightGain", 0.0f);
    document_.setTime(1.0);
    document_.setGraphKey(render_, "highlightGain", 2.0f);
    EXPECT_EQ(pixel(picture.at(document_, camera, 100, 80), 80, 10), 0xFFFFFFFFu);
    document_.setTime(0.0);
    EXPECT_NEAR(pixel(picture.at(document_, camera, 100, 80), 80, 10) & 0xFFu, quarter, 1.0) << "keyed";
}

TEST_F(Effects, aPngThroughTheChainIsDitheredLikeTheScreen) {
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(grade, "exposure", -0.77f);
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyEffectsPngTest";
    std::filesystem::create_directories(folder);
    const auto rendered = [&](const char* name) {
        const NodeRef output = document_.ensureOutputNode((folder / "f.$F4.png").u8string());
        curvy::RenderOverrides overrides;
        overrides.start = 1;
        overrides.end = 1;
        overrides.path = (folder / name).u8string();
        curvy::RenderJob job(document_, output.id, overrides);
        BLImage image;
        const std::vector<std::string> written = job.run(nullptr);
        EXPECT_EQ(image.read_from_file(written.at(0).c_str()), BL_SUCCESS);
        return image;
    };
    curvy::CameraPicture picture;
    const auto levels = [&](const BLImage& image) {
        std::vector<std::uint32_t> all;
        for (int y = 0; y < 20; ++y) {
            for (int x = 60; x < 100; ++x) {
                all.push_back(pixel(image, x, y) & 0xFFFFFFu);
            }
        }
        return all;
    };
    const std::vector<std::uint32_t> file = levels(rendered("dithered.png"));
    EXPECT_EQ(file, levels(picture.page(document_, 1.0)));
    EXPECT_NE(*std::min_element(file.begin(), file.end()), *std::max_element(file.begin(), file.end())) << "between two levels";
    document_.setNodeBypassed(grade, true);
    const std::vector<std::uint32_t> plain = levels(rendered("plain.png"));
    EXPECT_EQ(plain, std::vector<std::uint32_t>(plain.size(), 0xFFFFFFu));
    std::filesystem::remove_all(folder);
}

TEST_F(Effects, theProxyRendererKeepsTheHighlightBoost) {
    document_.setGraphParam(render_, "highlightGain", 1.5f);
    document_.setGraphParam(render_, "highlightThreshold", 0.5f);
    document_.setRendererProxy(true);
    document_.setRendererProxy(false);
    EXPECT_FLOAT_EQ(document_.node(NodeRef(document_.rendererNode())).getFloat("highlightGain"), 1.5f);
    EXPECT_FLOAT_EQ(document_.node(NodeRef(document_.rendererNode())).getFloat("highlightThreshold"), 0.5f);
}

TEST_F(Effects, theSummaryShowsStrengthsAndSmallNumbers) {
    const NodeRef grain = document_.addImageEffect(curvy::grainNodeType);
    EXPECT_EQ(curvy::effectSummary(net(), grain.id), "amount 0.20");
    document_.setGraphParam(grain, "size", 0.005f);
    EXPECT_NE(curvy::effectSummary(net(), grain.id).find("size 0.005"), std::string::npos) << curvy::effectSummary(net(), grain.id);
    const NodeRef bloom = document_.addImageEffect(curvy::bloomNodeType);
    EXPECT_EQ(curvy::effectSummary(net(), bloom.id), "intensity 1.00");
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

namespace {

    jitnodes::SceneLight lightAt(float x, float y, float r = 1.0f, float g = 1.0f, float b = 1.0f) {
        jitnodes::SceneLight light;
        light.name = "Light_1";
        light.label = "Light 1";
        light.x = x;
        light.y = y;
        light.r = r;
        light.g = g;
        light.b = b;
        return light;
    }

    jitnodes::ImageHandle withLights(FloatImage image, std::vector<jitnodes::SceneLight> lights) {
        return std::make_shared<const jitnodes::FloatImageResult>(jitnodes::RenderView(), std::move(image), std::move(lights));
    }

    FloatImage flared(const curvy::FlareNode& flare, const std::vector<jitnodes::SceneLight>& lights, jitnodes::ThreadPool* pool = nullptr, double time = 0.0) {
        FloatImage out;
        EXPECT_TRUE(flare.apply(withLights(filled(200, 100, 0.0f, 0.0f, 0.0f), lights), jitnodes::ImageCook{time, pool})->readFloatPixels(out));
        return out;
    }

    // A flare with one part switched on, or none.
    void only(curvy::FlareNode& flare, const std::string& part = std::string()) {
        for (const char* each : {"glow", "halo", "streaks", "anamorphic", "ghosts", "dust"}) {
            flare.setFloat(each, part == each ? 1.0f : 0.0f);
        }
    }

    float totalOf(const FloatImage& image) {
        float sum = 0.0f;
        for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
            sum += image.rgba[i] + image.rgba[i + 1] + image.rgba[i + 2];
        }
        return sum;
    }

}

TEST(FlareNode, atZeroOrWithNoLightsItHandsOnItsInput) {
    curvy::FlareNode flare;
    const jitnodes::ImageHandle dark = withLights(filled(8, 8, 0.5f, 0.5f, 0.5f), {}), bright = withLights(filled(8, 8, 0.5f, 0.5f, 0.5f), {lightAt(0.5f, 0.5f)});
    EXPECT_EQ(flare.apply(dark, jitnodes::ImageCook()), dark);
    EXPECT_NE(flare.apply(bright, jitnodes::ImageCook()), bright);
    flare.setString("light", "Another");
    EXPECT_EQ(flare.apply(bright, jitnodes::ImageCook()), bright);
    flare.setString("light", "Light 1");
    EXPECT_NE(flare.apply(bright, jitnodes::ImageCook()), bright) << "by its label";
    flare.setString("light", "Light_1");
    EXPECT_NE(flare.apply(bright, jitnodes::ImageCook()), bright) << "by its name";
    flare.setFloat("intensity", 0.0f);
    EXPECT_EQ(flare.apply(bright, jitnodes::ImageCook()), bright);
    flare.setFloat("intensity", 1.0f);
    only(flare);
    EXPECT_EQ(flare.apply(bright, jitnodes::ImageCook()), bright);
    jitnodes::SceneLight covered = lightAt(0.5f, 0.5f);
    covered.cover = 1.0f;
    only(flare, "glow");
    const jitnodes::ImageHandle hidden = withLights(filled(8, 8, 0.5f, 0.5f, 0.5f), {covered});
    EXPECT_EQ(flare.apply(hidden, jitnodes::ImageCook()), hidden);
}

TEST(FlareNode, theGlowIsTheLightTimesItsStopsAndWhatIsNotCovered) {
    curvy::FlareNode flare;
    only(flare, "glow");
    flare.setFloat("glowLevel", 1.0f);
    jitnodes::SceneLight light = lightAt(0.5025f, 0.505f, 1.0f, 0.5f, 0.25f);   // the middle of pixel (100, 50)
    expectColour(flared(flare, {light}), 1.0f, 0.5f, 0.25f, 100, 50);
    light.brightness = 2.0f;
    expectColour(flared(flare, {light}), 4.0f, 2.0f, 1.0f, 100, 50);
    light.cover = 0.75f;
    expectColour(flared(flare, {light}), 1.0f, 0.5f, 0.25f, 100, 50);
    const FloatImage two = flared(flare, {light, light});
    expectColour(two, 2.0f, 1.0f, 0.5f, 100, 50);
    EXPECT_FLOAT_EQ(at(two, 100 + 36, 50)[0], 0.0f) << "past glowSize, 0.35 of the height";
}

TEST(FlareNode, everyPartAddsLightOfItsOwn) {
    const std::vector<jitnodes::SceneLight> lights = {lightAt(0.3f, 0.4f)};
    for (const char* part : {"glow", "halo", "streaks", "anamorphic", "ghosts", "dust"}) {
        curvy::FlareNode flare;
        only(flare, part);
        EXPECT_GT(totalOf(flared(flare, lights)), 1.0f) << part;
    }
}

TEST(FlareNode, theStreaksAreTheCamerasBladesUnlessACountIsSet) {
    curvy::FlareNode flare;
    only(flare, "streaks");
    jitnodes::SceneLight light = lightAt(0.5025f, 0.505f);
    const auto streaksIn = [&] {
        const FloatImage image = flared(flare, {light});
        int count = 0;
        bool before = false;
        for (int step = 0; step <= 720; ++step) {
            const double angle = (double(step) + 0.5) * 3.14159265358979 / 360.0;
            const bool on = at(image, int(100.5 + 20.0 * std::sin(angle)), int(50.5 - 20.0 * std::cos(angle)))[0] > 0.04f;
            count += on && !before && step > 0 ? 1 : 0;
            before = on;
        }
        return count;
    };
    EXPECT_EQ(streaksIn(), 6);
    light.blades = 5;
    EXPECT_EQ(streaksIn(), 5);
    flare.setFloat("streakCount", 4.0f);
    EXPECT_EQ(streaksIn(), 4);
}

TEST(FlareNode, aLightOutsideThePictureGivesGhostsButNoGlow) {
    jitnodes::SceneLight light = lightAt(-0.05f, 0.5f);
    light.outside = 0.1f;
    curvy::FlareNode flare;
    only(flare, "glow");
    EXPECT_FLOAT_EQ(totalOf(flared(flare, {light})), 0.0f);
    only(flare, "ghosts");
    const float closer = totalOf(flared(flare, {light}));
    EXPECT_GT(closer, 1.0f);
    light.outside = 0.3f;   // the same place, so only the fading differs
    const float farther = totalOf(flared(flare, {light}));
    EXPECT_GT(farther, 0.0f);
    EXPECT_LT(farther, closer);
    light.outside = 1.0f;
    EXPECT_FLOAT_EQ(totalOf(flared(flare, {light})), 0.0f);
}

TEST(FlareNode, theSameFrameGivesTheSameFlareAndTheDustStaysPut) {
    jitnodes::ThreadPool pool(3);
    curvy::FlareNode flare;
    for (const char* part : {"glow", "halo", "streaks", "anamorphic", "ghosts", "dust"}) {
        flare.setFloat(part, 1.0f);
    }
    const std::vector<jitnodes::SceneLight> lights = {lightAt(0.3f, 0.4f)};
    const FloatImage first = flared(flare, lights);
    EXPECT_EQ(flared(flare, lights, &pool).rgba, first.rgba);
    EXPECT_EQ(flared(flare, lights, nullptr, 3.0).rgba, first.rgba) << "nothing in it changes with the time";
    flare.setFloat("seed", 4.0f);
    EXPECT_NE(flared(flare, lights).rgba, first.rgba);
}

TEST(FlareNode, itsLightShowsWhereThePictureIsSeeThrough) {
    curvy::FlareNode flare;
    only(flare, "glow");
    FloatImage out;
    ASSERT_TRUE(flare.apply(withLights(filled(100, 100, 0.0f, 0.0f, 0.0f, 0.0f), {lightAt(0.505f, 0.505f)}), jitnodes::ImageCook())->readFloatPixels(out));
    EXPECT_NEAR(at(out, 50, 50)[3], 0.6f, 0.01f);
    EXPECT_FLOAT_EQ(at(out, 0, 0)[3], 0.0f);
}

TEST_F(Effects, theLightsPassThroughOtherImageNodes) {
    curvy::Light light;
    light.x = 10.0;
    light.y = 10.0;
    document_.addLight(document_.addLayer(), light);
    const NodeRef camera = document_.addCamera(document_.activeArtboard());
    ASSERT_TRUE(camera.valid());
    const NodeRef grade = document_.addImageEffect(curvy::gradeNodeType);
    document_.setGraphParam(grade, "exposure", 1.0f);
    const jitnodes::ImageHandle render = document_.network().cookImage(document_.rendererNode()), graded = document_.network().cookImage(grade.id);
    ASSERT_NE(graded, render);
    ASSERT_EQ(render->lights().size(), 1u);
    ASSERT_EQ(graded->lights().size(), 1u);
    EXPECT_EQ(graded->lights()[0].label, "Light 1");
    EXPECT_EQ(graded->lights()[0].x, render->lights()[0].x);
}

TEST_F(Effects, aPresetSetsThePartsAsOneStepAndAnEditMakesItCustom) {
    const NodeRef flare = document_.addImageEffect(curvy::flareNodeType);
    const auto value = [&](const char* name) { return document_.node(flare).getFloat(name); };
    EXPECT_FLOAT_EQ(value("preset"), 1.0f);
    EXPECT_FLOAT_EQ(value("streaks"), 0.0f);
    const std::size_t steps = document_.undoStack().depth();
    document_.setGraphParam(flare, "preset", 2.0f);
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_FLOAT_EQ(value("preset"), 2.0f);
    EXPECT_FLOAT_EQ(value("streaks"), 1.0f);
    EXPECT_FLOAT_EQ(value("ghosts"), 0.0f);
    document_.setGraphParam(flare, "intensity", 2.0f);
    EXPECT_FLOAT_EQ(value("preset"), 2.0f) << "the strength is no part of it";
    document_.setGraphParam(flare, "streakLength", 1.0f);
    EXPECT_FLOAT_EQ(value("preset"), 0.0f);
    EXPECT_EQ(curvy::effectSummary(document_.network(), flare.id).rfind("Custom", 0), 0u) << curvy::effectSummary(document_.network(), flare.id);
    document_.undoStack().undo();
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_FLOAT_EQ(value("preset"), 1.0f);
    EXPECT_FLOAT_EQ(value("streaks"), 0.0f);
    EXPECT_FLOAT_EQ(value("ghosts"), 1.0f);
}

TEST_F(Effects, aFlareFollowsTheNameOfItsLight) {
    const NodeRef light = document_.addLight(document_.addLayer(), curvy::Light());
    const NodeRef flare = document_.addImageEffect(curvy::flareNodeType);
    document_.setGraphString(flare, "light", "Light 1");
    document_.renameObject(light, "Sun");
    EXPECT_EQ(document_.node(flare).getString("light"), "Sun");
    document_.undoStack().undo();
    EXPECT_EQ(document_.node(flare).getString("light"), "Light 1");
}
