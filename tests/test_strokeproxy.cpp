#include "curvy/document/strokeproxy.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace {

    std::uint32_t pixelAt(const BLImage& image, int x, int y) {
        BLImageData data;
        const_cast<BLImage&>(image).get_data(&data);
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride)[x];
    }

    BLImage paintedLine(const std::vector<float>& scales) {
        BLImage image(100, 60, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        curvy::strokeproxy::paint(ctx, {BLPoint(10, 30.5), BLPoint(50, 30.5), BLPoint(90, 30.5)}, scales, 20.0);   // the middle of pixel row 30
        ctx.end();
        return image;
    }

}

TEST(StrokeProxy, aBandAsWideAsTheBrushWithTheRawPathRunningDownTheMiddle) {
    const BLImage image = paintedLine({});
    const std::uint32_t centre = pixelAt(image, 50, 30);
    EXPECT_GT((centre >> 16) & 0xFF, 0xC0u) << "the path is a red line";
    EXPECT_LT((centre >> 8) & 0xFF, 0x60u);
    EXPECT_NE(0u, pixelAt(image, 50, 24) >> 24) << "inside the band (6 pixels off, half the width is 10)";
    EXPECT_NE(0u, pixelAt(image, 50, 21) >> 24);
    EXPECT_EQ(0u, pixelAt(image, 50, 16) >> 24) << "outside it";
    EXPECT_EQ(0u, pixelAt(image, 50, 44) >> 24);
}

TEST(StrokeProxy, thePressureNarrowsAndWidensTheBand) {
    const BLImage light = paintedLine({0.4f, 0.4f, 0.4f});
    EXPECT_NE(0u, pixelAt(light, 50, 27) >> 24) << "a light touch: half the width is 4";
    EXPECT_EQ(0u, pixelAt(light, 50, 22) >> 24);
    const BLImage swell = paintedLine({0.4f, 0.4f, 1.0f});   // each piece is as wide as the mean of its two ends: 8, then 14
    EXPECT_EQ(0u, pixelAt(swell, 20, 25) >> 24) << "thin at the start (half the width is 4)";
    EXPECT_NE(0u, pixelAt(swell, 80, 25) >> 24) << "wider at the end (half the width is 7)";
    EXPECT_EQ(0u, pixelAt(swell, 80, 21) >> 24);
}

TEST(StrokeProxy, theNibBandIsItsMeanDiameter) {
    EXPECT_DOUBLE_EQ(8.0, curvy::strokeproxy::nibBandWidth(8.0, 100.0));
    EXPECT_DOUBLE_EQ(5.0, curvy::strokeproxy::nibBandWidth(8.0, 25.0));
}

TEST(StrokeProxy, fewerThanTwoPointsPaintNothing) {
    BLImage image(20, 20, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    ctx.clear_all();
    curvy::strokeproxy::paint(ctx, {BLPoint(5, 5)}, {}, 10.0);
    ctx.end();
    EXPECT_EQ(0u, pixelAt(image, 5, 5) >> 24);
}
