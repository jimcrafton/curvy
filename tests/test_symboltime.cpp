// Symbols in time, and copying them to another document (docs/images-symbols-undo-plan.md, DG-56).
#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/picture.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::SelectionModel;
using curvy::SketchDocument;
using jitnodes::InstanceTime;

namespace {

    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kBlue(0.0f, 0.0f, 1.0f, 1.0f);

    // The middle of each shape on the page, left to right in drawing order.
    std::vector<double> middles(SketchDocument& document) {
        std::vector<double> found;
        const jitnodes::GeometryHandle artwork = document.artwork();
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            const curvy::ShapeGeometry geometry(*artwork);
            BLBox box;
            geometry.path(shape, 0.0, 0.0, 1.0).get_bounding_box(&box);
            found.push_back((box.x0 + box.x1) * 0.5);
        }
        return found;
    }

    // A symbol "Dot" of one circle that goes from x = 0 to x = 24 between frame 0 and 24, so its x is the symbol's frame; `first` is an
    // instance of it with its origin at x = 100.
    struct Timed {
        SketchDocument document;
        SelectionModel selection{&document};
        NodeRef layer, first, symbol;

        Timed() {
            document.newBlank("Time", 400.0f, 300.0f);
            layer = document.addLayer();
            first = document.makeSymbol({document.addCircle(layer, 100, 50, 10, kRed)}, "Dot");
            symbol = document.definitionOf(first);
            const NodeRef dot = document.itemsOf(symbol).at(0);
            document.node(dot).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
            document.networkOf(dot.scope).markDirty(dot.id);
            document.undoStack().clear();
        }
        void set(const NodeRef& instance, const std::string& param, float value) { document.setGraphParam(document.instanceNodeOf(instance), param, value); }
        void mode(const NodeRef& instance, InstanceTime mode) { set(instance, "timeMode", float(mode)); }
        // The symbol's frame the shape `index` shows at a frame of the document.
        double shown(int frame, std::size_t index = 0) {
            document.setTime(double(frame) / document.frameRate());
            return std::round((middles(document).at(index) - 100.0) * 100.0) / 100.0;
        }
        std::vector<double> shown(const std::vector<int>& frames, std::size_t index = 0) {
            std::vector<double> all;
            for (const int frame : frames) {
                all.push_back(shown(frame, index));
            }
            return all;
        }
    };

    using Values = std::vector<double>;

    std::string refusal(const std::function<void()>& work) {
        try {
            work();
        } catch (const std::runtime_error& error) {
            return error.what();
        }
        return std::string();
    }

}

TEST(SymbolTime, loopPlayOnceAndOneFrameBeforeInsideAndPastItsLength) {
    Timed rig;
    EXPECT_DOUBLE_EQ(rig.document.symbolLength(rig.symbol), 24.0);
    const std::vector<int> frames{0, 10, 23, 24, 30, 50};
    EXPECT_EQ(rig.shown(frames), (Values{0, 10, 23, 0, 6, 2}));
    rig.mode(rig.first, InstanceTime::once);
    EXPECT_EQ(rig.shown(frames), (Values{0, 10, 23, 24, 24, 24}));
    rig.mode(rig.first, InstanceTime::frame);
    rig.set(rig.first, "timeFrame", 7.0f);
    EXPECT_EQ(rig.shown(frames), (Values{7, 7, 7, 7, 7, 7}));
}

TEST(SymbolTime, theOffsetTheSpeedAndAKeyedSpeed) {
    Timed rig;
    rig.set(rig.first, "timeOffset", 5.0f);
    EXPECT_EQ(rig.shown({0, 5, 10, 29}), (Values{19, 0, 5, 0}));
    rig.set(rig.first, "timeOffset", -5.0f);
    EXPECT_EQ(rig.shown({0, 5, 19}), (Values{5, 10, 0}));
    rig.mode(rig.first, InstanceTime::once);
    rig.set(rig.first, "timeOffset", 5.0f);
    EXPECT_EQ(rig.shown({0, 5, 10, 40}), (Values{0, 0, 5, 24}));
    rig.mode(rig.first, InstanceTime::loop);
    rig.set(rig.first, "timeOffset", 0.0f);
    rig.set(rig.first, "timeSpeed", 2.0f);
    EXPECT_EQ(rig.shown({5, 11, 12, 13}), (Values{10, 22, 0, 2}));

    // From standing still to full speed in 10 frames: 5 frames of the symbol by then, and on from there.
    const NodeRef inner = rig.document.instanceNodeOf(rig.first);
    const double fps = rig.document.frameRate();
    rig.document.node(inner).setKeyframes("timeSpeed", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{10.0 / fps, 1.0f, jitnodes::KeyInterp::linear}});
    rig.document.networkOf(inner.scope).markDirty(inner.id);
    EXPECT_NEAR(rig.shown(10), 5.0, 0.05);
    EXPECT_NEAR(rig.shown(15), 10.0, 0.05);
}

TEST(SymbolTime, aKeyedFrameSwapsAMouthsShapesAndItsNewKeysHold) {
    Timed rig;
    const NodeRef inner = rig.document.instanceNodeOf(rig.first);
    rig.mode(rig.first, InstanceTime::frame);
    const double fps = rig.document.frameRate();
    for (const auto& [frame, shape] : std::vector<std::pair<int, float>>{{0, 3.0f}, {10, 8.0f}, {20, 1.0f}}) {
        rig.document.setTime(double(frame) / fps);
        rig.document.setGraphKey(inner, "timeFrame", shape);
    }
    for (const jitnodes::Keyframe& key : rig.document.node(inner).keyframes("timeFrame")) {
        EXPECT_EQ(key.interp, jitnodes::KeyInterp::constant);
    }
    EXPECT_EQ(rig.shown({0, 9, 10, 19, 20, 30}), (Values{3, 3, 8, 8, 1, 1}));
}

TEST(SymbolTime, twoInstancesAreAtDifferentTimesInOneFrame) {
    Timed rig;
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 100, 150);
    rig.set(second, "timeOffset", -6.0f);
    EXPECT_EQ(rig.shown(4, 0), 4.0);
    EXPECT_EQ(rig.shown(4, 1), 10.0);
    EXPECT_EQ(rig.shown(20, 1), 2.0);
}

TEST(SymbolTime, aNestedInstanceRunsAtTheTimeOfTheOneAroundIt) {
    Timed rig;
    const NodeRef outer = rig.document.makeSymbol({rig.first}, "Outer");
    const NodeRef outerSymbol = rig.document.definitionOf(outer);
    EXPECT_DOUBLE_EQ(rig.document.symbolLength(outerSymbol), 0.0) << "it has no keys of its own";
    rig.set(outer, "timeOffset", 3.0f);
    EXPECT_EQ(rig.shown({3, 10}), (Values{0, 7}));
    const NodeRef inside = rig.document.itemsOf(outerSymbol).at(0);
    rig.set(inside, "timeOffset", 2.0f);
    EXPECT_EQ(rig.shown({5, 10}), (Values{0, 5}));
    rig.mode(outer, InstanceTime::frame);
    rig.set(outer, "timeFrame", 12.0f);
    EXPECT_EQ(rig.shown({0, 40}), (Values{10, 10}));
}

TEST(SymbolTime, aSymbolCanBeGivenALengthAndTheCycleFollows) {
    Timed rig;
    rig.document.setSymbolLength(rig.symbol, 10.0);
    EXPECT_EQ(rig.document.undoStack().undoDescription(), "Change Symbol Length");
    EXPECT_TRUE(rig.document.hasOwnLength(rig.symbol));
    EXPECT_EQ(rig.shown({9, 10, 25}), (Values{9, 0, 5}));
    curvy::FrameRange range;
    range.first = 0;
    range.last = 35;
    EXPECT_EQ(rig.document.instanceCycle(rig.first, range).starts, (Values{0, 10, 20, 30}));
    rig.set(rig.first, "timeOffset", 4.0f);
    rig.set(rig.first, "timeSpeed", 0.5f);
    EXPECT_EQ(rig.document.instanceCycle(rig.first, range).starts, (Values{4, 24}));
    rig.mode(rig.first, InstanceTime::once);
    const SketchDocument::InstanceCycle once = rig.document.instanceCycle(rig.first, range);
    EXPECT_EQ(once.begins, 4.0);
    EXPECT_EQ(once.ends, 24.0);
    EXPECT_THROW(rig.document.setSymbolLength(rig.symbol, -1.0), std::runtime_error);
    rig.document.setSymbolLength(rig.symbol, 0.0);
    EXPECT_FALSE(rig.document.hasOwnLength(rig.symbol));
    EXPECT_DOUBLE_EQ(rig.document.symbolLength(rig.symbol), 24.0);
}

TEST(SymbolTime, editedInPlaceAnInstanceShowsTheDocumentsTime) {
    Timed rig;
    rig.set(rig.first, "timeOffset", 10.0f);
    EXPECT_EQ(rig.shown(12), 2.0);
    ASSERT_TRUE(rig.selection.enterSymbol(rig.first));
    EXPECT_EQ(rig.shown(12), 12.0);
    ASSERT_TRUE(rig.selection.leaveSymbol());
    EXPECT_EQ(rig.shown(12), 2.0);
}

TEST(SymbolTime, theOpacityInsideIsEachInstancesOwnAtItsTime) {
    Timed rig;
    const NodeRef dot = rig.document.itemsOf(rig.symbol).at(0);
    rig.document.node(dot).setKeyframes("opacity", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 1.0f, jitnodes::KeyInterp::linear}});
    rig.document.networkOf(dot.scope).markDirty(dot.id);
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 100, 150);
    rig.set(second, "timeOffset", -12.0f);
    rig.document.setTime(6.0 / rig.document.frameRate());
    const jitnodes::GeometryHandle artwork = rig.document.artwork();
    const curvy::ArtworkPainter::EffectMap effects = curvy::ArtworkPainter::effectsOf(rig.document.network());
    const std::vector<jitnodes::ShapeRange> shapes = artwork->shapes();
    ASSERT_EQ(shapes.size(), 2u);
    const auto opacityOf = [&](std::size_t shape) { return curvy::ArtworkPainter::effectsOfKey(std::string(shapes[shape].key), effects).at(0).opacity; };
    EXPECT_NEAR(opacityOf(0), 0.25f, 1e-4f);
    EXPECT_NEAR(opacityOf(1), 0.75f, 1e-4f);
}

TEST(SymbolTime, detachingKeepsTheTiming) {
    Timed rig;
    rig.mode(rig.first, InstanceTime::once);
    rig.set(rig.first, "timeOffset", 6.0f);
    rig.set(rig.first, "timeSpeed", 2.0f);
    const std::vector<int> frames{0, 6, 10, 18, 30};
    const Values before = rig.shown(frames);
    EXPECT_EQ(before, (Values{0, 0, 8, 24, 24}));
    rig.document.detachInstance(rig.first);
    EXPECT_EQ(rig.shown(frames), before);
    rig.document.undoStack().undo();
    rig.mode(rig.first, InstanceTime::frame);
    rig.set(rig.first, "timeFrame", 9.0f);
    rig.document.detachInstance(rig.first);
    EXPECT_EQ(rig.shown(frames), (Values{9, 9, 9, 9, 9}));
}

TEST(SymbolTime, twoHundredLoopingInstancesShareTheirCooks) {
    Timed rig;
    for (int i = 1; i < 200; ++i) {
        const NodeRef made = rig.document.addInstance(rig.symbol, rig.layer, 100.0f + float(i % 20), float(i));
        rig.set(made, "timeOffset", float(i % 4) * 6.0f);
    }
    rig.document.setTime(0.0);
    rig.document.artwork();
    jitnodes::Network& network = rig.document.network();
    const std::size_t madeBefore = network.instanceCooksMade();
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 1; frame <= 96; ++frame) {
        rig.document.setTime(double(frame) / rig.document.frameRate());
        ASSERT_EQ(rig.document.artwork()->shapes().size(), 200u);
    }
    const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 96.0;
    std::printf("200 instances of a looping 24-frame symbol, playing: %.2f ms a frame, %zu cooks of the symbol\n", each, network.instanceCooksMade() - madeBefore);
    EXPECT_LE(network.instanceCooksMade() - madeBefore, 24u) << "one for each of the symbol's frames, whichever instances show it";
}

TEST(SymbolPaste, anotherDocumentGetsTheSymbolReusesAnEqualOneAndRenamesADifferentOne) {
    Timed rig;
    const std::string copied = rig.document.copyItems({rig.first});
    SketchDocument other;
    other.newBlank("Other", 400.0f, 300.0f);
    const NodeRef layer = other.addLayer();
    const std::size_t steps = other.undoStack().depth();
    const std::vector<NodeRef> pasted = other.pasteItems(copied, layer, 0, 0);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(other.undoStack().depth(), steps + 1);
    ASSERT_EQ(other.symbols().size(), 1u);
    EXPECT_EQ(other.itemLabel(pasted[0]), "Dot");
    EXPECT_EQ(other.definitionOf(pasted[0]), other.symbols()[0]);
    other.setTime(5.0 / other.frameRate());
    EXPECT_NEAR(middles(other).at(0), 105.0, 0.01) << "its keys came along";

    other.pasteItems(copied, layer, 0, 50);
    EXPECT_EQ(other.symbols().size(), 1u) << "the same name and contents";
    EXPECT_EQ(other.instancesOf(other.symbols()[0]).size(), 2u);

    const NodeRef fill = curvy::findInShape(rig.document, SelectionModel::Role::Fill, rig.document.itemsOf(rig.symbol)[0]);
    rig.document.setGraphFloats(fill, {{"r", 0.0f}, {"b", 1.0f}}, "Colour");
    const std::string changed = rig.document.copyItems({rig.first});
    const std::vector<NodeRef> renamed = other.pasteItems(changed, layer, 0, 100);
    ASSERT_EQ(other.symbols().size(), 2u);
    EXPECT_EQ(curvy::objectLabel(other.node(other.definitionOf(renamed.at(0)))), "Dot 2");
    other.pasteItems(changed, layer, 0, 150);
    EXPECT_EQ(other.symbols().size(), 2u) << "it is known under its new name";
    other.undoStack().undo();
    other.undoStack().undo();
    EXPECT_EQ(other.symbols().size(), 1u);

    rig.document.pasteItems(copied, rig.layer, 0, 50);
    EXPECT_EQ(rig.document.symbols().size(), 1u) << "in its own document it stays an instance of the symbol as it is now";
}

TEST(SymbolPaste, intoADocumentWithoutLayersMakesOneInTheSameStep) {
    Timed rig;
    SketchDocument other;
    other.newBlank("Other", 400.0f, 300.0f);
    const std::size_t steps = other.undoStack().depth();
    ASSERT_EQ(other.pasteItems(rig.document.copyItems({rig.first}), NodeRef(), 0, 0).size(), 1u);
    EXPECT_EQ(other.childrenOf().size(), 1u);
    EXPECT_EQ(other.symbols().size(), 1u);
    EXPECT_EQ(other.undoStack().depth(), steps + 1);
    other.undoStack().undo();
    EXPECT_TRUE(other.childrenOf().empty());
    EXPECT_TRUE(other.symbols().empty());
}

TEST(SymbolPaste, symbolsInSymbolsAndPicturesComeAlong) {
    Timed rig;
    BLImage pixels(4, 4, BL_FORMAT_PRGB32);
    BLContext ctx(pixels);
    ctx.fill_all(BLRgba32(0xFF00FF00u));
    ctx.end();
    const curvy::PictureHandle picture = curvy::pictures::add(curvy::encodePng(pixels), "green");
    ASSERT_NE(picture, nullptr);
    const NodeRef image = rig.document.addImage(rig.layer, picture, BLRect(100, 100, 40, 40));
    const NodeRef outer = rig.document.makeSymbol({rig.first, image}, "Outer");
    const std::string copied = rig.document.copyItems({outer});
    EXPECT_NE(copied.find("pictures"), std::string::npos);
    SketchDocument other;
    other.newBlank("Other", 400.0f, 300.0f);
    const std::vector<NodeRef> pasted = other.pasteItems(copied, other.addLayer(), 0, 0);
    std::vector<std::string> names;
    for (const NodeRef& symbol : other.symbols()) {
        names.push_back(curvy::objectLabel(other.node(symbol)));
    }
    std::sort(names.begin(), names.end());
    EXPECT_EQ(names, (std::vector<std::string>{"Dot", "Outer"}));
    EXPECT_EQ(other.artwork()->shapes().size(), 2u);
    other.pasteItems(copied, other.childrenOf().at(0), 0, 50);
    EXPECT_EQ(other.symbols().size(), 2u);
    EXPECT_NE(refusal([&] { other.pasteItems(copied, other.definitionOf(pasted.at(0)), 0, 0); }).find("instance of itself"), std::string::npos);
    EXPECT_EQ(other.symbols().size(), 2u);
}
