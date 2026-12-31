#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/pathediting.h"
#include "curvy/document/picture.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/io/pdf/pdfformat.h"
#include "liveheap.h"
#include "rendererpair.h"
#include "testowner.h"
#include "testsupport.h"

#include <blend2d/blend2d.h>
#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>

#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <string>
#include <vector>

#include <psapi.h>
#pragma comment(lib, "psapi.lib")

// Measures a large drawing in the editor (docs/images-symbols-undo-plan.md, DG-57). Disabled, run by hand:
//   curvyTests.exe --gtest_also_run_disabled_tests --gtest_filter=*DocumentSize*:*PathSize*
// CURVY_SIZE_SCALE=<0..1> makes a smaller one. It prints the numbers and checks only that every stage worked.

namespace {

    using curvy::NodeRef;
    using curvy::SketchDocument;
    using Clock = std::chrono::steady_clock;

    constexpr double kMegabyte = 1048576.0;

    double timed(const std::function<void()>& work) {
        const Clock::time_point start = Clock::now();
        work();
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    double median(std::vector<double> values) {
        std::sort(values.begin(), values.end());
        return values.empty() ? 0.0 : values[values.size() / 2];
    }

    double privateMegabytes() {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
        return double(counters.PrivateUsage) / kMegabyte;
    }

    int scaled(int count) {
        const char* scale = std::getenv("CURVY_SIZE_SCALE");
        return (std::max)(1, int(count * (scale != nullptr ? std::atof(scale) : 1.0)));
    }

    // Noise, which does not compress: about 0.8 MB.
    std::string noisePng(std::uint32_t seed) {
        BLImage image(512, 512, BL_FORMAT_PRGB32);
        BLImageData data;
        image.make_mutable(&data);
        for (int y = 0; y < 512; ++y) {
            auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(data.pixel_data) + y * data.stride);
            for (int x = 0; x < 512; ++x) {
                seed = seed * 1664525u + 1013904223u;
                row[x] = 0xFF000000u | (seed >> 8);
            }
        }
        return curvy::encodePng(image);
    }

    newui::Color colourOf(int i) { return newui::Color(float(i % 10) * 0.1f, float(i % 7) * 0.14f, float(i % 3) * 0.4f, 1.0f); }

    // 20 layers of 10 groups with the circles and rectangles, a layer of pictures, and a layer of instances. One symbol in five moves.
    void build(SketchDocument& document, int objects, int pictures, int symbols, int instances) {
        document.newBlank("Large", 2000.0f, 2000.0f);
        const auto place = [](int i) { return BLPoint(20.0 + double(i % 100) * 19.6, 20.0 + double(i / 100 % 100) * 19.6); };
        NodeRef group, layer;
        const int perGroup = (std::max)(1, objects / 200);
        for (int i = 0; i < objects; ++i) {
            if (i % (perGroup * 10) == 0) {
                layer = document.addLayer();
            }
            if (i % perGroup == 0) {
                group = document.addGroup(layer);
            }
            const BLPoint at = place(i);
            document.addCircle(group, float(at.x), float(at.y), 8.0f, colourOf(i));
            if (i % 500 == 499) {
                document.undoStack().clear();
            }
        }
        const NodeRef photos = document.addLayer();
        for (int i = 0; i < pictures; ++i) {
            const BLPoint at = place(i * 37);
            document.addImage(photos, curvy::pictures::add(noisePng(std::uint32_t(i) + 1), "photo " + std::to_string(i) + ".png"), BLRect(at.x, at.y, 60.0, 60.0));
        }
        const NodeRef stage = document.addLayer();
        for (int s = 0; s < symbols; ++s) {
            std::vector<NodeRef> parts;
            for (int part = 0; part < 6; ++part) {
                parts.push_back(document.addCircle(stage, float(part) * 6.0f, 0.0f, 5.0f, colourOf(s + part)));
            }
            const NodeRef first = document.makeSymbol(parts, "Symbol " + std::to_string(s + 1));
            const NodeRef symbol = document.definitionOf(first);
            if (s % 5 == 0) {
                const NodeRef dot = document.itemsOf(symbol).at(0);
                document.node(dot).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
                document.networkOf(dot.scope).markDirty(dot.id);
            }
            for (int i = 1; i < instances / symbols; ++i) {
                const BLPoint at = place(s * 211 + i * 53);
                document.addInstance(symbol, stage, float(at.x), float(at.y));
            }
            document.undoStack().clear();
        }
        document.undoStack().clear();
    }

    class DocumentSize : public curvytest::WorkspaceTest {
    protected:
        double draw() {
            return timed([&] {
                BLContext ctx(picture_);
                window().canvas().paint(ctx);
                ctx.end();
            });
        }

        // The edit with everything that listens to it, then the canvas; what its undo steps hold.
        void edits(const char* name, int count, const std::function<void(int)>& work) {
            SketchDocument& document = window().document();
            document.undoStack().clear();
            std::vector<double> changes, cooks, draws, whole;
            for (int i = 0; i < count; ++i) {
                changes.push_back(timed([&] { work(i); }));
                cooks.push_back(timed([&] { window().canvas().artwork(); }));
                draws.push_back(draw());
                whole.push_back(changes.back() + cooks.back() + draws.back());
            }
            const double figure = double(document.undoStack().memoryBytes()) / count;
            const double heap = double(liveHeapBytes());
            const std::size_t steps = document.undoStack().undoCount();
            document.undoStack().clear();
            const double held = (heap - double(liveHeapBytes())) / count;
            std::printf("[size]   %-24s %7.1f ms (first %7.1f, worst %7.1f): edit %7.1f, cook %7.1f, draw %7.1f | undo %8.1f KB a step in the heap, %8.1f by its own figure, %zu steps\n",
                        name, median(whole), whole.front(), *std::max_element(whole.begin(), whole.end()), median(changes), median(cooks), median(draws), held / 1024.0, figure / 1024.0, steps);
            std::fflush(stdout);
        }

        BLImage picture_{1600, 1200, BL_FORMAT_PRGB32};
        newui::PenState pen_;
    };

    class PathSize : public DocumentSize, public ::testing::WithParamInterface<int> {};

    struct Folder {
        Folder() : path(std::filesystem::temp_directory_path() / ("curvySize-" + std::to_string(::GetCurrentProcessId()))) { std::filesystem::create_directories(path); }
        ~Folder() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
        std::filesystem::path path;
    };

}

TEST_F(DocumentSize, DISABLED_aLargeDrawingInTheEditor) {
    const int objects = scaled(10000), pictures = scaled(200), symbols = scaled(50), instances = scaled(2000);
    const Folder folder;
    const std::string package = (folder.path / "package.curvy").u8string(), loose = (folder.path / "loose.curvy").u8string();
    TestOwner owner;
    {
        SketchDocument& made = *owner.make<SketchDocument>();
        const double buildMs = timed([&] { build(made, objects, pictures, symbols, instances); });
        std::printf("\n[size] %d objects, %d pictures, %d symbols, %d instances (built in %.0f ms)\n", objects, pictures, symbols, instances, buildMs);
        std::fflush(stdout);
        const double first = timed([&] { ASSERT_TRUE(made.save(package)) << made.lastError(); });
        const double again = timed([&] { ASSERT_TRUE(made.save(package)) << made.lastError(); });
        const double packed = double(std::filesystem::file_size(std::filesystem::u8path(package))) / kMegabyte;
        made.setPictureStorage(SketchDocument::PictureStorage::Folder);
        const double folderFirst = timed([&] { ASSERT_TRUE(made.save(loose)) << made.lastError(); });
        const double folderAgain = timed([&] { ASSERT_TRUE(made.save(loose)) << made.lastError(); });
        std::printf("[size]   save as a package %.0f ms, again %.0f ms, %.1f MB | with a folder %.0f ms, again %.0f ms, %.1f MB of drawing\n", first, again, packed,
                    folderFirst, folderAgain, double(std::filesystem::file_size(std::filesystem::u8path(loose))) / kMegabyte);
        std::fflush(stdout);
        made.newBlank("", 10.0f, 10.0f);
    }

    window().newDocument("Size", 2000.0f, 2000.0f);
    frame_.rootView().updateLayout();
    window().canvas().setBounds(newui::Rect(0.0f, 0.0f, 1600.0f, 1200.0f));
    window().canvas().zoomToFit();
    draw();
    SketchDocument& document = window().document();
    const double before = privateMegabytes();
    const double loadMs = timed([&] { ASSERT_TRUE(document.load(package)) << document.lastError(); });
    window().canvas().zoomToFit();
    const double cookMs = timed([&] { window().canvas().artwork(); });
    const double firstDraw = draw();
    std::printf("[size]   load %.0f ms, first cook %.0f ms, first draw %.0f ms: first page %.0f ms, then a redraw %.1f ms\n", loadMs, cookMs, firstDraw,
                loadMs + cookMs + firstDraw, draw());
    std::printf("[size]   memory +%.0f MB, of it %.0f MB decoded pictures\n", privateMegabytes() - before, double(curvy::pictures::decodedBytes()) / kMegabyte);
    std::fflush(stdout);

    std::vector<NodeRef> all, photos = document.images(), uses;
    for (const NodeRef& layer : document.childrenOf()) {
        for (const NodeRef& group : document.childrenOf(layer)) {
            for (const NodeRef& item : document.itemsOf(group)) {
                all.push_back(item);
            }
        }
    }
    for (const NodeRef& symbol : document.symbols()) {
        for (const NodeRef& instance : document.instancesOf(symbol)) {
            uses.push_back(instance);
        }
    }
    ASSERT_FALSE(all.empty());
    ASSERT_FALSE(photos.empty());
    ASSERT_FALSE(uses.empty());
    const auto move = [&](const std::vector<NodeRef>& of) {
        return [&document, &of](int i) { document.transformItems({document.itemOf(of[std::size_t(i) * 37 % of.size()])}, jitnodes::Matrix2D::translation(1.0, 0.0), "Move"); };
    };
    edits("move a shape", 200, move(all));
    edits("colour a shape", 200, [&](int i) {
        document.setShapesColor({all[std::size_t(i) * 37 % all.size()]}, SketchDocument::LookKind::Fill, newui::Color(float(i % 9) * 0.11f, 0.3f, 0.0f, 1.0f));
    });
    edits("move a picture", 200, move(photos));
    edits("move an instance", 200, move(uses));
    const NodeRef inside = document.itemsOf(document.symbols().front()).at(1);
    edits("colour inside a symbol", 50, [&](int i) {
        document.setShapesColor({inside}, SketchDocument::LookKind::Fill, newui::Color(float(i % 9) * 0.11f, 0.3f, 0.0f, 1.0f));
    });
    edits("add a shape", 50, [&](int i) { document.addCircle(document.childrenOf().front(), float(i) * 5.0f, 5.0f, 4.0f, colourOf(i)); });
    std::vector<double> frames;
    for (int frame = 1; frame <= 48; ++frame) {
        frames.push_back(timed([&] { document.setTime(double(frame) / document.frameRate()); }) + draw());
    }
    std::printf("[size]   playing %.1f ms a frame, worst %.1f\n", median(frames), *std::max_element(frames.begin(), frames.end()));
    std::fflush(stdout);
}

TEST_P(PathSize, DISABLED_aPointOfABigPath) {
    const int points = GetParam();
    window().newDocument("Path", 2000.0f, 1000.0f);
    frame_.rootView().updateLayout();
    window().canvas().setBounds(newui::Rect(0.0f, 0.0f, 1600.0f, 1200.0f));
    window().canvas().zoomToFit();
    window().settings().snap.enabled = false;
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer();
    std::vector<SketchDocument::PathPoint> wave;
    for (int i = 0; i < points; ++i) {
        wave.push_back({float(2000.0 * i / points), 500.0f + 300.0f * float(std::sin(i * 40.0 / points))});
    }
    SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    const NodeRef path = curvy::storedPathOf(document, document.addPath(layer, wave, false, false, look, "wave"));
    window().graph().selectionModel().set(path);
    window().runCommand("tool.directSelect");
    draw();
    std::printf("[size] a path of %d points\n", points);
    std::vector<double> moves;
    const auto at = [&](double x, double y) {
        const BLPoint p = window().canvas().toView(BLPoint(x, y));
        return newui::Point(float(p.x), float(p.y));
    };
    const std::size_t chosen = std::size_t(points) / 2;
    edits("drag a point", 20, [&](int i) {
        const SketchDocument::PathPoint from = document.pathPoints(path).at(chosen);
        const double dy = i % 2 == 0 ? 60.0 : -60.0;
        window().pressed(pen_, at(from.x, from.y), newui::mbmLeftButton, 0);
        for (int step = 1; step <= 5; ++step) {
            moves.push_back(timed([&] { window().canvas().onMouseMove(window().canvas(), at(from.x, from.y + dy * step / 5.0), newui::mbmLeftButton, 0); }) + draw());
        }
        window().canvas().onMouseUp(window().canvas(), at(from.x, from.y + dy), newui::mbmLeftButton, 0);
    });
    std::printf("[size]   each move of the pointer %.1f ms with its redraw, worst %.1f\n", median(moves), *std::max_element(moves.begin(), moves.end()));
    std::fflush(stdout);
}

// A window for each: a second document in one would ask about saving the first.
INSTANTIATE_TEST_SUITE_P(Points, PathSize, ::testing::Values(3000, 30000, 300000));

#ifdef NEWUI_BLEND2D_FLOAT

TEST(ManyShapes, lookTheSameInTheFloatRenderer) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    build(document, 1600, 3, 5, 100);
    const std::vector<NodeRef> groups = document.childrenOf(document.childrenOf().at(2));
    document.setGraphParam(groups.at(1), "opacity", 0.4f);
    document.setGraphParam(groups.at(2), "blend", 1.0f);
    ASSERT_GT(curvy::ArtworkPainter::contextFor(*document.artwork()).thread_count, 0u);
    const rendererpair::Difference d = rendererpair::difference(document);
    EXPECT_EQ(d.inside, 0u) << "the worst is " << d.worst << " levels off";
    EXPECT_LT(d.mean, 0.5);
}

// The table under EX-34 in docs/image-effects-plan.md: a frame of each document from both renderers, as a render to disk gets it, and with the
// step to linear light. Run by hand; CURVY_SPEED_PDF is a PDF whose first page is timed too.
TEST(RendererSpeed, DISABLED_bothWays) {
    const auto measure = [](const std::string& name, SketchDocument& document) {
        document.network().node(document.rendererNode()).setFloat("outputScale", 2.0f);
        document.artwork();
        double draw[2] = {0.0, 0.0}, linear[2] = {0.0, 0.0};
        int width = 0, height = 0;
        for (const curvy::RenderPixels pixels : {curvy::RenderPixels::Bits8, curvy::RenderPixels::Float}) {
            std::vector<double> draws, linears;
            for (int i = 0; i < 9; ++i) {
                jitnodes::ImageHandle picture;
                draws.push_back(timed([&] { picture = rendererpair::drawn(document, pixels); }));
                jitnodes::FloatImage light;
                linears.push_back(timed([&] { dynamic_cast<const curvy::BlendRenderResult&>(*picture).readLinearPixels(light, document.network().pool()); }));
                width = light.width;
                height = light.height;
            }
            const int at = pixels == curvy::RenderPixels::Float ? 1 : 0;
            draw[at] = median(draws);
            linear[at] = median(linears);
        }
        std::printf("[speed] | %s | %d x %d | %zu | %u | %.1f | %.1f | %.2fx | %.1f | %.1f |\n", name.c_str(), width, height, document.artwork()->shapes().size(),
                    curvy::ArtworkPainter::contextFor(*document.artwork(), true).thread_count, draw[0], draw[1], draw[1] / draw[0], linear[0], linear[1]);
        std::fflush(stdout);
    };
    TestOwner owner;
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path();
    for (const char* name : {"tests/data/largeDocument.curvy", "Resources/samples/perf2.curvy", "Resources/samples/randomjunk.curvy"}) {
        SketchDocument& document = *owner.make<SketchDocument>();
        ASSERT_TRUE(document.load((root / name).u8string())) << document.lastError();
        measure(std::filesystem::path(name).filename().u8string(), document);
    }
    SketchDocument& large = *owner.make<SketchDocument>();
    build(large, scaled(10000), scaled(200), scaled(50), scaled(2000));
    measure("DG-57's large document", large);
    if (const char* file = std::getenv("CURVY_SPEED_PDF")) {
        std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        curvy::FormatOptions options;
        options.set("pages", std::vector<int>{1});
        curvy::TaskProgress progress;
        SketchDocument& page = *owner.make<SketchDocument>();
        const curvy::IoResult result = curvy::PdfFormat().read(data, page, options, progress);
        ASSERT_TRUE(result.ok) << result.problem;
        measure("PDF, first page", page);
    }
}

#endif

TEST(ManyShapes, areDrawnTheSameOnSeveralThreads) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    build(document, 1600, 3, 2, 40);
    const std::vector<NodeRef> layers = document.childrenOf();
    const std::vector<NodeRef> groups = document.childrenOf(layers.at(2));
    document.setGraphParam(groups.at(1), "opacity", 0.4f);
    document.setGraphParam(groups.at(2), "blend", 1.0f);
    document.setGraphParam(document.itemsOf(groups.at(3)).at(0), "opacity", 0.5f);
    document.setGraphParam(layers.at(4), "opacity", 0.7f);
    const jitnodes::GeometryHandle art = document.artwork();
    ASSERT_GT(art->primitiveCount(), 1000u);
    ASSERT_GT(curvy::ArtworkPainter::contextFor(*art).thread_count, 0u);
    const curvy::ArtworkPainter::EffectMap effects = curvy::ArtworkPainter::effectsOf(document.network());
    EXPECT_EQ(4u, effects.size());
    BLFormat format = BL_FORMAT_PRGB32;
    const auto painted = [&](const BLContextCreateInfo& how, bool whole) {
        BLImage image(1000, 1000, format);
        BLContext ctx(image, how);
        ctx.clear_all();
        const BLRect page(0.0, 0.0, 2000.0, 2000.0);
        if (whole) {
            curvy::ArtworkPainter::paint(ctx, *art, page, 0.0, 0.0, 0.5, effects);
        } else {
            curvy::ArtworkPainter::paint(ctx, *art, page, 0.0, 0.0, 0.5, &document.network(), {});
        }
        ctx.end();
        return image;
    };
    const BLImage plain = painted(BLContextCreateInfo{}, true);
    EXPECT_TRUE(plain.equals(painted(curvy::ArtworkPainter::contextFor(*art), true)));
    EXPECT_TRUE(plain.equals(painted(curvy::ArtworkPainter::contextFor(*art), false))) << "the effects of the shapes shown alone";
#ifdef NEWUI_BLEND2D_FLOAT
    format = BL_FORMAT_PRGB128F;
    const BLImage floats = painted(BLContextCreateInfo{}, true);
    EXPECT_TRUE(floats.equals(painted(curvy::ArtworkPainter::contextFor(*art, true), true))) << "float pixels";
#endif
    document.setGraphParam(groups.at(1), "opacity", 1.0f);
    EXPECT_EQ(3u, curvy::ArtworkPainter::effectsOf(document.network()).size());
}
