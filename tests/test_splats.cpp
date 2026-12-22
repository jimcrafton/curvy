#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/geo/raster.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// Splats: geometry set up by a jitnodes `render` node drawn as soft sprites by the artwork painter (docs/splats.md), and the two jitnodes
// example graphs ported to Resources/samples.

namespace {

    // One red sprite of radius 10 at (x, y) on the page, set up by a render node (additive unless `additive` is false).
    jitnodes::GeometryHandle sprite(jitnodes::Network& net, float x, float y, bool withRenderNode = true, bool additive = true) {
        const jitnodes::NodeId gen = net.addNode("generate");
        net.node(gen).setFloat("count", 1.0f);
        net.node(gen).setFloat("width", 0.0f);
        net.node(gen).setFloat("height", 0.0f);
        const jitnodes::NodeId look = net.addNode("wrangle");
        net.node(look).setString("code", "x = " + std::to_string(x) + "; y = " + std::to_string(y) +
                                             "; radius = 10; alpha = 1; softness = 0; Cd.x = 1; Cd.y = 0; Cd.z = 0;");
        net.connect(gen, look);
        if (!withRenderNode) {
            return net.cook(look);
        }
        const jitnodes::NodeId render = net.addNode("render");
        net.node(render).setFloat("exposure", 20.0f);
        net.node(render).setFloat("gamma", 1.0f);
        net.node(render).setFloat("additive", additive ? 1.0f : 0.0f);
        net.connect(look, render);
        return net.cook(render);
    }

    // A 100 x 50 page filled with `page`, the geometry painted over it at one pixel per point.
    BLImage painted(const jitnodes::Geometry& geometry, std::uint32_t page) {
        BLImage image(100, 50, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(page));
        curvy::ArtworkPainter::paint(ctx, geometry, BLRect(0.0, 0.0, 100.0, 50.0), 0.0, 0.0, 1.0, curvy::ArtworkPainter::EffectMap());
        ctx.end();
        return image;
    }

    std::uint32_t pixel(const BLImage& image, int x, int y) {
        BLImageData data;
        image.get_data(&data);
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + intptr_t(y) * data.stride)[x];
    }

    std::uint32_t red(std::uint32_t argb) { return (argb >> 16) & 255u; }
    std::uint32_t blue(std::uint32_t argb) { return argb & 255u; }

    std::filesystem::path sourceDir() { return std::filesystem::path(__FILE__).parent_path().parent_path(); }

    std::string readText(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    // Ports a jitnodes example graph: a page the size of its render node's picture in the render's background colour, one layer with one
    // group holding a copy of the graph, and after its display node a wrangle that maps the render's view window onto the page (y down, the
    // sprites' radius scaled with it).
    void portGraph(curvy::SketchDocument& document, const std::filesystem::path& graph, const std::string& name) {
        jitnodes::Network source(1);
        jitnodes::loadNetwork(source, readText(graph));
        const jitnodes::GeometryHandle cooked = source.cookDisplay();
        ASSERT_TRUE(jitnodes::hasRenderSettings(*cooked)) << graph.u8string() << " does not end in a render node";
        const jitnodes::RenderSettings window = jitnodes::renderSettingsFromDetails(*cooked);
        document.newBlank(name, float(window.width), float(window.height), 72.0f, curvy::ColorSpace::RGB,
                          newui::Color(window.background[0], window.background[1], window.background[2], 1.0f));
        const curvy::NodeRef layer = document.addLayer(name);
        const curvy::NodeRef group = document.addGroup(layer, name);
        jitnodes::Network& inner = document.networkOf(document.scopeOfSubnet(group));

        std::vector<jitnodes::NodeClip> clips;
        std::size_t displayIndex = 0;
        for (const jitnodes::NodeId id : source.nodeIds()) {
            if (id == source.displayNode()) {
                displayIndex = clips.size();
            }
            clips.push_back(jitnodes::copyNode(source, id));
        }
        const std::vector<jitnodes::NodeId> pasted = jitnodes::pasteNodes(inner, clips);
        const float k = float(window.width) / (window.maxX - window.minX);
        const jitnodes::NodeId fit = inner.addNode("wrangle", "fitToPage");
        inner.node(fit).setString("code", "x = (x - " + std::to_string(window.minX) + ") * " + std::to_string(k) + "; y = (" + std::to_string(window.maxY) +
                                              " - y) * " + std::to_string(k) + "; radius = radius * " + std::to_string(k) + ";");
        inner.connect(pasted[displayIndex], fit);
        inner.connect(fit, dynamic_cast<curvy::ObjectNode&>(document.node(group)).mergeId(), 0);
    }

    struct Sample {
        const char* graph;
        const char* file;
        int width;
        int height;
    };
    const Sample samples[] = {{"nebula.json", "nebula.curvy", 1400, 700}, {"dnaWave.json", "dnaWave.curvy", 1400, 778}};

}

TEST(Splats, aRenderNodesPointsAreDrawnAsSpritesWhereTheyLieOnThePage) {
    jitnodes::Network net(1);
    const BLImage image = painted(*sprite(net, 50.0f, 10.0f), 0xFF000000u);
    EXPECT_GT(red(pixel(image, 50, 10)), 240u) << "the sprite";
    EXPECT_LT(red(pixel(image, 50, 40)), 4u) << "y grows downward on the page";
    EXPECT_LT(red(pixel(image, 2, 2)), 4u);
}

TEST(Splats, pointsWithARadiusButNoRenderNodeAreNotDrawn) {
    jitnodes::Network net(1);
    const BLImage image = painted(*sprite(net, 50.0f, 25.0f, false), 0xFF000000u);
    EXPECT_EQ(pixel(image, 50, 25), 0xFF000000u);
}

TEST(Splats, additiveSpritesAddToThePageAndOthersCoverIt) {
    jitnodes::Network add(1);
    const std::uint32_t added = pixel(painted(*sprite(add, 50.0f, 25.0f), 0xFF0000FFu), 50, 25);
    EXPECT_GT(red(added), 240u);
    EXPECT_GT(blue(added), 240u) << "the blue page shows through an additive sprite";

    jitnodes::Network over(1);
    const std::uint32_t covered = pixel(painted(*sprite(over, 50.0f, 25.0f, true, false), 0xFF0000FFu), 50, 25);
    EXPECT_GT(red(covered), 240u);
    EXPECT_LT(blue(covered), 4u) << "an opaque sprite composited over covers the page";
}

TEST(Splats, theSamplesPortedFromJitnodesLoadAndDrawTheirSprites) {
    for (const Sample& sample : samples) {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        const std::filesystem::path file = sourceDir() / "Resources" / "samples" / sample.file;
        ASSERT_TRUE(document.load(file.u8string())) << sample.file << ": " << document.lastError();
        EXPECT_EQ(int(document.pageWidth()), sample.width);
        EXPECT_EQ(int(document.pageHeight()), sample.height);
        EXPECT_FALSE(curvy::readCurvyFileInfo(file.u8string())->snapshot.is_empty()) << sample.file << " carries its thumbnail";

        const BLImage snapshot = curvy::renderPageSnapshot(document, 128);
        BLImageData data;
        snapshot.get_data(&data);
        std::size_t bright = 0;
        for (int y = 0; y < snapshot.height(); ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + intptr_t(y) * data.stride);
            for (int x = 0; x < snapshot.width(); ++x) {
                const std::uint32_t argb = row[x];
                if (((argb >> 16) & 255u) + ((argb >> 8) & 255u) + (argb & 255u) > 150u) {
                    ++bright;
                }
            }
        }
        const std::size_t total = std::size_t(snapshot.width()) * std::size_t(snapshot.height());
        EXPECT_GT(bright, total / 50) << sample.file << ": the sprites light up part of the page";
        EXPECT_LT(bright, total) << sample.file << ": not all of it";
    }
}

// What drawing a sample costs: the first cook of its graph, then a redraw of the cooked sprites at the page's size (what a pan or zoom pays).
TEST(Splats, DISABLED_howLongASampleTakesToDraw) {
    for (const Sample& sample : samples) {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        ASSERT_TRUE(document.load((sourceDir() / "Resources" / "samples" / sample.file).u8string())) << document.lastError();
        const auto start = std::chrono::steady_clock::now();
        curvy::renderPageSnapshot(document, sample.width);
        const auto cooked = std::chrono::steady_clock::now();
        curvy::renderPageSnapshot(document, sample.width);
        const auto redrawn = std::chrono::steady_clock::now();
        const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
        std::printf("[perf] %s: cook and draw %.0f ms | redraw at %d px %.0f ms\n", sample.file, ms(start, cooked), sample.width, ms(cooked, redrawn));

        jitnodes::Network source;
        jitnodes::loadNetwork(source, readText(sourceDir() / "3rdparty" / "jitnodes" / "examples" / "graphs" / sample.graph));
        const jitnodes::GeometryHandle geometry = source.cookDisplay();
        const auto drawStart = std::chrono::steady_clock::now();
        jitnodes::renderSplats(*geometry, jitnodes::renderSettingsFromDetails(*geometry), source.pool());
        std::printf("[perf]   jitnodes itself: %zu points, renderSplats %.0f ms on %zu threads\n", geometry->pointCount(),
                    ms(drawStart, std::chrono::steady_clock::now()), source.pool()->concurrency());
    }
}

// Writes the ported samples into Resources/samples from 3rdparty/jitnodes/examples/graphs, with their thumbnails. Run it by hand after the
// graphs change: --gtest_also_run_disabled_tests --gtest_filter=Splats.DISABLED_writeThePortedSamples
TEST(Splats, DISABLED_writeThePortedSamples) {
    for (const Sample& sample : samples) {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        portGraph(document, sourceDir() / "3rdparty" / "jitnodes" / "examples" / "graphs" / sample.graph,
                  std::filesystem::path(sample.file).stem().u8string());
        document.setSnapshot(curvy::encodePng(curvy::renderPageSnapshot(document)));
        const std::filesystem::path file = sourceDir() / "Resources" / "samples" / sample.file;
        ASSERT_TRUE(document.save(file.u8string())) << document.lastError();
        std::filesystem::remove(std::filesystem::path(file.u8string() + ".bak"));
    }
}
