// What undo steps hold in memory, and the budget (docs/images-symbols-undo-plan.md, DG-52).
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/picture.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/scripting/scriptmodule.h"
#include "liveheap.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::SketchDocument;

namespace {

    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);

    // A document with one layer.
    struct Drawing {
        Drawing() {
            document.newBlank("Undo", 2000.0f, 2000.0f);
            layer = document.addLayer();
        }
        void addGroups(int count) {
            for (int i = 0; i < count; ++i) {
                document.addGroup(layer);
                if (i % 500 == 499) {
                    document.undoStack().clear();
                }
            }
            document.undoStack().clear();
        }
        std::vector<NodeRef> addCircles(int count) {
            std::vector<NodeRef> circles;
            for (int i = 0; i < count; ++i) {
                circles.push_back(document.addCircle(layer, float(i % 40) * 40.0f, float(i / 40) * 40.0f, 15.0f, kRed));
            }
            document.undoStack().clear();
            return circles;
        }
        NodeRef addWave(int points) {
            std::vector<SketchDocument::PathPoint> wave;
            for (int i = 0; i < points; ++i) {
                wave.push_back({float(i) * 0.05f, 500.0f + 100.0f * float(std::sin(i * 0.01))});
            }
            SketchDocument::PathLook look;
            const NodeRef path = document.addPath(layer, wave, false, false, look, "wave");
            document.undoStack().clear();
            return path;
        }
        void move(const NodeRef& item) {
            document.transformItems({item}, jitnodes::Matrix2D::translation(1.0, 0.0), "Move");
        }

        TestOwner owner;
        SketchDocument& document = *owner.make<SketchDocument>();
        NodeRef layer;
    };

    constexpr int kSteps = 100;

    // The live heap that kSteps steps of `edit` hold and clearing the undo stack frees, per step.
    double heapPerStep(SketchDocument& document, const std::function<void(int)>& edit) {
        edit(0);   // the first may add a transform node or a buffer of its own
        edit(1);
        document.undoStack().clear();
        for (int i = 0; i < kSteps; ++i) {
            edit(i);
        }
        const double with = double(liveHeapBytes());
        document.undoStack().clear();
        return (with - double(liveHeapBytes())) / kSteps;
    }

    std::string graphText(const SketchDocument& document) {
        return jitnodes::saveNetwork(document.network(), false, true);
    }

    void report(const char* what, double heap) {
        std::printf("[undo] %-44s %8.0f bytes a step\n", what, heap);
        std::fflush(stdout);
    }

}

TEST(UndoMemory, addGroupCostsAboutTheSameWhateverTheNumberOfGroups) {
    std::vector<double> costs;
    for (const int count : {250, 1000, 4000}) {
        Drawing drawing;
        drawing.addGroups(count);
        costs.push_back(heapPerStep(drawing.document, [&](int) { drawing.document.addGroup(drawing.layer); }));
    }
    EXPECT_LT(costs[2], 2.0 * costs[0]) << costs[0] << ", " << costs[1] << ", " << costs[2];
    EXPECT_LT(costs[1], 2.0 * costs[0]);
}

TEST(UndoMemory, aSymbolCostsWhatChangedWhateverTheNumberOfItsInstances) {
    std::vector<double> edits;
    for (const int count : {1, 400}) {
        Drawing drawing;
        SketchDocument& document = drawing.document;
        const NodeRef star = document.makeSymbol(drawing.addCircles(200), "Star");
        const NodeRef symbol = document.definitionOf(star);
        for (int i = 1; i < count; ++i) {
            document.addInstance(symbol, drawing.layer, float(i), 0.0f);
        }
        document.artwork();
        document.undoStack().clear();
        // A step on an instance shares the definition.
        const jitnodes::GraphSnapshot before = document.snapshotGraph();
        drawing.move(star);
        const jitnodes::GraphSnapshot after = document.snapshotGraph();
        EXPECT_EQ(before.nodes.at(symbol.id).child, after.nodes.at(symbol.id).child);
        const NodeRef fill = curvy::findInShape(document, curvy::SelectionModel::Role::Fill, document.itemsOf(symbol)[100]);
        document.undoStack().clear();
        edits.push_back(heapPerStep(document, [&](int i) { document.setGraphParam(fill, "r", 0.1f + 0.01f * float(i)); }));
    }
    EXPECT_LT(edits[1], 1.5 * edits[0] + 2000.0) << edits[0] << ", " << edits[1];
}

TEST(UndoMemory, theStacksFigureIsCloseToTheHeapItHolds) {
    Drawing drawing;
    drawing.addGroups(1000);
    const auto figureAndHeap = [&](const std::function<void(int)>& edit) {
        const double heap = heapPerStep(drawing.document, edit);
        for (int i = 0; i < kSteps; ++i) {
            edit(i);
        }
        const double figure = double(drawing.document.undoStack().memoryBytes()) / kSteps;
        drawing.document.undoStack().clear();
        return std::make_pair(figure, heap);
    };
    const auto [groups, groupsHeap] = figureAndHeap([&](int) { drawing.document.addGroup(drawing.layer); });
    EXPECT_GT(groups, 0.5 * groupsHeap);
    EXPECT_LT(groups, 2.0 * groupsHeap);
    const NodeRef circle = drawing.addCircles(10)[5];
    const auto [moves, movesHeap] = figureAndHeap([&](int) { drawing.move(circle); });
    EXPECT_GT(moves, 0.5 * movesHeap);
    EXPECT_LT(moves, 2.0 * movesHeap);
}

TEST(UndoMemory, aMergeOfThousandsOfInputsUndoesAndRedoesToTheSameGraph) {
    Drawing drawing;
    drawing.addGroups(3000);
    SketchDocument& document = drawing.document;
    std::vector<std::string> graphs = {graphText(document)};
    const std::vector<NodeRef> children = document.childrenOf(drawing.layer);
    document.removeGraphNode(children[1500]);
    graphs.push_back(graphText(document));
    document.addGroup(drawing.layer);
    graphs.push_back(graphText(document));
    document.undoStack().undo();
    EXPECT_TRUE(graphText(document) == graphs[1]);
    document.undoStack().undo();
    EXPECT_TRUE(graphText(document) == graphs[0]);
    document.undoStack().redo();
    document.undoStack().redo();
    EXPECT_TRUE(graphText(document) == graphs[2]);
}

TEST(UndoMemory, theBudgetDropsTheOldestStepsAndFreesThem) {
    Drawing drawing;
    SketchDocument& document = drawing.document;
    const NodeRef circle = drawing.addCircles(100)[50];
    std::vector<std::string> graphs = {graphText(document)};
    for (int i = 0; i < 60; ++i) {
        drawing.move(circle);
        graphs.push_back(graphText(document));
    }
    newui::UndoStack& undo = document.undoStack();
    const std::size_t all = undo.memoryBytes();
    const std::int64_t heap = std::int64_t(liveHeapBytes());
    undo.setMemoryLimit(all / 3);
    const std::size_t dropped = undo.trim();
    EXPECT_GT(dropped, 30u);
    EXPECT_LE(undo.memoryBytes(), all / 3);
    const std::int64_t freed = heap - std::int64_t(liveHeapBytes());
    EXPECT_GT(freed, std::int64_t(all) / 3);

    const std::size_t kept = undo.undoCount();
    ASSERT_EQ(kept + dropped, 60u);
    while (undo.canUndo()) {
        undo.undo();
    }
    EXPECT_TRUE(graphText(document) == graphs[dropped]) << "the oldest step left undoes to the graph it began with";
    while (undo.canRedo()) {
        undo.redo();
    }
    EXPECT_TRUE(graphText(document) == graphs.back());
}

TEST(UndoMemory, aStoredPathIsNotCopiedByAStep) {
    Drawing drawing;
    const NodeRef path = drawing.addWave(30000);
    const NodeRef circle = drawing.document.addCircle(drawing.layer, 50.0f, 50.0f, 10.0f, kRed);
    EXPECT_LT(heapPerStep(drawing.document, [&](int) { drawing.move(path); }), 10000.0);
    EXPECT_LT(heapPerStep(drawing.document, [&](int) { drawing.move(circle); }), 10000.0);
    const NodeRef source = curvy::shapeChainOf(drawing.document, path).front();
    EXPECT_LT(heapPerStep(drawing.document, [&](int i) { drawing.document.renameGraphNode(source, i % 2 == 0 ? "a" : "b"); }), 10000.0)
        << "a step on the node that holds the geometry";
}

TEST(UndoMemory, anUnchangedSubnetIsNotCopiedByAStep) {
    Drawing drawing;
    const NodeRef group = drawing.document.addGroup(drawing.layer);
    for (int i = 0; i < 500; ++i) {
        drawing.document.addCircle(group, float(i), 0.0f, 5.0f, kRed);
    }
    const NodeRef circle = drawing.document.addCircle(drawing.layer, 50.0f, 50.0f, 10.0f, kRed);
    const jitnodes::GraphSnapshot before = drawing.document.snapshotGraph();
    drawing.move(circle);
    const jitnodes::GraphSnapshot after = drawing.document.snapshotGraph();
    const auto childOf = [&](const jitnodes::GraphSnapshot& snapshot) {
        return snapshot.nodes.at(drawing.layer.id).child->nodes.at(group.id).child;
    };
    ASSERT_NE(childOf(before), nullptr);
    EXPECT_EQ(childOf(before), childOf(after));
    EXPECT_LT(heapPerStep(drawing.document, [&](int) { drawing.move(circle); }), 15000.0);
}

TEST(UndoMemory, aTextIsNotCopiedByAStep) {
    Drawing drawing;
    SketchDocument::PathLook look;
    look.hasFill = true;
    const NodeRef text = drawing.document.addText(drawing.layer, std::string(100000, 'a'), 10.0f, 50.0f, std::string(), 12.0f, look);
    const NodeRef circle = drawing.document.addCircle(drawing.layer, 50.0f, 50.0f, 10.0f, kRed);
    drawing.document.showTexts();
    EXPECT_LT(heapPerStep(drawing.document, [&](int) { drawing.move(text); }), 15000.0) << "nor its string";
    EXPECT_LT(heapPerStep(drawing.document, [&](int) { drawing.move(circle); }), 15000.0);
}

namespace {

    class UndoBudgetTest : public curvytest::WorkspaceTest {};

}

TEST_F(UndoBudgetTest, theWorkspaceKeepsTheStepsWithinTheSetting) {
    EXPECT_EQ(512, settings_.undoMemoryMegabytes);
    settings_.undoMemoryMegabytes = 1;
    window().newDocument("Budget", 400.0f, 300.0f);
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer();
    for (int i = 0; i < 400; ++i) {
        document.addGroup(layer);
    }
    newui::UndoStack& undo = document.undoStack();
    const std::size_t megabyte = 1024 * 1024;
    EXPECT_GT(undo.memoryBytes(), megabyte) << "nothing goes in the middle of a turn";
    const std::size_t steps = undo.undoCount();
    curvytest::settleRunLoop();
    EXPECT_LE(undo.memoryBytes(), megabyte);
    EXPECT_LT(undo.undoCount(), steps);
    EXPECT_GT(undo.undoCount(), steps / 10);

    curvy::ScriptTransaction script;
    script.begin(document);
    for (int i = 0; i < 400; ++i) {
        document.addGroup(layer);
    }
    curvytest::settleRunLoop();
    EXPECT_GT(undo.memoryBytes(), megabyte) << "a script's steps stay while it runs";
    script.end();
    EXPECT_EQ("Script", undo.undoDescription());
    undo.undo();
    EXPECT_FALSE(undo.canUndo() && undo.undoDescription() == "Script");
}

// The table of DG-52. Run by hand: curvyTests.exe --gtest_also_run_disabled_tests --gtest_filter=UndoMemoryTable.*
TEST(UndoMemoryTable, DISABLED_whatAStepHolds) {
    for (const int count : {250, 1000, 4000}) {
        Drawing drawing;
        drawing.addGroups(count);
        const std::string what = "Add Group, a layer of " + std::to_string(count);
        report(what.c_str(), heapPerStep(drawing.document, [&](int) { drawing.document.addGroup(drawing.layer); }));
    }
    {
        Drawing drawing;
        const NodeRef circle = drawing.addCircles(1000)[500];
        const NodeRef fill = curvy::shapeChainOf(drawing.document, circle).back();
        report("colour change, 1000 shapes", heapPerStep(drawing.document, [&](int i) {
                   drawing.document.setGraphFloats(fill, {{"r", i % 2 == 0 ? 0.25f : 0.75f}}, "Colour");
               }));
        report("move of one shape, 1000 shapes", heapPerStep(drawing.document, [&](int) { drawing.move(circle); }));
    }
    {
        Drawing drawing;
        NodeRef inner = drawing.layer;
        for (int i = 0; i < 8; ++i) {
            inner = drawing.document.addGroup(inner);
        }
        const NodeRef circle = drawing.document.addCircle(inner, 50.0f, 50.0f, 10.0f, kRed);
        const NodeRef fill = curvy::shapeChainOf(drawing.document, circle).back();
        report("colour change, 8 groups deep", heapPerStep(drawing.document, [&](int i) {
                   drawing.document.setGraphFloats(fill, {{"r", i % 2 == 0 ? 0.25f : 0.75f}}, "Colour");
               }));
    }
    {
        Drawing drawing;
        const NodeRef path = drawing.addWave(30000);
        report("move of a stored path of 30,000 points", heapPerStep(drawing.document, [&](int) { drawing.move(path); }));
    }
}

namespace {

    // Noise does not compress: the PNG is about as large as the pixels.
    std::string noisePng(int side) {
        BLImage image(side, side, BL_FORMAT_PRGB32);
        BLImageData data;
        image.make_mutable(&data);
        std::uint32_t seed = 1;
        for (int y = 0; y < side; ++y) {
            auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(data.pixel_data) + y * data.stride);
            for (int x = 0; x < side; ++x) {
                seed = seed * 1664525u + 1013904223u;
                row[x] = 0xFF000000u | (seed >> 8);
            }
        }
        return curvy::encodePng(image);
    }

}

// DG-53: a step on an image, or beside one, shares the picture.
TEST(UndoMemory, aStepOnAnImageLeavesThePictureShared) {
    Drawing drawing;
    const std::string bytes = noisePng(512);
    ASSERT_GT(bytes.size(), 400000u);
    const NodeRef image = drawing.document.addImage(drawing.layer, curvy::pictures::add(bytes, "noise.png"), BLRect(0, 0, 512, 512));
    const NodeRef circle = drawing.addCircles(1)[0];
    const double on = heapPerStep(drawing.document, [&](int) { drawing.move(image); });
    const double beside = heapPerStep(drawing.document, [&](int) { drawing.move(circle); });
    report("move an image of 512 x 512", on);
    EXPECT_LT(on, 60000.0);
    EXPECT_LT(beside, 60000.0);
    drawing.document.undoStack().clear();
    for (int i = 0; i < 20; ++i) {
        drawing.move(image);
    }
    EXPECT_LT(drawing.document.undoStack().memoryBytes(), bytes.size());
}

TEST(UndoMemory, theStepThatRemovedAnImageCountsItsPicture) {
    Drawing drawing;
    const std::string bytes = noisePng(512);
    const NodeRef image = drawing.document.addImage(drawing.layer, curvy::pictures::add(bytes, "noise.png"), BLRect(0, 0, 512, 512));
    drawing.document.undoStack().clear();
    drawing.document.removeItems({image});
    EXPECT_GT(drawing.document.undoStack().memoryBytes(), bytes.size() / 2);
}
