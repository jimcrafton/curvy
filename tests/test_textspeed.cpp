#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/textnode.h"
#include "curvy/io/drawingimport.h"
#include "curvy/io/pdf/pdfformat.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

// Measures a text-heavy PDF in the editor (docs/text-plan.md, "Speed"). Disabled: run it by hand, a process for each file and mode, so that
// the font caches start empty:
//   set CURVY_SPEED_PDF=<file>, CURVY_SPEED_TEXT=live or outlines, and optionally CURVY_SPEED_PAGES=1-10
//   curvyTests.exe --gtest_also_run_disabled_tests --gtest_filter=TextSpeed.*
// CURVY_SPEED_REPEAT=<n> imports n times more, for a profile with enough samples in it; CURVY_SPEED_EDITS=<n> is how often each edit is made;
// CURVY_SPEED_STOP=import stops after the first page, =edits before the save; CURVY_SPEED_PNG=<file> saves the first page as the canvas drew it.
// It prints the numbers and checks only that every stage worked.

namespace {

    using curvy::NodeRef;
    using curvy::SketchDocument;
    using Clock = std::chrono::steady_clock;

    double msSince(Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    double timed(const std::function<void()>& work) {
        const Clock::time_point start = Clock::now();
        work();
        return msSince(start);
    }

    double median(std::vector<double> values) {
        std::sort(values.begin(), values.end());
        return values.empty() ? 0.0 : values[values.size() / 2];
    }

    struct Memory {
        double now = 0.0, peak = 0.0;
    };

    Memory megabytes() {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
        return {double(counters.PrivateUsage) / 1048576.0, double(counters.PeakPagefileUsage) / 1048576.0};
    }

    struct Counts {
        std::size_t nodes = 0, objects = 0, texts = 0;
    };

    void countNodes(const jitnodes::Network& network, Counts& counts) {
        for (const jitnodes::NodeId id : network.nodeIds()) {
            const jitnodes::Node& node = network.node(id);
            ++counts.nodes;
            counts.objects += node.typeName() == curvy::objectNodeType ? 1 : 0;
            counts.texts += node.typeName() == curvy::textNodeType ? 1 : 0;
            if (const jitnodes::Network* child = node.childNetwork()) {
                countNodes(*child, counts);
            }
        }
    }

    std::string setting(const char* name, const std::string& fallback = std::string()) {
        const char* value = std::getenv(name);
        return value != nullptr ? value : fallback;
    }

    class TextSpeed : public curvytest::WorkspaceTest {
    protected:
        double draw() {
            return timed([&] {
                BLContext ctx(picture_);
                window().canvas().paint(ctx);
                ctx.end();
            });
        }

        // The edit with everything that listens to it, then the canvas.
        void edit(const char* name, const std::function<void(int)>& work) {
            std::vector<double> changes, draws;
            for (int i = 0; i < edits_; ++i) {
                changes.push_back(timed([&] { work(i); }));
                draws.push_back(draw());
            }
            std::printf("[speed]   %-10s edit %8.1f ms | redraw %8.1f ms (medians of %d; the first edit %.1f ms)\n", name, median(changes), median(draws), edits_,
                        changes.empty() ? 0.0 : changes.front());
            std::fflush(stdout);
        }

        BLImage picture_{1600, 1200, BL_FORMAT_PRGB32};
        int edits_ = std::atoi(setting("CURVY_SPEED_EDITS", "3").c_str());
    };

}

TEST_F(TextSpeed, DISABLED_aPdfOfTextInTheEditor) {
    const std::string file = setting("CURVY_SPEED_PDF"), mode = setting("CURVY_SPEED_TEXT", "live");
    if (file.empty()) {
        GTEST_SKIP() << "set CURVY_SPEED_PDF";
    }
    std::ifstream in(std::filesystem::u8path(file), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ASSERT_FALSE(bytes.empty()) << file;
    curvy::PdfFormat pdf;
    curvy::FormatOptions options;
    options.set("text", mode);
    if (const std::string pages = setting("CURVY_SPEED_PAGES"); !pages.empty()) {
        const int last = std::atoi(pages.substr(pages.find('-') + 1).c_str());
        std::vector<int> list;
        for (int page = std::atoi(pages.c_str()); page <= last; ++page) {
            list.push_back(page);
        }
        options.set("pages", list);
    }
    curvy::TaskProgress progress;
    window().newDocument("Speed", 600.0f, 800.0f);
    frame_.rootView().updateLayout();
    window().canvas().setBounds(newui::Rect(0.0f, 0.0f, 1600.0f, 1200.0f));

    const Memory before = megabytes();
    std::size_t pages = 0;
    const double parseMs = timed([&] { pages = pdf.pageCount(bytes, progress); });

    TestOwner owner;
    SketchDocument& scratch = *owner.make<SketchDocument>();
    const std::size_t shapedBefore = curvy::textfonts::shapedCount();
    curvy::IoResult result;
    const double readMs = timed([&] { result = pdf.read(bytes, scratch, options, progress); });
    ASSERT_TRUE(result.ok) << result.problem;
    const std::size_t shapedReading = curvy::textfonts::shapedCount() - shapedBefore;

    SketchDocument& document = window().document();
    const double adoptMs = timed([&] { document.adoptImport(scratch, "speed"); });
    jitnodes::GeometryHandle art;
    window().canvas().zoomToFit();
    const double cookMs = timed([&] { art = window().canvas().artwork(); });
    ASSERT_NE(art, nullptr);
    const std::size_t shapedCooking = curvy::textfonts::shapedCount() - shapedBefore - shapedReading;
    const double firstDrawMs = draw();
    const std::size_t unseen = document.unseenTexts();
    const Memory onePage = megabytes();
    if (const std::string png = setting("CURVY_SPEED_PNG"); !png.empty()) {
        picture_.write_to_file(png.c_str());
    }
    const double sameDrawMs = draw();
    std::vector<double> pans;
    for (int i = 0; i < 9; ++i) {
        window().canvas().panBy(7.0f, 3.0f);
        pans.push_back(draw());
    }
    std::vector<double> jumps;
    for (int i = 0; i < 5; ++i) {   // past the margin drawn around the view
        window().canvas().panBy(i % 2 == 0 ? 1200.0f : -1200.0f, 0.0f);
        jumps.push_back(draw());
    }
    window().canvas().zoomToFitAll();
    const double allPagesMs = draw();
    window().canvas().zoomToFit();
    draw();
    const Memory after = megabytes();
    if (setting("CURVY_SPEED_STOP") == "import") {
        std::printf("\n[speed] read %.0f ms | adopt + changed %.0f ms | first cook %.0f ms | first draw %.0f ms\n", readMs, adoptMs, cookMs, firstDrawMs);
        return;
    }

    std::printf("\n[speed] with the first page seen: %zu texts not yet, memory +%.0f MB", unseen, onePage.now - before.now);
    art = document.artwork();
    Counts counts;
    countNodes(document.network(), counts);
    const std::vector<NodeRef> texts = document.texts();
    std::printf("\n[speed] %s, text=%s, %zu pages, %zu warnings\n", std::filesystem::u8path(file).filename().u8string().c_str(), mode.c_str(), pages,
                result.warnings.size());
    for (const std::string& warning : result.warnings) {
        std::printf("[speed]   warning: %s\n", warning.c_str());
    }
    std::printf("[speed]   nodes %zu | objects %zu | texts %zu | shapes drawn %zu | primitives %zu | points %zu\n", counts.nodes, counts.objects,
                counts.texts, art->shapes().size(), art->primitiveCount(), art->pointCount());
    std::printf("[speed]   parse %.0f ms | read %.0f ms (parse again, content, layout, nodes; %zu lines shaped) | adopt + changed %.0f ms | first cook %.0f ms"
                " (%zu lines shaped, %zu outlines read)\n",
                parseMs, readMs, shapedReading, adoptMs, cookMs, shapedCooking, curvy::textfonts::outlinedCount());
    std::printf("[speed]   first draw %.0f ms | the same again %.1f ms | panned %.1f ms | panned a page %.1f ms | every page %.0f ms | total to the first"
                " page %.0f ms\n", firstDrawMs, sameDrawMs, median(pans), median(jumps), allPagesMs, readMs + adoptMs + cookMs + firstDrawMs);
    std::printf("[speed]   memory +%.0f MB, peak +%.0f MB\n", after.now - before.now, after.peak - before.now);
    std::size_t glyphs = 0;
    const curvy::textfonts::CacheUse use = curvy::textfonts::cacheUse();
    for (const NodeRef& text : texts) {
        glyphs += curvy::textLayoutOf(document.node(document.textNodeOf(text))).glyphs.size();
    }
    std::printf("[speed]   glyphs %zu | kept: %zu lines and %zu outlines, %.1f of %.0f MB\n", glyphs, use.lines, use.outlines, double(use.bytes) / 1048576.0,
                double(use.limit) / 1048576.0);
    std::fflush(stdout);

    // Any shape of the drawing will do where there is no text.
    const std::vector<jitnodes::ShapeRange> shapes = art->shapes();
    if (shapes.empty()) {
        return;   // a scan: the images are left out
    }
    const NodeRef shape = texts.empty() ? document.nodeForShapeKey(std::string(shapes[shapes.size() / 2].key)) : document.textNodeOf(texts[texts.size() / 2]);
    const NodeRef item = document.itemOf(shape);
    ASSERT_TRUE(item.valid());
    edit("move", [&](int i) { document.transformItems({item}, jitnodes::Matrix2D::translation(double(i + 1), 0.0), "Move"); });
    edit("colour", [&](int i) {
        document.setShapesColor({shape}, SketchDocument::LookKind::Fill, newui::Color(float(i + 1) * 0.1f, 0.0f, 0.0f, 1.0f));
    });
    if (!texts.empty()) {
        edit("retype", [&](int i) { document.setGraphString(shape, "text", "Retyped " + std::to_string(i)); });
    }

    if (setting("CURVY_SPEED_STOP") == "edits") {
        return;
    }

    const std::filesystem::path saved = std::filesystem::temp_directory_path() / ("curvySpeed-" + mode + ".curvy");
    const double saveMs = timed([&] { ASSERT_TRUE(document.save(saved.u8string())) << document.lastError(); });
    SketchDocument& loaded = *owner.make<SketchDocument>();
    const double loadMs = timed([&] { ASSERT_TRUE(loaded.load(saved.u8string())) << loaded.lastError(); });
    std::printf("[speed]   save %.0f ms, %.1f MB | load %.0f ms\n", saveMs, double(std::filesystem::file_size(saved)) / 1048576.0, loadMs);
    std::filesystem::remove(saved);

    // Place is the import that can be undone.
    std::string items;
    ASSERT_TRUE(pdf.read(bytes, scratch, options, progress).ok);   // adoptImport took the first one's graph
    const double copyMs = timed([&] { items = scratch.copyItems(scratch.itemsOf(curvy::kNoNode)); });
    SketchDocument& open = *owner.make<SketchDocument>();
    open.newBlank("Open", 600.0f, 800.0f);
    const double pasteMs = timed([&] { open.pasteItems(items, curvy::kNoNode, 0.0f, 0.0f, "Place"); });
    const double undoMs = timed([&] { open.undoStack().undo(); });
    std::printf("[speed]   place: copy %.0f ms, paste %.0f ms | undo %.0f ms\n", copyMs, pasteMs, undoMs);

    for (int i = std::atoi(setting("CURVY_SPEED_REPEAT", "0").c_str()); i > 0; --i) {
        SketchDocument& again = *owner.make<SketchDocument>();
        const double ms = timed([&] { result = pdf.read(bytes, again, options, progress); });
        const double cook = timed([&] { again.artwork(); });
        const double freed = timed([&] { again.newBlank("", 10.0f, 10.0f); });
        std::printf("[speed]   again: read %.0f ms, cook %.0f ms, free %.0f ms, memory +%.0f MB\n", ms, cook, freed, megabytes().now - before.now);
    }
    std::fflush(stdout);
}
