#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textnode.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>
#include <newui/font.h>
#include <newui/textshaping.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <vector>

using curvy::NodeRef;
using curvy::SketchDocument;
using curvy::TextLayout;
using curvy::TextStyle;
namespace textattribs = curvy::textattribs;
namespace textfonts = curvy::textfonts;

namespace {

    const char* const kChinese = "\xE4\xB8\xAD\xE6\x96\x87";

    // Arial has a kern table everywhere it is installed; the substitute is always there.
    std::string kernedFont() {
        for (const char* name : {"Arial", "Liberation Sans", "DejaVu Sans"}) {
            if (textfonts::available(name)) {
                return name;
            }
        }
        return std::string();
    }

    TextStyle styled(double size = 100.0) {
        TextStyle style;
        style.font = kernedFont().empty() ? textfonts::substitute() : kernedFont();
        style.size = size;
        return style;
    }

    double lineWidth(const std::string& text, const TextStyle& style) {
        return curvy::layoutText(text, style).lines.front().width;
    }

    class TextTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Text", 600.0f, 400.0f);
            layer_ = document_.addLayer("A");
        }

        NodeRef add(const std::string& text, float size = 100.0f, const std::string& font = styled().font) {
            SketchDocument::PathLook look;
            look.hasFill = true;
            look.fill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
            look.hasStroke = false;
            return document_.addText(layer_, text, 50.0f, 150.0f, font, size, look);
        }

        NodeRef inside(const NodeRef& text, const char* type) {
            const jitnodes::Network& chain = *document_.node(text).childNetwork();
            for (const jitnodes::NodeId id : chain.nodeIds()) {
                if (chain.node(id).typeName() == type) {
                    return NodeRef(document_.scopeOfSubnet(text), id);
                }
            }
            return curvy::kNoNode;
        }

        jitnodes::GeometryHandle points(const NodeRef& text) { return document_.cook(document_.textNodeOf(text)); }
        jitnodes::GeometryHandle outlines(const NodeRef& text) { return document_.cook(inside(text, curvy::glyphsNodeType)); }

        // The smallest x of each shape.
        static std::vector<double> lefts(const jitnodes::Geometry& geometry) { return edges(geometry, false); }
        static std::vector<double> tops(const jitnodes::Geometry& geometry) { return edges(geometry, true); }
        static std::vector<double> edges(const jitnodes::Geometry& geometry, bool vertical) {
            const float* values = vertical ? geometry.y() : geometry.x();
            std::vector<double> out;
            for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
                double least = 1e9;
                for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                    const jitnodes::Primitive& prim = geometry.primitives()[p];
                    for (std::uint32_t i = 0; i < prim.count; ++i) {
                        least = std::min(least, double(values[prim.start + i]));
                    }
                }
                out.push_back(least);
            }
            return out;
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_;
    };

    class TextWorkspaceTest : public curvytest::WorkspaceTest {};

}

// ---- Layout ----

TEST(TextLayoutTest, aGlyphForEveryLetterAndSpaceWithAdvancesThatAddUpToTheWidth) {
    const TextStyle style = styled();
    const TextLayout layout = curvy::layoutText("Hi you", style);
    ASSERT_EQ(layout.glyphs.size(), 6u);
    double total = 0.0;
    for (std::size_t i = 0; i < layout.glyphs.size(); ++i) {
        EXPECT_EQ(layout.glyphs[i].character, i);
        EXPECT_NEAR(layout.glyphs[i].x, total, 1e-6);
        EXPECT_GT(layout.glyphs[i].advance, 0.0);
        total += layout.glyphs[i].advance;
    }
    BLFont font;
    ASSERT_TRUE(newui::FontManager::createFont(style.font, 100.0f, font));
    EXPECT_NEAR(total, newui::shapeLine(font, "Hi you").width, 1e-3);
    TextStyle plain = style;
    plain.autoKern = false;
    EXPECT_NEAR(lineWidth("Hi you", plain), newui::textWidth(font, "Hi you"), 0.01) << "nothing to kern: as the controls measure it";
    EXPECT_EQ(layout.glyphs[1].word, 0u);
    EXPECT_EQ(layout.glyphs[2].word, 0u) << "a space counts to the word before it";
    EXPECT_EQ(layout.glyphs[3].word, 1u);
    EXPECT_TRUE(textfonts::outline(layout.faces[layout.glyphs[2].face], layout.glyphs[2].id)->points.empty());
}

TEST(TextLayoutTest, pairKerningIsTheFontsAndCanBeOff) {
    if (kernedFont() != "Arial") {
        GTEST_SKIP() << "Arial is not installed";
    }
    TextStyle style = styled();
    const double kerned = lineWidth("AV", style);
    style.autoKern = false;
    EXPECT_NEAR(kerned - lineWidth("AV", style), -152.0 / 2048.0 * 100.0, 0.05);
}

TEST(TextLayoutTest, trackingAddsToEveryGapAndNotAfterTheLastLetter) {
    TextStyle style = styled();
    style.autoKern = false;
    const double plain = lineWidth("abcd", style);
    style.tracking = 50.0;
    EXPECT_NEAR(lineWidth("abcd", style), plain + 3 * 5.0, 1e-3);
}

TEST(TextLayoutTest, linesAreCentredAndRightAlignedEachByItsOwnWidth) {
    TextStyle style = styled();
    style.align = 0.5;
    const TextLayout centred = curvy::layoutText("wide line\nhi", style);
    ASSERT_EQ(centred.lines.size(), 2u);
    EXPECT_NEAR(centred.glyphs[0].x, -centred.lines[0].width / 2.0, 1e-6);
    EXPECT_NEAR(centred.glyphs[9].x, -centred.lines[1].width / 2.0, 1e-6);
    style.align = 1.0;
    const TextLayout right = curvy::layoutText("wide line\nhi", style);
    EXPECT_NEAR(right.glyphs.back().x + right.glyphs.back().advance, 0.0, 1e-6);
}

TEST(TextLayoutTest, linesAreLeadingApartAndCountTheirBreaks) {
    TextStyle style = styled();
    style.leading = 1.5;
    const TextLayout layout = curvy::layoutText("ab\n\ncd", style);
    ASSERT_EQ(layout.glyphs.size(), 4u);
    EXPECT_NEAR(layout.glyphs[2].y, 2 * 150.0, 1e-6) << "an empty line takes its place";
    EXPECT_EQ(layout.glyphs[2].line, 2u);
    EXPECT_EQ(layout.glyphs[2].character, 4u);
    EXPECT_EQ(layout.glyphs[2].word, 1u);
    EXPECT_EQ(curvy::layoutText("ab\r\ncd", style).glyphs.size(), 4u) << "a carriage return is no glyph";
}

TEST(TextLayoutTest, aCharacterTheFontLacksIsInAnotherFace) {
    const TextLayout layout = curvy::layoutText(std::string("A") + kChinese + "B", styled());
    ASSERT_EQ(layout.glyphs.size(), 4u);
    if (layout.glyphs[1].id == 0) {
        GTEST_SKIP() << "no Chinese font";
    }
    ASSERT_EQ(layout.faces.size(), 2u);
    EXPECT_NE(layout.glyphs[1].face, layout.glyphs[0].face);
    EXPECT_EQ(layout.glyphs[3].face, layout.glyphs[0].face);
    EXPECT_FALSE(textfonts::outline(layout.faces[1], layout.glyphs[1].id)->points.empty());
}

TEST(TextLayoutTest, overridesAreReadAndWrittenAsText) {
    const curvy::KerningOverrides read = curvy::kerningFromText("7:20, 3:-40.5,x:1,5,6:,9:0");
    ASSERT_EQ(read.size(), 3u);
    EXPECT_EQ(read[0], std::make_pair(std::size_t(3), -40.5));
    EXPECT_EQ(read[1], std::make_pair(std::size_t(7), 20.0));
    EXPECT_EQ(curvy::kerningToText(read), "3:-40.5,7:20");
}

TEST(TextLayoutTest, aFontThatIsNotInstalledIsReplaced) {
    TextStyle style = styled();
    style.font = "No Such Font 123";
    const TextLayout layout = curvy::layoutText("ab", style);
    EXPECT_TRUE(layout.missingFont);
    ASSERT_EQ(layout.glyphs.size(), 2u);
    EXPECT_FALSE(textfonts::outline(layout.faces[0], layout.glyphs[0].id)->points.empty());
    EXPECT_FALSE(curvy::layoutText("ab", styled()).missingFont);
}

// ---- The nodes ----

TEST_F(TextTest, aTextIsTextGlyphsAndFillWithAPointAndAShapeForEachGlyph) {
    const std::size_t steps = document_.undoStack().depth();
    const NodeRef text = add("Hi you");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    EXPECT_TRUE(document_.isText(text));
    const std::vector<NodeRef> chain = curvy::shapeChainOf(document_, text);
    ASSERT_EQ(chain.size(), 3u);
    EXPECT_EQ(document_.node(chain[0]).typeName(), curvy::textNodeType);
    EXPECT_EQ(document_.node(chain[1]).typeName(), curvy::glyphsNodeType);
    EXPECT_EQ(document_.node(chain[2]).typeName(), "curvyFill");

    const auto laid = points(text);
    EXPECT_EQ(laid->pointCount(), 6u);
    EXPECT_EQ(laid->primitiveCount(), 0u);
    EXPECT_GT(laid->findPointAttrib(textattribs::advance)->data()[2], 0.0f) << "the space";
    const auto drawn = outlines(text);
    EXPECT_EQ(drawn->shapes().size(), 5u) << "the space has no outline";
    for (const jitnodes::Primitive& prim : drawn->primitives()) {
        EXPECT_GT(jitnodes::cubicSegments(prim), 0u);
        EXPECT_TRUE(prim.closed);
    }
    document_.undoStack().undo();
    EXPECT_TRUE(document_.itemsOf(layer_).empty());
}

TEST_F(TextTest, aKerningOverrideMovesOnlyTheGlyphsAfterIt) {
    const NodeRef text = add("HHHH\nHH");
    const std::vector<double> before = lefts(*outlines(text));
    ASSERT_EQ(before.size(), 6u);
    document_.setGraphString(document_.textNodeOf(text), "kerning", "2:-100");
    const std::vector<double> after = lefts(*outlines(text));
    for (const std::size_t i : {0u, 1u, 4u, 5u}) {
        EXPECT_NEAR(after[i], before[i], 1e-3) << i;
    }
    for (const std::size_t i : {2u, 3u}) {
        EXPECT_NEAR(after[i], before[i] - 10.0, 1e-3) << i;
    }
    document_.setGraphParam(document_.textNodeOf(text), "align", 2.0f);
    const std::vector<double> right = lefts(*outlines(text));
    document_.setGraphString(document_.textNodeOf(text), "kerning", "");
    const std::vector<double> plain = lefts(*outlines(text));
    EXPECT_NEAR(right[3], plain[3], 1e-3) << "a right-aligned line keeps its right edge";
    EXPECT_NEAR(right[1], plain[1] + 10.0, 1e-3);
}

TEST_F(TextTest, aNodeBetweenTextAndGlyphsMovesOnlyTheGlyphsItChanges) {
    const NodeRef text = add("HHH");
    const std::vector<double> before = tops(*outlines(text));
    jitnodes::Network& chain = *document_.node(text).childNetwork();
    const jitnodes::NodeId wrangle = chain.addNode("wrangle", "wave");
    chain.node(wrangle).setString("code", "shift = character == 1 ? 7 : shift;");
    chain.connect(document_.textNodeOf(text).id, wrangle);
    chain.connect(wrangle, inside(text, curvy::glyphsNodeType).id);
    const std::vector<double> after = tops(*outlines(text));
    ASSERT_EQ(after.size(), 3u);
    EXPECT_NEAR(after[0], before[0], 1e-3);
    EXPECT_NEAR(after[1], before[1] - 7.0, 1e-3) << "up";
    EXPECT_NEAR(after[2], before[2], 1e-3);
}

TEST_F(TextTest, rotateScaleAndOpacityAreAppliedPerGlyph) {
    const NodeRef text = add("HH");
    jitnodes::Network& chain = *document_.node(text).childNetwork();
    const jitnodes::NodeId wrangle = chain.addNode("wrangle", "change");
    chain.node(wrangle).setString("code", "scale = character == 1 ? 0.5 : 1; opacity = character == 1 ? 0.25 : 1; rotate = character == 0 ? 180 : 0;");
    chain.connect(document_.textNodeOf(text).id, wrangle);
    const std::vector<double> before = tops(*outlines(text));
    chain.connect(wrangle, inside(text, curvy::glyphsNodeType).id);
    const std::vector<double> after = tops(*outlines(text));
    EXPECT_NEAR(after[0], 150.0, 0.2) << "upside down it hangs from the baseline";
    EXPECT_NEAR(150.0 - after[1], (150.0 - before[1]) * 0.5, 1e-3);
    const auto filled = document_.cook(inside(text, "curvyFill"));
    const auto shapes = filled->shapes();
    const float* alpha = filled->findAttrib(jitnodes::AttribClass::primitive, "fill.a")->floats().data();
    EXPECT_FLOAT_EQ(alpha[shapes[0].first], 1.0f);
    EXPECT_FLOAT_EQ(alpha[shapes[1].first], 0.25f);
}

TEST_F(TextTest, onlyANewStringOrFontShapesAgain) {
    const NodeRef text = add("Cached 8731");
    ASSERT_GT(outlines(text)->primitiveCount(), 0u);
    const std::size_t shaped = textfonts::shapedCount(), outlined = textfonts::outlinedCount();
    document_.setGraphParam(inside(text, "curvyFill"), "g", 1.0f);
    document_.cook(inside(text, "curvyFill"));
    const NodeRef inner = document_.textNodeOf(text);
    document_.setGraphParam(inner, "x", 80.0f);
    outlines(text);
    document_.setGraphParam(inner, "size", 31.0f);
    outlines(text);
    EXPECT_EQ(textfonts::shapedCount(), shaped);
    EXPECT_EQ(textfonts::outlinedCount(), outlined);
    document_.setGraphString(inner, "text", "Cached 8732");
    outlines(text);
    EXPECT_EQ(textfonts::shapedCount(), shaped + 1);
}

TEST_F(TextTest, theShapeTypeMakesATextThatCanBecomeAPath) {
    const auto& types = curvy::shapeTypes();
    EXPECT_NE(std::find(types.begin(), types.end(), curvy::textNodeType), types.end());
    const NodeRef last = document_.addShape(layer_, curvy::textNodeType, {{"size", 60.0f}}, SketchDocument::PathLook());
    const NodeRef object = document_.itemOf(last);
    EXPECT_TRUE(document_.isText(object));
    EXPECT_EQ(document_.node(object).name(), "text");
    EXPECT_GT(document_.outlinePoints(object).size(), 10u);
    const std::size_t points = document_.outlinePoints(object).size();
    document_.convertToPath(object);
    EXPECT_FALSE(document_.isText(object));
    EXPECT_EQ(document_.outlinePoints(object).size(), points);
}

TEST_F(TextTest, itIsHitAndMovedAsAShape) {
    const NodeRef text = add("H");
    const auto geometry = document_.cook(document_.nodeOfUid(document_.node(text).uid()));
    ASSERT_NE(geometry, nullptr);
    const curvy::ShapeGeometry shapes(*geometry);
    const double left = lefts(*geometry)[0];
    const std::vector<std::string> keys =
        shapes.keysInRegion({BLPoint(left - 5, 0), BLPoint(left + 200, 0), BLPoint(left + 200, 300), BLPoint(left - 5, 300)}, curvy::RegionMode::Inside);
    ASSERT_EQ(keys.size(), 1u);
    EXPECT_EQ(document_.itemOf(document_.nodeForShapeKey(keys[0])), text);
    EXPECT_EQ(document_.transformItems({text}, jitnodes::Matrix2D::translation(30.0, 0.0), "Move").changed, 1u);
    EXPECT_NEAR(lefts(*document_.cook(text))[0], left + 30.0, 1e-2);
}

TEST_F(TextTest, aRegionTakesItInsideOnlyWithAllItsLetters) {
    const auto geometry = document_.cook(add("HH"));
    const curvy::ShapeGeometry shapes(*geometry);
    const std::vector<double> left = lefts(*geometry);
    const auto region = [&](double right, curvy::RegionMode mode) {
        return shapes.keysInRegion({BLPoint(0, 0), BLPoint(right, 0), BLPoint(right, 300), BLPoint(0, 300)}, mode).size();
    };
    const double between = left[1] - 1.0;
    EXPECT_EQ(region(between, curvy::RegionMode::Inside), 0u);
    EXPECT_EQ(region(between, curvy::RegionMode::Touches), 1u);
    EXPECT_EQ(region(500.0, curvy::RegionMode::Inside), 2u);
}

TEST_F(TextTest, lettersOfOneOpaqueFillAreFilledTogetherAndHitOneByOne) {
    const NodeRef text = add("HH");
    document_.setGraphString(document_.textNodeOf(text), "kerning", "1:-400");   // the second letter over the first
    const auto strongest = [&](bool faded) {
        BLImage picture(600, 400, BL_FORMAT_PRGB32);
        BLContext ctx(picture);
        ctx.clear_all();
        const std::function<bool(const std::string&)> all = [](const std::string&) { return true; };
        curvy::ArtworkPainter::paint(ctx, *document_.artwork(), BLRect(0.0, 0.0, 600.0, 400.0), 0.0, 0.0, 1.0, curvy::ArtworkPainter::EffectMap(),
                                     faded ? all : std::function<bool(const std::string&)>());
        ctx.end();
        BLImageData data;
        picture.get_data(&data);
        std::uint32_t most = 0;
        for (int y = 0; y < 400; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride);
            most = std::max(most, *std::max_element(row, row + 600, [](std::uint32_t a, std::uint32_t b) { return a >> 24 < b >> 24; }) >> 24);
        }
        return most;
    };
    EXPECT_NEAR(double(strongest(true)), 0.3 * 255.0, 2.0) << "one fill: where the letters overlap is no stronger";
    document_.setGraphParam(inside(text, "curvyFill"), "alpha", 0.5f);
    EXPECT_NEAR(double(strongest(false)), 0.75 * 255.0, 2.0) << "a see-through fill is drawn letter by letter";

    const jitnodes::GeometryHandle art = document_.artwork();
    const std::vector<jitnodes::ShapeRange> shapes = art->shapes();
    ASSERT_EQ(shapes.size(), 2u);
    const std::vector<double> left = lefts(*art);
    const curvy::ShapeGeometry geometry(*art);
    const auto first = geometry.hitAt(float(left[0]) + 3.0f, 130.0f, 0.5f), second = geometry.hitAt(float(left[1]) + 3.0f, 130.0f, 0.5f);
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_NE(first->shape, second->shape);
}

TEST_F(TextTest, whatIsOutsideThePictureIsLeftOutAndTheRestIsTheSame) {
    add("Shown");
    const NodeRef cut = add("Cut by the edge");
    document_.transformItems({cut}, jitnodes::Matrix2D::translation(-200.0, 60.0), "Move");
    const auto painted = [&](int width, double originX) {
        BLImage picture(width, 400, BL_FORMAT_PRGB32);
        BLContext ctx(picture);
        ctx.clear_all();
        curvy::ArtworkPainter::paint(ctx, *document_.artwork(), BLRect(-1000.0, 0.0, 3000.0, 400.0), originX, 0.0, 1.0, &document_.network(), {});
        ctx.end();
        return picture;
    };
    const BLImage whole = painted(1000, 300.0), part = painted(200, 0.0);
    BLImageData a, b;
    whole.get_data(&a);
    part.get_data(&b);
    std::size_t inked = 0;
    for (int y = 0; y < 400; ++y) {
        const auto* from = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(a.pixel_data) + y * a.stride) + 300;
        const auto* to = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(b.pixel_data) + y * b.stride);
        for (int x = 0; x < 200; ++x) {
            const auto apart = [&](int shift) { return std::abs(int(from[x] >> shift & 255) - int(to[x] >> shift & 255)); };
            ASSERT_LE(std::max(apart(24), apart(16)), 1) << x << "," << y;
            inked += to[x] != 0 ? 1 : 0;
        }
    }
    EXPECT_GT(inked, 1000u);
}

TEST_F(TextTest, onlyTheTextsThatAreSeenHaveOutlinesAfterALoad) {
    const NodeRef near_ = add("Seen here");
    const NodeRef far_ = add("Far away");
    document_.transformItems({far_}, jitnodes::Matrix2D::translation(5000.0, 0.0), "Move");
    document_.transformItems({far_}, jitnodes::Matrix2D::rotation(0.5), "Turn");
    const jitnodes::GeometryHandle whole = document_.artwork();
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyTextUnseen.curvy";
    ASSERT_TRUE(document_.save(path.u8string()));

    const auto pointsOf = [](const jitnodes::Geometry& geometry) { return geometry.pointCount(); };
    const auto open = [&]() -> SketchDocument& {
        SketchDocument& loaded = *owner_.make<SketchDocument>();
        EXPECT_TRUE(loaded.load(path.u8string()));
        EXPECT_EQ(loaded.unseenTexts(), 2u);
        return loaded;
    };
    const BLRect page(0.0, 0.0, 600.0, 400.0);
    SketchDocument& loaded = open();
    const std::uint64_t mark = loaded.changesSince(0).mark;
    const jitnodes::GeometryHandle first = loaded.artworkIn(page);
    EXPECT_EQ(loaded.unseenTexts(), 1u);
    EXPECT_LT(pointsOf(*first), pointsOf(*whole));
    std::set<std::string> keys;
    for (const jitnodes::ShapeRange& shape : whole->shapes()) {
        keys.insert(std::string(shape.key));
    }
    for (const jitnodes::ShapeRange& shape : first->shapes()) {
        EXPECT_EQ(keys.count(std::string(shape.key)), 1u) << shape.key;
    }
    EXPECT_EQ(loaded.artworkIn(page), first) << "nothing new to see: the same geometry";
    EXPECT_TRUE(loaded.changesSince(mark).nodes.empty()) << "seeing a text is no edit";
    EXPECT_FALSE(loaded.isModified());
    double x = 0.0;
    for (std::size_t i = 0; i < first->pointCount(); ++i) {
        x = std::max(x, double(first->x()[i]));
    }
    const jitnodes::GeometryHandle there = loaded.artworkIn(BLRect(x - 10.0, -1e5, 20.0, 2e5));
    EXPECT_EQ(loaded.unseenTexts(), 0u);
    EXPECT_EQ(pointsOf(*there), pointsOf(*whole));

    EXPECT_EQ(pointsOf(*open().artwork()), pointsOf(*whole)) << "all of it is outlines";
    SketchDocument& cooked = open();
    const NodeRef last = cooked.itemsOf(cooked.childrenOf().front()).back();
    EXPECT_EQ(pointsOf(*cooked.cook(last)), pointsOf(*document_.cook(far_))) << "what is cooked by itself too";
    EXPECT_EQ(cooked.unseenTexts(), 1u);
    curvy::PageCopy copy(open());
    EXPECT_EQ(pointsOf(*copy.cookAt(0).geometry), pointsOf(*whole)) << "an export reads outlines";

    SketchDocument& worked = open();
    worked.artworkIn(page);
    ASSERT_EQ(worked.unseenTexts(), 1u);
    const NodeRef inner = worked.textNodeOf(worked.itemsOf(worked.childrenOf().front()).back());
    const jitnodes::Network& chain = worked.networkOf(inner.scope);
    const NodeRef glyphs(inner.scope, chain.consumersOf(inner.id).front());
    const NodeRef fill(inner.scope, chain.consumersOf(glyphs.id).front());
    const NodeRef warp = worked.addGraphNode("noise", "warp", inner.scope);
    worked.connectGraphNodes(glyphs, warp);
    worked.connectGraphNodes(warp, fill);
    worked.artworkIn(page);
    EXPECT_EQ(worked.unseenTexts(), 0u) << "a node works on the outlines";
    std::filesystem::remove(path);
}

TEST_F(TextTest, aFileHasOnlyTheParametersThatWereChanged) {
    const NodeRef text = add("Few");
    document_.setGraphParam(document_.textNodeOf(text), "tracking", 25.0f);
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyTextFew.curvy";
    const std::string written = document_.fileText(path.u8string());
    const std::size_t at = written.find(curvy::textNodeType);
    ASSERT_NE(at, std::string::npos);
    const std::string node = written.substr(at, written.find("curvyGlyphs", at) - at);
    for (const char* changed : {"tracking", "size", "Few"}) {
        EXPECT_NE(node.find(changed), std::string::npos) << changed;
    }
    for (const char* untouched : {"leading", "opticalSize", "autoKern", "pathOffset", "slant", "baseline", "kerning", "align"}) {
        EXPECT_EQ(node.find(untouched), std::string::npos) << untouched;
    }
}

TEST_F(TextTest, savedAndLoadedItIsTheSame) {
    const NodeRef text = add(std::string("A\n") + kChinese);
    document_.setGraphString(document_.textNodeOf(text), "kerning", "1:30");
    document_.setGraphParam(document_.textNodeOf(text), "tracking", 25.0f);
    const std::vector<double> before = lefts(*outlines(text));
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyTextRoundTrip.curvy";
    ASSERT_TRUE(document_.save(path.u8string()));
    auto& loaded = *owner_.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(path.u8string()));
    std::filesystem::remove(path);
    const NodeRef again = loaded.itemsOf(loaded.childrenOf().front()).front();
    ASSERT_TRUE(loaded.isText(again));
    const jitnodes::Node& inner = loaded.node(loaded.textNodeOf(again));
    EXPECT_EQ(inner.getString("text"), std::string("A\n") + kChinese);
    EXPECT_EQ(inner.getString("font"), styled().font);
    EXPECT_EQ(inner.getString("kerning"), "1:30");
    EXPECT_FLOAT_EQ(inner.getFloat("tracking"), 25.0f);
    const std::vector<double> after = lefts(*loaded.cook(again));
    ASSERT_EQ(after.size(), before.size());
    for (std::size_t i = 0; i < after.size(); ++i) {
        EXPECT_NEAR(after[i], before[i], 1e-3);
    }
}

TEST_F(TextTest, aMissingFontIsKeptListedAndDrawnInASubstitute) {
    const NodeRef text = add("ab", 40.0f, "No Such Font 123");
    add("cd", 40.0f, "Another Missing");
    add("ef", 40.0f, "No Such Font 123");
    add("gh");
    EXPECT_EQ(document_.missingFonts(), (std::vector<std::string>{"Another Missing", "No Such Font 123"}));
    EXPECT_EQ(document_.missingFontOf(text), "No Such Font 123");
    EXPECT_EQ(document_.node(document_.textNodeOf(text)).getString("font"), "No Such Font 123");
    EXPECT_EQ(outlines(text)->shapes().size(), 2u);
    document_.setGraphString(document_.textNodeOf(text), "font", styled().font);
    EXPECT_EQ(document_.missingFontOf(text), "");
}

TEST_F(TextTest, aBadPlaceOrParentIsRefused) {
    EXPECT_THROW(add("a", 0.0f), std::runtime_error);
    EXPECT_THROW(add("a", -5.0f), std::runtime_error);
    const NodeRef text = add("a");
    EXPECT_THROW(document_.addText(text, "b", 0.0f, 0.0f, "", 10.0f, SketchDocument::PathLook()), std::runtime_error);
}

TEST_F(TextTest, svgAndPdfExportDrawItsOutlines) {
    add("Hey");
    const auto count = [&](auto& format) {
        std::string data;
        curvy::IoResult written;
        std::thread worker([&]() {
            document_.runLocked([&](const SketchDocument& locked) {
                curvy::TaskProgress progress;
                written = format.write(locked, curvy::FormatOptions(), data, progress);
            });
        });
        worker.join();
        EXPECT_TRUE(written.ok) << written.problem;
        auto& again = *owner_.make<SketchDocument>();
        curvy::TaskProgress progress;
        EXPECT_TRUE(format.read(data, again, curvy::FormatOptions(), progress).ok);
        std::size_t shapes = 0;
        for (const NodeRef& layer : again.childrenOf()) {
            const jitnodes::GeometryHandle drawn = again.cook(layer);
            shapes += drawn != nullptr ? drawn->shapes().size() : 0;
        }
        return shapes;
    };
    curvy::SvgFormat svg;
    EXPECT_EQ(count(svg), 3u);
    curvy::PdfFormat pdf;
    EXPECT_EQ(count(pdf), 3u);
}

// ---- In the window ----

TEST_F(TextWorkspaceTest, theNodeBrowserAddsAWholeTextToALayerAsOneStep) {
    window().newDocument("Text", 612.0f, 792.0f);
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer("Ink");
    const std::size_t steps = document.undoStack().depth();
    const NodeRef text = document.addGraphNodeAt(curvy::textNodeType, document.scopeOfSubnet(layer), 10.0f, 20.0f);
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    ASSERT_EQ(document.itemsOf(layer).size(), 1u);
    EXPECT_EQ(document.itemsOf(layer).front(), text);
    EXPECT_TRUE(document.isText(text));
    EXPECT_GT(document.cook(layer)->primitiveCount(), 0u) << "it shows";
    document.undoStack().undo();
    EXPECT_TRUE(document.itemsOf(layer).empty());
    const NodeRef loose = document.addGraphNodeAt(curvy::textNodeType, 0, 10.0f, 20.0f);
    EXPECT_EQ(document.node(loose).typeName(), curvy::textNodeType);
    EXPECT_EQ(curvy::shapeChainOf(document, loose).size(), 3u);
}

TEST_F(TextWorkspaceTest, theOutlineMarksAMissingFontAndSelectingItSaysSo) {
    window().newDocument("Text", 612.0f, 792.0f);
    SketchDocument& document = window().document();
    const NodeRef layer = document.addLayer("Ink");
    const NodeRef missing = document.addText(layer, "ab", 20.0f, 60.0f, "No Such Font 123", 40.0f, SketchDocument::PathLook());
    const NodeRef there = document.addText(layer, "ab", 20.0f, 120.0f, "", 40.0f, SketchDocument::PathLook());
    const std::vector<curvy::OutlineRow> rows = curvy::outlineDocumentRows(document, window().graph().selectionModel());
    const auto marked = [&rows](const NodeRef& node) {
        return std::any_of(rows.begin(), rows.end(), [&node](const curvy::OutlineRow& row) { return row.node == node && row.missingFont; });
    };
    EXPECT_TRUE(marked(missing));
    EXPECT_FALSE(marked(there));
    window().graph().selectionModel().set(missing);
    EXPECT_NE(window().workspace().hintKeys().find("No Such Font 123 is not installed"), std::string::npos) << window().workspace().hintKeys();
    window().graph().selectionModel().set(there);
    EXPECT_EQ(window().workspace().hintKeys().find("No Such Font"), std::string::npos);
}
