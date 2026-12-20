#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/jit/kernel.h>
#include <jitnodes/graph/serializeValue.h>
#include <jitnodes/graph/subnet.h>
#include <json5/json5_input.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif

// Measures a document of many shapes in two layouts: "chain" (a shape in its layer; since DG-37 a shape object) and "container" (every
// shape inside a group of its own as well, built with addGroup). Disabled: run it by hand with
//   curvyTests.exe --gtest_also_run_disabled_tests --gtest_filter=ShapeObjectPerf.*
// It prints the numbers; it checks only that every stage worked.

namespace {

    using curvy::NodeRef;
    using Clock = std::chrono::steady_clock;

    double msSince(Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    double privateMegabytes() {
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
        return double(counters.PrivateUsage) / (1024.0 * 1024.0);
#else
        return 0.0;
#endif
    }

    // The bytes in use in the process's heaps (freed blocks not counted, unlike privateMegabytes). Walks every block: slow, but exact.
    double liveHeapKilobytes() {
        std::size_t total = 0;
#ifdef _WIN32
        HANDLE heaps[256];
        const DWORD count = GetProcessHeaps(256, heaps);
        for (DWORD i = 0; i < count && i < 256; ++i) {
            if (!HeapLock(heaps[i])) {
                continue;
            }
            PROCESS_HEAP_ENTRY entry{};
            while (HeapWalk(heaps[i], &entry)) {
                if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0) {
                    total += entry.cbData;
                }
            }
            HeapUnlock(heaps[i]);
        }
#endif
        return double(total) / 1024.0;
    }

    double median(std::vector<double> values) {
        if (values.empty()) {
            return 0.0;
        }
        std::sort(values.begin(), values.end());
        return values[values.size() / 2];
    }

    std::size_t countNodes(curvy::SketchDocument& document, const jitnodes::Network& network) {
        std::size_t count = 0;
        for (const jitnodes::NodeId id : network.nodeIds()) {
            ++count;
            if (const auto* subnet = dynamic_cast<const jitnodes::SubnetNode*>(&network.node(id))) {
                count += countNodes(document, subnet->network());
            }
        }
        return count;
    }

    struct Built {
        std::vector<NodeRef> locals;   // each shape's local transform
        double buildMs = 0.0;
    };

    // Ellipses, rectangles and 40-point open paths in turn, on a grid, in 10 layers; each shape is given its local transform.
    Built build(curvy::SketchDocument& document, std::size_t shapes, bool container) {
        Built built;
        const Clock::time_point start = Clock::now();
        std::vector<NodeRef> layers;
        for (int i = 0; i < 10; ++i) {
            layers.push_back(document.addLayer());
        }
        curvy::SketchDocument::PathLook look;
        look.hasFill = true;
        look.fill = newui::Color(0.8f, 0.2f, 0.2f, 1.0f);
        look.hasStroke = true;
        look.strokeWidth = 2.0f;
        double addMs = 0.0, localMs = 0.0;
        for (std::size_t i = 0; i < shapes; ++i) {
            const Clock::time_point addStart = Clock::now();
            const float x = float(i % 100) * 20.0f;
            const float y = float(i / 100) * 20.0f;
            const NodeRef layer = layers[i % layers.size()];
            const NodeRef parent = container ? document.addGroup(layer) : layer;
            NodeRef last;
            if (i % 3 == 0) {
                last = document.addShape(parent, "ellipse", {{"cx", x}, {"cy", y}, {"rx", 8.0f}, {"ry", 5.0f}}, look);
            } else if (i % 3 == 1) {
                last = document.addShape(parent, "rect", {{"x", x}, {"y", y}, {"width", 14.0f}, {"height", 9.0f}}, look);
            } else {
                std::vector<curvy::SketchDocument::PathPoint> points;
                for (int k = 0; k < 40; ++k) {
                    points.push_back({x + float(k) * 0.4f, y + 3.0f * float(std::sin(k * 0.3)), 1.0f});
                }
                curvy::SketchDocument::PathLook line = look;
                line.hasFill = false;
                last = document.addPath(parent, points, false, false, line);
            }
            addMs += msSince(addStart);
            const Clock::time_point localStart = Clock::now();
            built.locals.push_back(document.ensureLocalTransformLive(last));
            localMs += msSince(localStart);
            if (i % 500 == 499) {
                document.undoStack().clear();   // the build is not what is measured; 10k undo steps would be
                std::printf("[perf]     %s: %zu shapes built, %.0f ms (last 500: add %.0f ms, local transform %.0f ms)\n", container ? "container" : "chain",
                            i + 1, msSince(start), addMs, localMs);
                addMs = localMs = 0.0;
                std::fflush(stdout);
            }
        }
        document.undoStack().clear();
        built.buildMs = msSince(start);
        return built;
    }

    void measure(const char* layout, std::size_t shapes, bool container) {
        TestOwner owner;
        const double memoryBefore = privateMegabytes();
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Perf", 2000.0f, 2000.0f);
        const Built built = build(document, shapes, container);
        ASSERT_EQ(built.locals.size(), shapes);
        const std::size_t nodes = countNodes(document, document.network());

        Clock::time_point t = Clock::now();
        jitnodes::GeometryHandle art = document.artwork();
        const double firstCookMs = msSince(t);
        ASSERT_TRUE(art);
        const std::size_t primitives = art->primitives().size();

        t = Clock::now();
        art = document.artwork();
        const double steadyMs = msSince(t);

        // The interactive case: one shape's transform changes (a drag step), then the artwork is cooked again. Median of 20.
        std::vector<double> edits;
        for (int k = 0; k < 20; ++k) {
            const NodeRef xform = built.locals[(std::size_t(k) * 7919) % built.locals.size()];
            t = Clock::now();
            document.setGraphFloatLive(xform, "tx", float(k + 1));
            art = document.artwork();
            edits.push_back(msSince(t));
        }
        std::sort(edits.begin(), edits.end());

        // One undo step: snapshot, write, commit; then undo and cook.
        t = Clock::now();
        const jitnodes::GraphSnapshot before = document.snapshotGraph();
        const double snapshotMs = msSince(t);
        t = Clock::now();
        document.writeGraphFloat(built.locals.front(), "ty", 3.0f);
        document.commitGraphEdit(before, "Move");
        art = document.artwork();
        const double stepMs = msSince(t);
        t = Clock::now();
        document.undoStack().undo();
        art = document.artwork();
        const double undoMs = msSince(t);
        const double memoryAfter = privateMegabytes();

        const std::filesystem::path path = std::filesystem::temp_directory_path() / ("curvyPerf-" + std::string(layout) + "-" + std::to_string(shapes) + ".curvy");
        t = Clock::now();
        ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
        const double saveMs = msSince(t);
        const double fileMb = double(std::filesystem::file_size(path)) / (1024.0 * 1024.0);

        auto& loaded = *owner.make<curvy::SketchDocument>();
        t = Clock::now();
        ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
        const double loadMs = msSince(t);
        t = Clock::now();
        ASSERT_TRUE(loaded.artwork());
        const double loadedCookMs = msSince(t);
        EXPECT_EQ(loaded.artwork()->primitives().size(), primitives);
        if (std::getenv("CURVY_PERF_KEEP") == nullptr) {
            std::filesystem::remove(path);
        } else {
            std::printf("[perf]   kept %s\n", path.u8string().c_str());
        }

        std::printf("\n[perf] %-9s %6zu shapes: %7zu nodes, %zu prims\n", layout, shapes, nodes, primitives);
        std::printf("[perf]   build %.0f ms | first cook %.1f ms | steady cook %.2f ms | edit+cook median %.2f ms (max %.2f)\n", built.buildMs,
                    firstCookMs, steadyMs, edits[edits.size() / 2], edits.back());
        std::printf("[perf]   snapshot %.1f ms | edit step+cook %.1f ms | undo+cook %.1f ms | memory +%.0f MB\n", snapshotMs, stepMs, undoMs,
                    memoryAfter - memoryBefore);
        std::printf("[perf]   save %.0f ms (%.1f MB) | load %.0f ms | cook after load %.1f ms\n", saveMs, fileMb, loadMs, loadedCookMs);
        std::fflush(stdout);
    }

}

// CURVY_PERF_SHAPES: the sizes, comma separated (default "5000,10000").
TEST(ShapeObjectPerf, DISABLED_chainAndContainerLayouts) {
    std::vector<std::size_t> sizes;
    const char* wanted = std::getenv("CURVY_PERF_SHAPES");
    std::string text = wanted != nullptr ? wanted : "5000,10000";
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t comma = text.find(',', from);
        sizes.push_back(std::stoul(text.substr(from, comma - from)));
        from = comma == std::string::npos ? text.size() : comma + 1;
    }
    for (const std::size_t shapes : sizes) {
        measure("chain", shapes, false);
        measure("container", shapes, true);
    }
}

// What one network costs: 2000 of each, the private memory added divided by 2000.
TEST(ShapeObjectPerf, DISABLED_memoryOfOneNetwork) {
    const int count = 2000;
    const auto perEach = [count](double before) { return (privateMegabytes() - before) * 1024.0 / count; };
    {
        const double before = privateMegabytes();
        std::vector<std::unique_ptr<jitnodes::KernelCompiler>> compilers;
        for (int i = 0; i < count; ++i) {
            compilers.push_back(std::make_unique<jitnodes::KernelCompiler>());
        }
        std::printf("\n[perf] KernelCompiler: %.1f KB each (sizeof %zu)\n", perEach(before), sizeof(jitnodes::KernelCompiler));
    }
    {
        const double before = privateMegabytes();
        std::vector<std::unique_ptr<jitnodes::Network>> networks;
        for (int i = 0; i < count; ++i) {
            networks.push_back(std::make_unique<jitnodes::Network>(1));
        }
        std::printf("[perf] Network(1): %.1f KB each (sizeof %zu)\n", perEach(before), sizeof(jitnodes::Network));
    }
    TestOwner registers;
    registers.make<curvy::SketchDocument>();   // a document registers curvy's node types
    for (const char* type : {"transform", "merge", "ellipse", "curvyFill", "curvyStroke", "curvyObject"}) {
        jitnodes::Network network(1);
        const double before = privateMegabytes();
        try {
            for (int i = 0; i < count; ++i) {
                network.addNode(type);
            }
        } catch (const std::exception& error) {
            std::printf("[perf] node '%s': %s\n", type, error.what());
            continue;
        }
        std::printf("[perf] node '%s' in a plain network: %.1f KB each\n", type, perEach(before));
    }
    {
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Perf", 2000.0f, 2000.0f);
        const NodeRef layer = document.addLayer();
        document.undoStack().clear();
        const double before = privateMegabytes();
        jitnodes::GraphSnapshot snapshot = document.snapshotGraph();
        for (int i = 0; i < count; ++i) {
            document.addGroup(layer);
        }
        document.undoStack().clear();
        snapshot = jitnodes::GraphSnapshot();
        const double withSnapshots = perEach(before);
        const double base = privateMegabytes();
        snapshot = document.snapshotGraph();
        std::printf("[perf] one snapshot of 2000 groups: %.1f KB per group (the document keeps the last one); groups with undo cleared: %.1f KB each\n",
                    perEach(base), withSnapshots);
    }
    {
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Perf", 2000.0f, 2000.0f);
        const NodeRef layer = document.addLayer();
        document.undoStack().clear();
        double before = privateMegabytes();
        for (int i = 0; i < count; ++i) {
            document.addGroup(layer);
            if (i % 500 == 499) {
                document.undoStack().clear();
            }
        }
        document.undoStack().clear();
        std::printf("[perf] empty curvyObject (addGroup): %.1f KB each\n", perEach(before));
        before = privateMegabytes();
        ASSERT_TRUE(document.artwork() != nullptr || true);
        std::printf("[perf]   after cooking them: +%.1f KB each\n", perEach(before));
    }
}

// Where a group's memory goes, in live heap bytes: the node alone, then through the document with and without its undo steps.
TEST(ShapeObjectPerf, DISABLED_whereAGroupsMemoryGoes) {
    const int count = 2000;
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Perf", 2000.0f, 2000.0f);
    const NodeRef layer = document.addLayer();
    document.undoStack().clear();
    {
        jitnodes::Network network(1);
        const jitnodes::NodeId holder = network.addNode(curvy::objectNodeType, "Holder");
        auto& object = *curvy::objecttree::objectAt(network, holder);
        const double before = liveHeapKilobytes();
        for (int i = 0; i < count; ++i) {
            curvy::objecttree::addObject(object.network(), object.mergeId(), curvy::groupTag, "");
        }
        const double made = liveHeapKilobytes();
        network.cook(holder);
        std::printf("\n[perf] live: objecttree::addObject alone %.2f KB each; cooked +%.2f KB each\n", (made - before) / count,
                    (liveHeapKilobytes() - made) / count);
    }
    {
        std::printf("[perf] sizeof: Node %zu, SubnetNode %zu, ObjectNode %zu, Network %zu\n", sizeof(jitnodes::Node), sizeof(jitnodes::SubnetNode),
                    sizeof(curvy::ObjectNode), sizeof(jitnodes::Network));
        std::vector<std::unique_ptr<jitnodes::Node>> nodes;
        double start = liveHeapKilobytes();
        for (int i = 0; i < count; ++i) {
            nodes.push_back(std::make_unique<curvy::ObjectNode>());
        }
        const double objects = liveHeapKilobytes();
        std::vector<std::unique_ptr<jitnodes::Node>> clones;
        for (const auto& node : nodes) {
            clones.push_back(node->clone());
        }
        const double cloned = liveHeapKilobytes();
        std::printf("[perf] live: a free ObjectNode (with its merge) %.2f KB; its clone %.2f KB\n", (objects - start) / count, (cloned - objects) / count);
        clones.clear();
        nodes.clear();
        for (const char* type : {"merge", "transform", "ellipse", "curvyFill", "curvyStroke"}) {
            jitnodes::Network network(1);
            start = liveHeapKilobytes();
            for (int i = 0; i < count; ++i) {
                network.addNode(type);
            }
            std::printf("[perf] live: '%s' in a network %.2f KB\n", type, (liveHeapKilobytes() - start) / count);
        }
    }
    double before = liveHeapKilobytes();
    std::vector<double> stepMs;
    for (int i = 0; i < count; ++i) {
        const Clock::time_point t = Clock::now();
        document.addGroup(layer);
        stepMs.push_back(msSince(t));
    }
    const double withUndo = liveHeapKilobytes();
    std::printf("[perf] live: addGroup with its undo steps %.2f KB each (%zu steps); addGroup first 100 median %.3f ms, last 100 median %.3f ms\n",
                (withUndo - before) / count, document.undoStack().depth(),
                median(std::vector<double>(stepMs.begin(), stepMs.begin() + 100)), median(std::vector<double>(stepMs.end() - 100, stepMs.end())));
    {
        auto& holder = static_cast<curvy::ObjectNode&>(document.node(layer));
        Clock::time_point t = Clock::now();
        const jitnodes::GraphSnapshot snapshot = document.snapshotGraph();
        const double snapMs = msSince(t);
        t = Clock::now();
        curvy::objecttree::addObject(holder.network(), holder.mergeId(), curvy::groupTag, "");
        const double addMs = msSince(t);
        t = Clock::now();
        const jitnodes::GraphSnapshot after = jitnodes::snapshotNetwork(document.network(), &snapshot);
        const double afterMs = msSince(t);
        t = Clock::now();
        const bool same = jitnodes::sameGraph(snapshot, after);
        const double sameMs = msSince(t);
        t = Clock::now();
        document.commitGraphEdit(snapshot, "Add Group");
        const double commitMs = msSince(t);
        std::printf("[perf] one step at %d groups: snapshot %.3f ms | addObject %.3f ms | snapshot after %.3f ms | compare %.3f ms (%s) | commit %.3f ms\n",
                    count, snapMs, addMs, afterMs, sameMs, same ? "same" : "differ", commitMs);
    }
    document.undoStack().clear();
    const double cleared = liveHeapKilobytes();
    std::printf("[perf] live: after clearing undo %.2f KB each (the undo steps held %.2f KB each)\n", (cleared - before) / count, (withUndo - cleared) / count);
    ASSERT_TRUE(document.artwork() != nullptr || true);
    const double cooked = liveHeapKilobytes();
    std::printf("[perf] live: cooked +%.2f KB each\n", (cooked - cleared) / count);
    {
        const jitnodes::GraphSnapshot snapshot = document.snapshotGraph();
        std::printf("[perf] live: one snapshot of the document %.2f KB per group\n", (liveHeapKilobytes() - cooked) / count);
    }
    {
        const jitnodes::GraphSnapshot fresh = jitnodes::snapshotNetwork(document.network(), nullptr);
        std::printf("[perf] live: a snapshot sharing nothing (what the document keeps as the base of the next one) %.2f KB per group\n",
                    (liveHeapKilobytes() - cooked) / count);
    }
    const double privateBefore = privateMegabytes();
    std::printf("[perf] private memory now %.0f MB (live heap %.0f MB)\n", privateBefore, liveHeapKilobytes() / 1024.0);
}

// Freehand strokes as the Freehand tool makes them (addPath of fitted cubic controls, a stroke look), in 10 layers: "shape" puts each in its
// layer (a shape object, as addPath makes it), "container" each in a group of its own as well. CURVY_PERF_STROKES: the counts (default
// "1000,10000"). Memory is live heap (undo cleared); the edit moves one stroke (its local transform; its group's own transform in a container).
TEST(ShapeObjectPerf, DISABLED_freehandStrokes) {
    const char* wanted = std::getenv("CURVY_PERF_STROKES");
    std::string text = wanted != nullptr ? wanted : "1000,10000";
    std::vector<std::size_t> sizes;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t comma = text.find(',', from);
        sizes.push_back(std::stoul(text.substr(from, comma - from)));
        from = comma == std::string::npos ? text.size() : comma + 1;
    }
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    look.strokeWidth = 3.0f;
    for (const std::size_t strokes : sizes) {
        for (const char* layout : {"shape", "container"}) {
            const bool container = std::string(layout) == "container";
            TestOwner owner;
            auto& document = *owner.make<curvy::SketchDocument>();
            document.newBlank("Strokes", 4000.0f, 4000.0f);
            std::vector<NodeRef> layers;
            for (int i = 0; i < 10; ++i) {
                layers.push_back(document.addLayer());
            }
            document.undoStack().clear();
            const double before = liveHeapKilobytes();
            std::vector<NodeRef> movers;
            std::vector<double> addMs;
            const Clock::time_point start = Clock::now();
            for (std::size_t i = 0; i < strokes; ++i) {
                const float x = float(i % 100) * 40.0f;
                const float y = float(i / 100) * 4.0f;
                std::vector<curvy::SketchDocument::PathPoint> controls;   // 8 cubic segments, as a fitted drag of a second or so gives
                for (int k = 0; k < 25; ++k) {
                    controls.push_back({x + float(k) * 1.2f, y + 6.0f * float(std::sin(k * 0.4)), 1.0f});
                }
                const Clock::time_point t = Clock::now();
                const NodeRef parent = container ? document.addGroup(layers[i % layers.size()]) : layers[i % layers.size()];
                const NodeRef path = document.addPath(parent, controls, false, true, look, "Freehand Path");
                addMs.push_back(msSince(t));
                if (i % (strokes / 20) == 0) {
                    movers.push_back(container ? parent : document.ensureLocalTransformLive(path));
                }
                if (i % 500 == 499) {
                    document.undoStack().clear();
                }
            }
            const double buildMs = msSince(start);
            document.undoStack().clear();
            const double built = liveHeapKilobytes();
            Clock::time_point t = Clock::now();
            ASSERT_TRUE(document.artwork());
            const double firstCookMs = msSince(t);
            const double cooked = liveHeapKilobytes();
            std::vector<double> edits;
            for (std::size_t k = 0; k < movers.size(); ++k) {
                t = Clock::now();
                document.setGraphFloatLive(movers[k], "tx", float(k + 1));
                ASSERT_TRUE(document.artwork());
                edits.push_back(msSince(t));
            }
            t = Clock::now();
            const jitnodes::GraphSnapshot snapshot = document.snapshotGraph();
            document.writeGraphFloat(movers.front(), "ty", 5.0f);
            document.commitGraphEdit(snapshot, "Move");
            ASSERT_TRUE(document.artwork());
            const double stepMs = msSince(t);
            t = Clock::now();
            document.undoStack().undo();
            ASSERT_TRUE(document.artwork());
            const double undoMs = msSince(t);
            const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyPerf-strokes.curvy";
            t = Clock::now();
            ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
            const double saveMs = msSince(t);
            auto& loaded = *owner.make<curvy::SketchDocument>();
            t = Clock::now();
            ASSERT_TRUE(loaded.load(path.u8string())) << loaded.lastError();
            const double loadMs = msSince(t);
            std::filesystem::remove(path);
            std::printf("\n[perf] %s %zu strokes: %zu nodes; build %.0f ms (add median %.3f ms, last 100 median %.3f ms)\n", layout,
                        strokes, countNodes(document, document.network()), buildMs, median(addMs),
                        median(std::vector<double>(addMs.end() - std::min<std::size_t>(100, addMs.size()), addMs.end())));
            std::printf("[perf]   live %.2f KB per stroke, cooked +%.2f KB | first cook %.1f ms | edit+cook median %.2f ms | step+cook %.2f ms | undo+cook %.2f ms\n",
                        (built - before) / double(strokes), (cooked - built) / double(strokes), firstCookMs, median(edits), stepMs, undoMs);
            std::printf("[perf]   save %.0f ms | load %.0f ms\n", saveMs, loadMs);
            std::fflush(stdout);
        }
    }
}

// One edit in the container layout, taken apart: writing the value, the change event, and the cook, and how long each node on the dirty
// path cooked. CURVY_PERF_SHAPES as above (first size only, default 2000); 200 edits.
TEST(ShapeObjectPerf, DISABLED_whereAnEditsTimeGoes) {
    const char* wanted = std::getenv("CURVY_PERF_SHAPES");
    const std::size_t shapes = wanted != nullptr ? std::stoul(wanted) : 2000;
    for (const bool container : {false, true}) {
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Perf", 2000.0f, 2000.0f);
        const Built built = build(document, shapes, container);
        ASSERT_TRUE(document.artwork());
        std::vector<double> write, live, cook, rootPass;
        std::map<std::string, std::vector<double>> byType;
        for (int k = 0; k < 200; ++k) {
            const NodeRef xform = built.locals[(std::size_t(k) * 7919) % built.locals.size()];
            std::vector<std::pair<const jitnodes::Network*, std::uint32_t>> path;   // the networks from the edited node's up to the root
            for (std::uint32_t scope = xform.scope;;) {
                path.emplace_back(&document.networkOf(scope), scope);
                if (scope == 0) {
                    break;
                }
                scope = document.parentOfScope(scope).scope;
            }
            std::map<const jitnodes::Node*, std::size_t> cooksBefore;
            for (const auto& [net, scope] : path) {
                for (const jitnodes::NodeId id : net->nodeIds()) {
                    cooksBefore[&net->node(id)] = net->node(id).stats().cooks;
                }
            }
            Clock::time_point t = Clock::now();
            document.writeGraphFloat(xform, "ty", float(k + 1));
            write.push_back(msSince(t));
            t = Clock::now();
            document.setGraphFloatLive(xform, "tx", float(k + 1));
            live.push_back(msSince(t));
            t = Clock::now();
            ASSERT_TRUE(document.artwork());
            cook.push_back(msSince(t));
            rootPass.push_back(document.network().lastCookMillis());
            for (const auto& [node, cooks] : cooksBefore) {
                if (node->stats().cooks > cooks) {
                    byType[node->typeName()].push_back(node->stats().lastCookMs);
                }
            }
        }
        std::printf("\n[perf] %s %zu: write %.3f ms | write + change event %.3f ms | cook %.3f ms (root pass %.3f ms), medians of 200\n",
                    container ? "container" : "chain", shapes, median(write), median(live), median(cook), median(rootPass));
        for (const auto& [type, times] : byType) {
            std::printf("[perf]   %-12s last cook median %.3f ms\n", type.c_str(), median(times));
        }
        std::fflush(stdout);
    }
}

// CURVY_PERF_FILE: a document to load in a process of its own, so the memory is what the loaded, cooked document holds (no undo history).
TEST(ShapeObjectPerf, DISABLED_memoryOfALoadedDocument) {
    const char* path = std::getenv("CURVY_PERF_FILE");
    ASSERT_NE(path, nullptr) << "set CURVY_PERF_FILE";
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    const double before = privateMegabytes();
    ASSERT_TRUE(document.load(path)) << document.lastError();
    const double loaded = privateMegabytes();
    ASSERT_TRUE(document.artwork());
    const double cooked = privateMegabytes();
    std::printf("\n[perf] %s: %zu nodes; loaded +%.0f MB, cooked +%.0f MB more\n", path, countNodes(document, document.network()), loaded - before,
                cooked - loaded);
}

TEST(ShapeObjectPerf, DISABLED_theLargeSampleDocumentForComparison) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    const std::string path = (std::filesystem::path(__FILE__).parent_path() / "data" / "largeDocument.curvy").u8string();
    Clock::time_point t = Clock::now();
    ASSERT_TRUE(document.load(path)) << document.lastError();
    const double loadMs = msSince(t);
    t = Clock::now();
    ASSERT_TRUE(document.artwork());
    const double cookMs = msSince(t);
    std::printf("\n[perf] largeDocument.curvy: %zu nodes, load %.0f ms, first cook %.1f ms\n", countNodes(document, document.network()), loadMs, cookMs);
}

namespace {

    std::string fileText(const std::string& path) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    }

    // The text with every number outside a string turned into 0: the same structure for the parser, without the digits to convert.
    std::string numbersZeroed(const std::string& text, std::size_t& numbers, std::size_t& digits) {
        std::string out;
        out.reserve(text.size());
        bool inString = false;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (inString) {
                out += c;
                if (c == '\\' && i + 1 < text.size()) {
                    out += text[++i];
                } else if (c == '"') {
                    inString = false;
                }
                continue;
            }
            if (c == '"') {
                inString = true;
                out += c;
                continue;
            }
            const bool starts = std::isdigit(static_cast<unsigned char>(c)) || ((c == '-' || c == '.') && i + 1 < text.size() &&
                                                                               std::isdigit(static_cast<unsigned char>(text[i + 1])));
            const bool inName = !out.empty() && (std::isalnum(static_cast<unsigned char>(out.back())) || out.back() == '_');
            if (starts && !inName) {
                std::size_t end = i;
                while (end < text.size() && (std::isdigit(static_cast<unsigned char>(text[end])) || std::strchr("+-.eE", text[end]) != nullptr)) {
                    ++end;
                }
                ++numbers;
                digits += end - i;
                out += '0';
                i = end - 1;
                continue;
            }
            out += c;
        }
        return out;
    }

    double parseMs(const std::string& text) {
        std::vector<double> times;
        for (int run = 0; run < 3; ++run) {
            json5::document doc;
            const Clock::time_point t = Clock::now();
            EXPECT_FALSE(json5::from_string(text, doc));
            times.push_back(msSince(t));
        }
        return median(times);
    }

    // DG-43: the load of a file split into reading the bytes, json5 parsing (and how much of that the numbers take), building the document
    // from the parsed value (load minus reading and parsing), and the first cook.
    void profileLoad(const std::string& label, const std::string& path) {
        Clock::time_point t = Clock::now();
        const std::string text = fileText(path);
        const double readMs = msSince(t);
        std::size_t numbers = 0, digits = 0;
        const std::string zeroed = numbersZeroed(text, numbers, digits);
        const double parse = parseMs(text);
        const double parseZeroed = parseMs(zeroed);
        std::vector<double> loads, cooks;
        for (int run = 0; run < 3; ++run) {
            TestOwner owner;
            auto& document = *owner.make<curvy::SketchDocument>();
            t = Clock::now();
            ASSERT_TRUE(document.load(path)) << document.lastError();
            loads.push_back(msSince(t));
            t = Clock::now();
            ASSERT_TRUE(document.artwork());
            cooks.push_back(msSince(t));
        }
        const double load = median(loads);
        const double build = load - readMs - parse;
        std::printf("\n[perf] %s: %.1f MB, %zu numbers (%.1f MB of digits)\n", label.c_str(), double(text.size()) / 1048576.0, numbers,
                    double(digits) / 1048576.0);
        std::printf("[perf]   load %.0f ms = read %.0f + json5 parse %.0f (numbers %.0f of it) + build nodes %.0f | first cook %.0f ms\n", load, readMs,
                    parse, parse - parseZeroed, build, median(cooks));
        std::printf("[perf]   of load + cook: parse %.0f%% (numbers %.0f%%), build %.0f%%, cook %.0f%%\n", 100.0 * parse / (load + median(cooks)),
                    100.0 * (parse - parseZeroed) / (load + median(cooks)), 100.0 * build / (load + median(cooks)),
                    100.0 * median(cooks) / (load + median(cooks)));
        std::fflush(stdout);
    }

    // `strokes` freehand strokes in 10 layers, each in a group of its own when `grouped` (DG-42), saved to `path`.
    void saveStrokes(const std::filesystem::path& path, std::size_t strokes, bool grouped) {
        curvy::SketchDocument::PathLook look;
        look.hasFill = false;
        look.hasStroke = true;
        look.strokeWidth = 3.0f;
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Strokes", 4000.0f, 4000.0f);
        std::vector<NodeRef> layers;
        for (int i = 0; i < 10; ++i) {
            layers.push_back(document.addLayer());
        }
        for (std::size_t i = 0; i < strokes; ++i) {
            const float x = float(i % 100) * 40.0f;
            const float y = float(i / 100) * 4.0f;
            std::vector<curvy::SketchDocument::PathPoint> controls;
            for (int k = 0; k < 25; ++k) {
                controls.push_back({x + float(k) * 1.2f, y + 6.0f * float(std::sin(k * 0.4)), 1.0f});
            }
            const NodeRef parent = grouped ? document.addGroup(layers[i % layers.size()]) : layers[i % layers.size()];
            document.addPath(parent, controls, false, true, look, "Freehand Path");
            if (i % 500 == 499) {
                document.undoStack().clear();
            }
        }
        ASSERT_TRUE(document.save(path.u8string())) << document.lastError();
    }
}

// DG-42: the load of 10k strokes with and without a group each, split into the graph's own load (jitnodes::loadNetworkValue into a bare
// network) and the rest of SketchDocument::load.
TEST(ShapeObjectPerf, DISABLED_whereAGroupedLoadsTimeGoes) {
    TestOwner registers;
    registers.make<curvy::SketchDocument>();
    for (const bool grouped : {false, true}) {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / (grouped ? "curvyPerf-loadGrouped.curvy" : "curvyPerf-loadStrokes.curvy");
        if (!std::filesystem::exists(path)) {
            saveStrokes(path, 10000, grouped);
        }
        const std::string text = fileText(path.u8string());
        json5::document parsed;
        ASSERT_FALSE(json5::from_string(text, parsed));
        const json5::value root = parsed;
        json5::value graph;
        ASSERT_TRUE(json5::object_view(root).find("graph") != json5::object_view(root).end());
        graph = json5::object_view(root)["graph"];
        std::vector<double> graphMs;
        for (int run = 0; run < 3; ++run) {
            jitnodes::Network network(1);
            const Clock::time_point t = Clock::now();
            jitnodes::loadNetworkValue(network, graph);
            graphMs.push_back(msSince(t));
        }
        std::vector<double> loadMs;
        for (int run = 0; run < 3; ++run) {
            TestOwner owner;
            auto& document = *owner.make<curvy::SketchDocument>();
            const Clock::time_point t = Clock::now();
            ASSERT_TRUE(document.load(path.u8string())) << document.lastError();
            loadMs.push_back(msSince(t));
        }
        std::printf("\n[perf] %s: loadNetworkValue alone %.0f ms | SketchDocument::load %.0f ms\n", grouped ? "grouped" : "strokes", median(graphMs),
                    median(loadMs));
        std::fflush(stdout);
    }
}

// DG-42: how adding and loading n subnets in one network scales with n: plain jitnodes subnets ("subnet0", empty), and curvy groups
// (objecttree::addObject, a merge inside), each time per subnet.
TEST(ShapeObjectPerf, DISABLED_howSubnetsScale) {
    TestOwner registers;
    registers.make<curvy::SketchDocument>();
    // 0 subnet0 alone, 1 subnet0 wired into the holder's merge, 2 curvyObject alone, 3 curvyObject wired, 4 objecttree::addObject (a group)
    const char* kinds[] = {"subnet0", "subnet0 wired", "curvyObject", "curvyObject wired", "group"};
    for (int kind = 0; kind < 5; ++kind) {
        for (const std::size_t n : {1000u, 2000u, 4000u, 8000u}) {
            jitnodes::Network root(1);
            const jitnodes::NodeId holder = root.addNode(curvy::objectNodeType, "Holder");
            auto& object = *curvy::objecttree::objectAt(root, holder);
            jitnodes::Network& inner = object.network();
            Clock::time_point t = Clock::now();
            for (std::size_t i = 0; i < n; ++i) {
                const std::string name = "n" + std::to_string(i);
                if (kind == 4) {
                    curvy::objecttree::addObject(inner, object.mergeId(), curvy::groupTag, name);
                    continue;
                }
                const jitnodes::NodeId id = inner.addNode(kind < 2 ? "subnet0" : curvy::objectNodeType, name);
                if (kind == 1 || kind == 3) {
                    inner.connect(id, object.mergeId(), int(inner.node(object.mergeId()).inputCount()));
                }
            }
            const double addUs = msSince(t) * 1000.0 / double(n);
            const std::string text = jitnodes::saveNetwork(root, true, true);
            jitnodes::Network loaded(1);
            t = Clock::now();
            jitnodes::loadNetwork(loaded, text);
            const double loadUs = msSince(t) * 1000.0 / double(n);
            std::printf("[perf] %-18s x %zu: add %.1f us each | loadNetwork %.1f us each (two passes)\n", kinds[kind], n, addUs, loadUs);
            std::fflush(stdout);
        }
    }
}

// DG-42: what one "Add Group" undo step holds when its layer already has n groups (live heap of 100 steps, divided by 100).
TEST(ShapeObjectPerf, DISABLED_anAddGroupStepAsTheLayerGrows) {
    for (const int n : {250, 1000, 4000}) {
        TestOwner owner;
        auto& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("Perf", 2000.0f, 2000.0f);
        const NodeRef layer = document.addLayer();
        for (int i = 0; i < n; ++i) {
            document.addGroup(layer);
            if (i % 500 == 499) {
                document.undoStack().clear();
            }
        }
        document.undoStack().clear();
        for (int i = 0; i < 100; ++i) {
            document.addGroup(layer);
        }
        const double withSteps = liveHeapKilobytes();
        document.undoStack().clear();
        const double cleared = liveHeapKilobytes();
        std::printf("[perf] layer of %d groups: an Add Group step holds %.2f KB\n", n, (withSteps - cleared) / 100.0);
        std::fflush(stdout);
    }
}

TEST(ShapeObjectPerf, DISABLED_whereALoadsTimeGoes) {
    profileLoad("largeDocument.curvy", (std::filesystem::path(__FILE__).parent_path() / "data" / "largeDocument.curvy").u8string());

    for (const bool grouped : {false, true}) {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / (grouped ? "curvyPerf-loadGrouped.curvy" : "curvyPerf-loadStrokes.curvy");
        saveStrokes(path, 10000, grouped);
        profileLoad(grouped ? "10k freehand strokes, each in a group" : "10k freehand strokes", path.u8string());
        if (std::getenv("CURVY_PERF_KEEP") != nullptr) {
            std::printf("[perf] kept %s\n", path.u8string().c_str());
        } else {
            std::filesystem::remove(path);
        }
    }
}
