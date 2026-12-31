// Symbols: definitions in the document's graph and their instances (docs/images-symbols-undo-plan.md, DG-55).
#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"
#include "testsupport.h"

#include <blend2d/blend2d.h>
#include <jitnodes/core/matrix2d.h>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using curvy::NodeRef;
using curvy::SelectionModel;
using curvy::SketchDocument;
using jitnodes::Matrix2D;

namespace {

    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kGreen(0.0f, 1.0f, 0.0f, 1.0f);
    const newui::Color kBlue(0.0f, 0.0f, 1.0f, 1.0f);

    std::string graphText(SketchDocument& document) { return jitnodes::saveNetwork(document.network()); }

    // The page's pixels, one per point.
    std::vector<std::uint32_t> picture(SketchDocument& document) {
        BLImage image(300, 300, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        if (const jitnodes::GeometryHandle artwork = document.artwork()) {
            curvy::ArtworkPainter::paint(ctx, *artwork, BLRect(0, 0, 300, 300), 0, 0, 1.0, &document.network(), {});
        }
        ctx.end();
        BLImageData data;
        image.get_data(&data);
        std::vector<std::uint32_t> pixels;
        for (int y = 0; y < 300; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + y * data.stride);
            pixels.insert(pixels.end(), row, row + 300);
        }
        return pixels;
    }

    std::uint32_t at(const std::vector<std::uint32_t>& pixels, int x, int y) { return pixels[std::size_t(y) * 300 + std::size_t(x)]; }

    int differing(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b) {
        int count = 0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            for (int shift = 0; shift < 32; shift += 8) {
                if (std::abs(int((a[i] >> shift) & 255) - int((b[i] >> shift) & 255)) > 3) {
                    ++count;
                    break;
                }
            }
        }
        return count;
    }

    const std::uint32_t red = 0xFFFF0000u, green = 0xFF00FF00u, blue = 0xFF0000FFu;

    std::string refusal(const std::function<void()>& work) {
        try {
            work();
        } catch (const std::runtime_error& error) {
            return error.what();
        }
        return std::string();
    }

    // Three circles in a row, at (50, 50), (80, 50) and (110, 50), radius 10; `star` and `symbol` once made().
    struct Symbols {
        SketchDocument document;
        SelectionModel selection{&document};
        NodeRef layer, a, b, c, star, symbol;

        Symbols() {
            document.newBlank("Symbols", 300.0f, 300.0f);
            layer = document.addLayer();
            a = document.addCircle(layer, 50, 50, 10, kRed);
            b = document.addCircle(layer, 80, 50, 10, kGreen);
            c = document.addCircle(layer, 110, 50, 10, kBlue);
            document.undoStack().clear();
        }
        void made() {
            star = document.makeSymbol({a, b, c}, "Star");
            symbol = document.definitionOf(star);
        }
        // The fill node of the symbol's `index`th item.
        NodeRef fill(std::size_t index) {
            const NodeRef item = document.itemsOf(symbol).at(index);
            return curvy::findInShape(document, SelectionModel::Role::Fill, item);
        }
        std::vector<std::string> keys() {
            std::vector<std::string> keys;
            for (const jitnodes::ShapeRange& shape : document.artwork()->shapes()) {
                keys.emplace_back(shape.key);
            }
            return keys;
        }
    };

}

TEST(Symbols, threeShapesBecomeOneInstanceThatLooksTheSame) {
    Symbols rig;
    const std::vector<std::uint32_t> before = picture(rig.document);
    const std::string graph = graphText(rig.document);
    rig.made();
    EXPECT_EQ(rig.document.undoStack().undoCount(), 1u);
    EXPECT_EQ(rig.document.undoStack().undoDescription(), "Make Symbol");
    EXPECT_EQ(rig.document.itemsOf(rig.layer), std::vector<NodeRef>{rig.star});
    ASSERT_TRUE(rig.document.isSymbol(rig.symbol));
    EXPECT_EQ(rig.document.symbols(), std::vector<NodeRef>{rig.symbol});
    EXPECT_EQ(rig.document.itemsOf(rig.symbol).size(), 3u);
    EXPECT_EQ(rig.document.itemLabel(rig.star), "Star");
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
    // Its origin is the middle of the objects' box.
    EXPECT_NEAR(rig.document.node(rig.star).getFloat("tx"), 80.0f, 1e-3f);
    EXPECT_NEAR(rig.document.node(rig.star).getFloat("ty"), 50.0f, 1e-3f);
    rig.document.undoStack().undo();
    EXPECT_EQ(graphText(rig.document), graph);
    rig.document.undoStack().redo();
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
}

TEST(Symbols, theInstanceTakesThePlaceInTheStack) {
    Symbols rig;
    const NodeRef top = rig.document.addCircle(rig.layer, 80, 50, 4, kRed);
    rig.made();
    const std::vector<NodeRef> items = rig.document.itemsOf(rig.layer);
    ASSERT_EQ(items.size(), 2u);
    EXPECT_EQ(items[0], rig.star);
    EXPECT_EQ(items[1], rig.document.itemOf(top));
}

TEST(Symbols, objectsOfTwoLayersAndLayersAreRefused) {
    Symbols rig;
    const NodeRef other = rig.document.addLayer();
    const NodeRef elsewhere = rig.document.addCircle(other, 50, 150, 10, kRed);
    const std::string graph = graphText(rig.document);
    const std::size_t steps = rig.document.undoStack().depth();
    EXPECT_NE(refusal([&] { rig.document.makeSymbol({rig.a, elsewhere}); }).find("one layer"), std::string::npos);
    EXPECT_NE(refusal([&] { rig.document.makeSymbol({rig.layer}); }).find("a layer"), std::string::npos);
    EXPECT_NE(refusal([&] { rig.document.makeSymbol({}); }).find("nothing"), std::string::npos);
    EXPECT_EQ(graphText(rig.document), graph);
    EXPECT_EQ(rig.document.undoStack().depth(), steps);
}

TEST(Symbols, everyInstanceFollowsAnEditOfTheDefinition) {
    Symbols rig;
    rig.made();
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    EXPECT_EQ(rig.document.instancesOf(rig.symbol).size(), 2u);
    EXPECT_EQ(rig.document.instanceCounts()[rig.symbol], 2u);
    std::vector<std::uint32_t> pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 50, 50), red);
    EXPECT_EQ(at(pixels, 50, 150), red);
    rig.document.setGraphFloats(rig.fill(0), {{"r", 0.0f}, {"b", 1.0f}}, "Colour");
    pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 50, 50), blue);
    EXPECT_EQ(at(pixels, 50, 150), blue);
    rig.document.undoStack().undo();
    pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 50, 50), red);
    EXPECT_EQ(at(pixels, 50, 150), red);
    // An instance is an object like any other.
    rig.document.transformItems({second}, Matrix2D::translation(0, 50), "Move");
    EXPECT_EQ(at(picture(rig.document), 50, 200), red);
    rig.document.node(second).setBypassed(true);
    rig.document.networkOf(second.scope).markDirty(second.id);
    EXPECT_EQ(at(picture(rig.document), 50, 200), 0u);
}

TEST(Symbols, aClickPicksTheInstanceAndInsideItTheObjects) {
    Symbols rig;
    rig.made();
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    const std::vector<std::string> keys = rig.keys();
    ASSERT_EQ(keys.size(), 6u);
    SelectionModel& selection = rig.selection;
    EXPECT_EQ(rig.document.itemOf(selection.pickShapeKey(keys[0])), rig.star);
    EXPECT_EQ(rig.document.itemOf(selection.pickShapeKey(keys[4])), second);
    selection.set(rig.document.itemOf(selection.pickShapeKey(keys[4])));
    EXPECT_FALSE(selection.isShapeKeySelected(keys[0]));
    EXPECT_TRUE(selection.isShapeKeySelected(keys[4]));

    ASSERT_TRUE(selection.enterSymbol(second));
    EXPECT_EQ(selection.isolation(), rig.symbol);
    EXPECT_EQ(selection.editedSymbol(), rig.symbol);
    EXPECT_TRUE(selection.empty());
    EXPECT_TRUE(selection.isShapeKeyDimmed(keys[0]));
    EXPECT_FALSE(selection.isShapeKeyDimmed(keys[4]));
    EXPECT_FALSE(selection.pickShapeKey(keys[0]).valid());
    const NodeRef picked = rig.document.itemOf(selection.pickShapeKey(keys[4]));
    EXPECT_EQ(picked, rig.document.itemsOf(rig.symbol)[1]);
    selection.set(picked);
    EXPECT_FALSE(selection.isShapeKeySelected(keys[1]));
    EXPECT_TRUE(selection.isShapeKeySelected(keys[4]));
    EXPECT_EQ(selection.layer(), rig.layer);
    EXPECT_EQ(selection.isolationPath(), (std::vector<NodeRef>{rig.layer, rig.symbol}));
    EXPECT_TRUE(selection.exitGroup());
    EXPECT_FALSE(selection.isolation().valid());
    EXPECT_FALSE(selection.editedSymbol().valid());
    EXPECT_EQ(selection.primary(), second);
}

TEST(Symbols, editingInPlaceWorksAtTheInstancesPlace) {
    Symbols rig;
    rig.made();
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    rig.document.transformItems({second}, Matrix2D::translation(-80, -150).then(Matrix2D::scaling(2, 2)).then(Matrix2D::translation(80, 150)), "Scale");
    ASSERT_TRUE(rig.selection.enterSymbol(second));
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    const NodeRef first = rig.document.itemsOf(rig.symbol)[0];
    ASSERT_TRUE(rig.document.itemsBox({first}, x0, y0, x1, y1));
    EXPECT_NEAR(x0, 0.0, 0.1);
    EXPECT_NEAR(x1, 40.0, 0.1);

    // Moved 20 points on the page: 10 in the symbol, so 10 at the other instance.
    rig.document.transformItems({first}, Matrix2D::translation(0, 40), "Move");
    std::vector<std::uint32_t> pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 20, 190), red);
    EXPECT_EQ(at(pixels, 50, 70), red);
    EXPECT_EQ(at(pixels, 50, 50), 0u);

    // A new shape goes into the symbol.
    const NodeRef target = rig.document.drawingTarget(rig.selection, false);
    EXPECT_EQ(target, rig.symbol);
    rig.document.addCircle(target, 0, -30, 5, kRed);
    pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 80, 20), red);
    EXPECT_EQ(at(pixels, 80, 90), red);
    rig.document.undoStack().undo();
    EXPECT_EQ(rig.selection.editedSymbol(), rig.symbol);
    EXPECT_EQ(at(picture(rig.document), 80, 20), 0u);
    ASSERT_TRUE(rig.selection.leaveSymbol());
    rig.document.undoStack().undo();
    EXPECT_EQ(at(picture(rig.document), 50, 50), red);
}

TEST(Symbols, undoingTheInstanceInEditLeavesIt) {
    Symbols rig;
    rig.made();
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    ASSERT_TRUE(rig.selection.enterSymbol(second));
    rig.document.undoStack().undo();
    EXPECT_FALSE(rig.selection.isolation().valid());
    EXPECT_TRUE(rig.document.editedInstances().empty());
}

TEST(Symbols, aDetachedInstanceIsPlainObjectsInItsPlace) {
    Symbols rig;
    rig.made();
    rig.document.transformItems({rig.star}, Matrix2D::rotation(0.3), "Rotate");
    const std::vector<std::uint32_t> before = picture(rig.document);
    const std::string graph = graphText(rig.document);
    const std::size_t steps = rig.document.undoStack().depth();
    const std::vector<NodeRef> made = rig.document.detachInstance(rig.star);
    EXPECT_EQ(made.size(), 3u);
    EXPECT_EQ(rig.document.itemsOf(rig.layer), made);
    EXPECT_EQ(rig.document.undoStack().depth(), steps + 1);
    EXPECT_LT(differing(before, picture(rig.document)), 12);
    EXPECT_TRUE(rig.document.instancesOf(rig.symbol).empty());
    EXPECT_TRUE(rig.document.isSymbol(rig.symbol));
    rig.document.undoStack().undo();
    EXPECT_EQ(graphText(rig.document), graph);
}

TEST(Symbols, aFadedInstanceDetachesToAGroup) {
    Symbols rig;
    rig.made();
    rig.document.setGraphParam(rig.star, "opacity", 0.5f);
    const std::vector<std::uint32_t> before = picture(rig.document);
    const std::vector<NodeRef> made = rig.document.detachInstance(rig.star);
    ASSERT_EQ(made.size(), 1u);
    EXPECT_TRUE(rig.document.node(made[0]).hasTag(curvy::groupTag));
    EXPECT_EQ(rig.document.itemsOf(made[0]).size(), 3u);
    EXPECT_EQ(rig.document.itemLabel(made[0]), "Star");
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
}

TEST(Symbols, anExposedColourIsEachInstancesOwnUntilReset) {
    Symbols rig;
    rig.made();
    const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    std::string note;
    newui::ScopedConnection listening = rig.document.onEditNote.add([&note](curvy::GraphDocument&, const std::string& text) {
        note = text;
        return newui::SyncReturn(newui::SyncReturn::Ignored);
    });
    const std::string name = rig.document.setExposed(rig.fill(0), "g", true, "Dot");
    EXPECT_EQ(name, "Dot");
    EXPECT_EQ(rig.document.exposedAs(rig.fill(0), "r"), "Dot");
    std::vector<SketchDocument::InstanceParam> params = rig.document.instanceParams(second);
    ASSERT_EQ(params.size(), 1u);
    EXPECT_TRUE(params[0].colour);
    EXPECT_FALSE(params[0].own);
    EXPECT_EQ(params[0].params, (std::vector<std::string>{"Dot_r", "Dot_g", "Dot_b", "Dot_a"}));

    rig.document.setGraphFloats(params[0].node, {{"Dot_r", 0.0f}, {"Dot_g", 1.0f}}, "Colour");
    EXPECT_TRUE(rig.document.instanceParams(second)[0].own);
    EXPECT_FALSE(rig.document.instanceParams(rig.star)[0].own);
    std::vector<std::uint32_t> pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 50, 50), red);
    EXPECT_EQ(at(pixels, 50, 150), green);

    // Kept when the definition changes; the others follow it.
    rig.document.setGraphFloats(rig.fill(0), {{"r", 0.0f}, {"b", 1.0f}}, "Colour");
    pixels = picture(rig.document);
    EXPECT_EQ(at(pixels, 50, 50), blue);
    EXPECT_EQ(at(pixels, 50, 150) & 0xFF00FF00u, 0xFF00FF00u);
    EXPECT_FLOAT_EQ(rig.document.node(params[0].node).getFloat("Dot_g"), 1.0f);
    rig.document.resetInstanceParam(second, "Dot");
    EXPECT_FALSE(rig.document.instanceParams(second)[0].own);
    EXPECT_EQ(at(picture(rig.document), 50, 150), blue);

    // Gone, with a note, when it is exposed no longer.
    rig.document.undoStack().undo();
    EXPECT_TRUE(rig.document.instanceParams(second)[0].own);
    EXPECT_TRUE(note.empty());
    rig.document.setExposed(rig.fill(0), "r", false);
    EXPECT_NE(note.find("Dot"), std::string::npos) << note;
    EXPECT_TRUE(rig.document.instanceParams(second).empty());
    EXPECT_TRUE(rig.document.node(params[0].node).spareNames().empty());
    EXPECT_EQ(at(picture(rig.document), 50, 150), blue);
    rig.document.undoStack().undo();
    EXPECT_TRUE(rig.document.instanceParams(second)[0].own);
}

TEST(Symbols, aTextsStringAndASizeCanBeExposed) {
    Symbols rig;
    SketchDocument::PathLook look;
    look.fill = kRed;
    const NodeRef text = rig.document.addText(rig.layer, "Hello", 50, 100, std::string(), 24, look);
    rig.star = rig.document.makeSymbol({rig.a, text}, "Badge");
    rig.symbol = rig.document.definitionOf(rig.star);
    const std::vector<NodeRef> items = rig.document.itemsOf(rig.symbol);
    const NodeRef letters = rig.document.textNodeOf(items[1]);
    ASSERT_TRUE(letters.valid());
    EXPECT_EQ(rig.document.setExposed(letters, "text", true, "Title"), "Title");
    const NodeRef circle = curvy::shapeOf(rig.document, items[0]);
    EXPECT_EQ(rig.document.setExposed(circle, "radius", true, "Size"), "Size");
    EXPECT_FALSE(rig.document.canExpose(circle, "cx"));
    EXPECT_NE(refusal([&] { rig.document.setExposed(circle, "cx", true); }), "");

    const NodeRef inner = rig.document.instanceNodeOf(rig.star);
    EXPECT_EQ(rig.document.node(inner).getString("Title"), "Hello");
    rig.document.setGraphString(letters, "text", "Bye");
    EXPECT_EQ(rig.document.node(inner).getString("Title"), "Bye");
    const std::size_t shapes = rig.document.artwork()->shapes().size();
    rig.document.setGraphString(inner, "Title", "Longer");
    EXPECT_EQ(rig.document.artwork()->shapes().size(), shapes + 3);
    rig.document.setGraphString(letters, "text", "No");
    EXPECT_EQ(rig.document.node(inner).getString("Title"), "Longer");
    rig.document.setGraphParam(inner, "Size", 20.0f);

    const std::vector<std::uint32_t> before = picture(rig.document);
    const std::vector<NodeRef> made = rig.document.detachInstance(rig.star);
    EXPECT_LT(differing(before, picture(rig.document)), 12);
    ASSERT_EQ(made.size(), 2u);
    EXPECT_EQ(rig.document.node(rig.document.textNodeOf(made[1])).getString("text"), "Longer");
    EXPECT_FLOAT_EQ(rig.document.node(curvy::shapeOf(rig.document, made[0])).getFloat("radius"), 20.0f);
    EXPECT_TRUE(rig.document.node(curvy::shapeOf(rig.document, made[0])).tags().empty());
}

TEST(Symbols, renamingInsideKeepsTheLinksAndACopyIsNotExposedToo) {
    Symbols rig;
    rig.made();
    rig.document.setExposed(rig.fill(0), "r", true, "Dot");
    rig.document.renameSymbol(rig.symbol, "Bright star");
    EXPECT_EQ(rig.document.itemLabel(rig.star), "Bright star");
    rig.document.renameObject(rig.document.itemsOf(rig.symbol)[0], "First dot");
    EXPECT_FALSE(rig.document.instanceParams(rig.star)[0].own);
    rig.document.duplicateItems({rig.document.itemsOf(rig.symbol)[0]}, 0, 20);
    EXPECT_EQ(rig.document.itemsOf(rig.symbol).size(), 4u);
    EXPECT_EQ(rig.document.exposedParams(rig.symbol).size(), 1u);
    rig.document.setGraphFloats(rig.fill(0), {{"r", 0.0f}, {"g", 1.0f}}, "Colour");
    EXPECT_EQ(at(picture(rig.document), 50, 50), green);
}

TEST(Symbols, deletingAUsedSymbolDetachesItsInstances) {
    Symbols rig;
    rig.made();
    rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
    const std::vector<std::uint32_t> before = picture(rig.document);
    const std::string graph = graphText(rig.document);
    EXPECT_NE(refusal([&] { rig.document.removeGraphNode(rig.symbol); }).find("2 instances"), std::string::npos);
    const std::size_t steps = rig.document.undoStack().depth();
    rig.document.deleteSymbol(rig.symbol);
    EXPECT_TRUE(rig.document.symbols().empty());
    EXPECT_EQ(rig.document.itemsOf(rig.layer).size(), 6u);
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
    EXPECT_EQ(rig.document.undoStack().depth(), steps + 1);
    rig.document.undoStack().undo();
    EXPECT_EQ(graphText(rig.document), graph);
}

TEST(Symbols, symbolsNestButNeverInThemselves) {
    Symbols rig;
    rig.made();
    const NodeRef more = rig.document.addCircle(rig.layer, 80, 80, 5, kRed);
    const std::vector<std::uint32_t> before = picture(rig.document);
    const NodeRef outer = rig.document.makeSymbol({rig.star, more}, "Outer");
    const NodeRef outerSymbol = rig.document.definitionOf(outer);
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
    const NodeRef again = rig.document.addInstance(outerSymbol, rig.layer, 80, 200);
    rig.document.setGraphFloats(rig.fill(0), {{"r", 0.0f}, {"g", 1.0f}}, "Colour");
    EXPECT_EQ(at(picture(rig.document), 50, 50), green);

    const std::string graph = graphText(rig.document);
    EXPECT_NE(refusal([&] { rig.document.addInstance(rig.symbol, rig.symbol, 0, 0); }).find("instance of itself"), std::string::npos);
    EXPECT_NE(refusal([&] { rig.document.addInstance(outerSymbol, rig.symbol, 0, 0); }).find("instance of itself"), std::string::npos);
    EXPECT_NE(refusal([&] { rig.document.pasteItems(rig.document.copyItems({again}), rig.symbol, 0, 0); }).find("instance of itself"), std::string::npos);
    EXPECT_NE(refusal([&] { rig.document.moveItemsInto({again}, rig.symbol); }).find("instance of itself"), std::string::npos);
    EXPECT_EQ(graphText(rig.document), graph);

    // One symbol in edit inside the other.
    const std::vector<NodeRef> way = rig.document.wayInto(rig.symbol);
    ASSERT_EQ(way.size(), 2u);
    EXPECT_EQ(way[0], outer);
    ASSERT_TRUE(rig.selection.enterSymbol(way));
    EXPECT_EQ(rig.selection.isolationPath(), (std::vector<NodeRef>{rig.layer, outerSymbol, rig.symbol}));
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(rig.document.itemsBox({rig.document.itemsOf(rig.symbol)[0]}, x0, y0, x1, y1));
    EXPECT_NEAR(x0, 40.0, 0.1);
    ASSERT_TRUE(rig.selection.exitGroup());
    EXPECT_EQ(rig.selection.isolation(), outerSymbol);
    EXPECT_EQ(rig.selection.primary(), way[1]);
    ASSERT_TRUE(rig.selection.exitGroup());
    EXPECT_EQ(rig.selection.primary(), outer);
}

TEST(Symbols, aGroupInsideTheSymbolCanBeEnteredAndMade) {
    Symbols rig;
    rig.made();
    ASSERT_TRUE(rig.selection.enterSymbol(rig.star));
    const std::vector<NodeRef> items = rig.document.itemsOf(rig.symbol);
    const std::vector<std::uint32_t> before = picture(rig.document);
    const NodeRef group = rig.document.groupItems({items[0], items[1]});
    EXPECT_EQ(rig.document.parentOfScope(group.scope), rig.symbol);
    EXPECT_EQ(differing(before, picture(rig.document)), 0);
    ASSERT_TRUE(rig.selection.enterGroup(group));
    EXPECT_EQ(rig.selection.editedSymbol(), rig.symbol);
    EXPECT_FALSE(rig.selection.isShapeKeyDimmed(rig.keys()[0]));
    ASSERT_TRUE(rig.selection.leaveSymbol());
    EXPECT_EQ(rig.selection.primary(), rig.star);
}

TEST(Symbols, aFadedGroupInTwoInstancesFadesInEachAlone) {
    Symbols rig;
    const NodeRef group = rig.document.groupItems({rig.a});
    rig.document.setGraphParam(group, "opacity", 0.5f);
    rig.star = rig.document.makeSymbol({group}, "Faded");
    rig.symbol = rig.document.definitionOf(rig.star);
    rig.document.addInstance(rig.symbol, rig.layer, 55, 50);
    // Where both lie over each other the page shows through a quarter.
    EXPECT_NEAR(double(at(picture(rig.document), 53, 50) >> 24), 191.0, 3.0);
}

TEST(Symbols, copiesOfAnInstanceStayInstances) {
    Symbols rig;
    rig.made();
    const std::vector<NodeRef> pasted = rig.document.pasteItems(rig.document.copyItems({rig.star}), rig.layer, 0, 100);
    ASSERT_EQ(pasted.size(), 1u);
    EXPECT_EQ(rig.document.definitionOf(pasted[0]), rig.symbol);
    EXPECT_EQ(at(picture(rig.document), 50, 150), red);
    EXPECT_EQ(rig.document.duplicateItems({rig.star}, 0, 200).copies.size(), 1u);
    EXPECT_EQ(rig.document.instancesOf(rig.symbol).size(), 3u);

    SketchDocument other;
    other.newBlank("Other", 300.0f, 300.0f);
    const NodeRef layer = other.addLayer();
    EXPECT_NE(refusal([&] { other.pasteItems(rig.document.copyItems({rig.star}, false), layer, 0, 0); }).find("without its symbol"), std::string::npos);
}

TEST(Symbols, savedAndLoadedInBothWaysOfKeepingPictures) {
    for (const SketchDocument::PictureStorage storage : {SketchDocument::PictureStorage::Package, SketchDocument::PictureStorage::Folder}) {
        Symbols rig;
        rig.made();
        const NodeRef second = rig.document.addInstance(rig.symbol, rig.layer, 80, 150);
        rig.document.setExposed(rig.fill(0), "r", true, "Dot");
        rig.document.setGraphFloats(rig.document.instanceNodeOf(second), {{"Dot_r", 0.0f}, {"Dot_g", 1.0f}}, "Colour");
        rig.document.setPictureStorage(storage);
        const std::vector<std::uint32_t> before = picture(rig.document);
        const std::string path = (std::filesystem::temp_directory_path() / ("curvySymbols" + std::to_string(int(storage)) + ".curvy")).u8string();
        ASSERT_TRUE(rig.document.save(path));
        SketchDocument loaded;
        ASSERT_TRUE(loaded.load(path)) << loaded.lastError();
        EXPECT_EQ(differing(before, picture(loaded)), 0);
        ASSERT_EQ(loaded.symbols().size(), 1u);
        const std::vector<NodeRef> instances = loaded.instancesOf(loaded.symbols()[0]);
        ASSERT_EQ(instances.size(), 2u);
        EXPECT_EQ(loaded.itemLabel(instances[0]), "Star");
        EXPECT_EQ(loaded.instanceParams(instances[0])[0].own != loaded.instanceParams(instances[1])[0].own, true);
        std::filesystem::remove(std::filesystem::u8path(path));
    }
}

TEST(Symbols, theDefinitionIsNoLayerAndCannotBeDuplicatedAsOne) {
    Symbols rig;
    rig.made();
    EXPECT_EQ(rig.document.childrenOf().size(), 1u);
    EXPECT_FALSE(rig.document.itemOf(rig.symbol).valid());
    EXPECT_TRUE(rig.document.duplicateItems({rig.symbol}, 10, 10).copies.empty());
    EXPECT_NE(refusal([&] { rig.document.setGraphTags(rig.symbol, {}); }), "");
}
