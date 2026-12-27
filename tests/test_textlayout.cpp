#include "curvy/document/sketchdocument.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/textnode.h"
#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using curvy::KerningOverrides;
using curvy::NodeRef;
using curvy::SketchDocument;
using curvy::TextCarets;
using curvy::TextLayout;
using curvy::TextStyle;

// TX-12: text in a box, where its characters are, and the document's text functions the Text tool uses.
namespace {

    const char* const kWords = "one two three four five six seven eight nine ten";

    TextStyle pointStyle(double size = 20.0) {
        TextStyle style;
        style.font = curvy::textfonts::available("Arial") ? "Arial" : curvy::textfonts::substitute();
        style.size = size;
        return style;
    }

    TextStyle boxStyle(double width, double height) {
        TextStyle style = pointStyle();
        style.area = true;
        style.width = width;
        style.height = height;
        return style;
    }

    double rightEdge(const TextLayout& layout, std::size_t line) {
        double right = -1e9;
        for (const curvy::LaidGlyph& glyph : layout.glyphs) {
            if (glyph.line == line && glyph.character < layout.lines[line].end) {
                right = std::max(right, glyph.x + glyph.advance);
            }
        }
        return right;
    }

    class AreaTextTest : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Text", 600.0f, 400.0f);
            layer_ = document_.addLayer("A");
        }
        NodeRef add(const std::string& text, float x, float y, const std::optional<BLSize>& box = std::nullopt) {
            SketchDocument::PathLook look;
            look.hasFill = true;
            look.hasStroke = false;
            return document_.addText(layer_, text, x, y, pointStyle().font, 20.0f, look, "", box);
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_;
    };

}

TEST(AreaTextLayoutTest, linesWrapBetweenWordsAndStayInTheWidth) {
    const TextLayout layout = curvy::layoutText(kWords, boxStyle(100.0, 1000.0));
    ASSERT_GT(layout.lines.size(), 2u);
    EXPECT_FALSE(layout.overflows());
    const std::string text = kWords;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        const curvy::LaidLine& line = layout.lines[i];
        EXPECT_LE(line.width, 100.0 + 1e-6);
        EXPECT_NEAR(line.left, 0.0, 1e-6);
        EXPECT_EQ(line.wrapped, i + 1 < layout.lines.size());
        if (i > 0) {
            EXPECT_EQ(line.first, layout.lines[i - 1].end) << "no character is lost";
            EXPECT_EQ(text[line.first - 1], ' ') << "a line starts after a space";
            EXPECT_NEAR(line.baseline - layout.lines[i - 1].baseline, 24.0, 1e-6);
        }
    }
    EXPECT_NEAR(layout.lines.front().baseline, layout.ascent, 1e-6) << "the first line hangs from the box's top";
}

TEST(AreaTextLayoutTest, aWordWiderThanTheBoxIsBroken) {
    const TextLayout layout = curvy::layoutText("incomprehensibilities", boxStyle(60.0, 1000.0));
    ASSERT_GT(layout.lines.size(), 1u);
    for (const curvy::LaidLine& line : layout.lines) {
        EXPECT_GT(line.end, line.first);
        EXPECT_LE(line.width, 60.0 + 1e-6);
    }
    EXPECT_GE(curvy::layoutText("abc", boxStyle(0.5, 1000.0)).lines.size(), 3u) << "a letter a line at the least";
}

TEST(AreaTextLayoutTest, justifySpreadsEveryWrappedLineButNotTheLast) {
    TextStyle style = boxStyle(120.0, 1000.0);
    style.justify = true;
    const TextLayout layout = curvy::layoutText(kWords, style);
    ASSERT_GT(layout.lines.size(), 2u);
    for (std::size_t i = 0; i + 1 < layout.lines.size(); ++i) {
        EXPECT_NEAR(layout.lines[i].width, 120.0, 1e-3);
    }
    EXPECT_LT(rightEdge(layout, layout.lines.size() - 1), 119.0);
}

TEST(AreaTextLayoutTest, centreAndRightAreInTheBox) {
    TextStyle style = boxStyle(200.0, 100.0);
    style.align = 0.5;
    const TextLayout centred = curvy::layoutText("hi", style);
    EXPECT_NEAR(centred.lines[0].left + centred.lines[0].width / 2.0, 100.0, 1e-6);
    style.align = 1.0;
    const TextLayout right = curvy::layoutText("hi", style);
    EXPECT_NEAR(right.lines[0].left + right.lines[0].width, 200.0, 1e-6);
}

TEST(AreaTextLayoutTest, linesBelowTheBoxOverflow) {
    const TextLayout all = curvy::layoutText(kWords, boxStyle(100.0, 1000.0));
    const TextLayout some = curvy::layoutText(kWords, boxStyle(100.0, 50.0));
    EXPECT_EQ(some.lines.size(), all.lines.size());
    EXPECT_TRUE(some.overflows());
    EXPECT_GE(some.shown, 1u);
    EXPECT_LT(some.shown, some.lines.size());
}

TEST(AreaTextLayoutTest, anEmptyTextHasOneLine) {
    for (const TextStyle& style : {pointStyle(), boxStyle(100.0, 100.0)}) {
        const TextLayout layout = curvy::layoutText("", style);
        ASSERT_EQ(layout.lines.size(), 1u);
        EXPECT_FALSE(layout.overflows());
        const BLBox caret = TextCarets(layout).caretAt(0);
        EXPECT_NEAR(caret.x0, 0.0, 1e-6);
        EXPECT_GT(caret.y1, caret.y0);
    }
    EXPECT_EQ(curvy::layoutText("a\n", pointStyle()).lines.size(), 2u);
}

TEST(TextCaretsTest, theCaretIsBetweenTheGlyphsAndAPointFindsItAgain) {
    const TextLayout layout = curvy::layoutText("Wave\nat sea", pointStyle());
    const TextCarets carets(layout);
    ASSERT_EQ(carets.lineCount(), 2u);
    for (const curvy::LaidGlyph& glyph : layout.glyphs) {
        EXPECT_NEAR(carets.caretAt(glyph.character).x0, glyph.x, 1e-6);
    }
    for (std::size_t i = 0; i <= 11; ++i) {
        const BLBox at = carets.caretAt(i);
        EXPECT_EQ(carets.characterAt(BLPoint(at.x0, (at.y0 + at.y1) / 2.0)), i);
    }
    EXPECT_EQ(carets.lineAt(4), 0u) << "before the line break";
    EXPECT_EQ(carets.lineAt(5), 1u);
    EXPECT_EQ(carets.endOfLine(0), 4u);
    EXPECT_EQ(carets.startOfLine(1), 5u);
    EXPECT_EQ(carets.characterAt(BLPoint(-50.0, -500.0)), 0u);
    EXPECT_EQ(carets.characterAt(BLPoint(5000.0, 5000.0)), 11u);
    EXPECT_EQ(carets.boxes(2, 7).size(), 2u);
    EXPECT_TRUE(carets.boxes(3, 3).empty());
}

TEST(TextCaretsTest, kerningOverridesMoveTheCaretToo) {
    const TextLayout plain = curvy::layoutText("abcd", pointStyle());
    const TextLayout kerned = curvy::layoutText("abcd", pointStyle(), {{2, 500.0}});
    EXPECT_NEAR(TextCarets(kerned).caretAt(1).x0, TextCarets(plain).caretAt(1).x0, 1e-6);
    EXPECT_NEAR(TextCarets(kerned).caretAt(4).x0, TextCarets(plain).caretAt(4).x0 + 10.0, 1e-6);
}

TEST(TextCaretsTest, aWrappedLinesEndAndTheNextOnesStart) {
    const TextLayout layout = curvy::layoutText(kWords, boxStyle(100.0, 1000.0));
    const TextCarets carets(layout);
    ASSERT_GT(carets.lineCount(), 1u);
    EXPECT_EQ(carets.endOfLine(0), layout.lines[0].end - 1) << "before the space";
    EXPECT_EQ(carets.lineAt(carets.endOfLine(0)), 0u);
    EXPECT_EQ(carets.lineAt(layout.lines[1].first), 1u);
    EXPECT_NEAR(carets.caretAt(layout.lines[1].first).x0, 0.0, 1e-6);
}

TEST(TextCaretsTest, hebrewRunsFromTheRight) {
    const TextLayout layout = curvy::layoutText("\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", pointStyle());
    const TextCarets carets(layout);
    EXPECT_GT(carets.caretAt(0).x0, carets.caretAt(1).x0);
    EXPECT_GT(carets.caretAt(1).x0, carets.caretAt(4).x0);
}

TEST(TextKerningTest, anEditMovesTheOverridesBehindItAndDropsThoseItSplits) {
    const KerningOverrides before = {{1, -10.0}, {3, 20.0}, {6, 30.0}};
    EXPECT_EQ(curvy::kerningAfterEdit(before, 4, 0, 2), (KerningOverrides{{1, -10.0}, {3, 20.0}, {8, 30.0}}));
    EXPECT_EQ(curvy::kerningAfterEdit(before, 3, 0, 1), (KerningOverrides{{1, -10.0}, {7, 30.0}})) << "typed into the pair";
    EXPECT_EQ(curvy::kerningAfterEdit(before, 2, 2, 0), (KerningOverrides{{1, -10.0}, {4, 30.0}}));
    EXPECT_EQ(curvy::kerningAfterEdit(before, 0, 7, 0), KerningOverrides());
}

TEST(TextKerningTest, betweenTwoTextsTheEditIsWhatTheyDoNotShare) {
    const KerningOverrides pair = {{1, -40.0}};   // A|V of AVATAR
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "Big AVATAR"), (KerningOverrides{{5, -40.0}}));
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "AVATARS"), pair);
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "AVOCET"), pair) << "it still begins with AV";
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "A VATAR"), KerningOverrides()) << "typed into the pair";
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "Hello"), KerningOverrides());
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", ""), KerningOverrides());
    EXPECT_EQ(curvy::kerningAfterChange({{5, -40.0}}, "Big AVATAR", "AVATAR"), pair);
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AVATAR", "AVATAR"), pair);
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AV", "AAV"), (KerningOverrides{{2, -40.0}})) << "an A beside an A: A and V stay a pair";
    EXPECT_EQ(curvy::kerningAfterChange({{2, -40.0}}, "AAV", "AV"), pair);
    EXPECT_EQ(curvy::kerningAfterChange(pair, "AV", "\xF0\x9F\x98\x80\xC3\xA9" "AV"), (KerningOverrides{{3, -40.0}})) << "characters, not bytes";
}

TEST_F(AreaTextTest, onlyTheLinesThatFitAreDrawn) {
    const NodeRef text = add(kWords, 100.0f, 50.0f, BLSize(100.0, 50.0));
    ASSERT_TRUE(document_.isAreaText(text));
    const TextLayout layout = curvy::textLayoutOf(document_.node(document_.textNodeOf(text)));
    ASSERT_TRUE(layout.overflows());
    const auto shown = std::size_t(std::count_if(layout.glyphs.begin(), layout.glyphs.end(), [&](const curvy::LaidGlyph& g) { return g.line < layout.shown; }));
    EXPECT_EQ(document_.cook(document_.textNodeOf(text))->pointCount(), shown);
    EXPECT_FALSE(document_.isAreaText(add("point", 10.0f, 300.0f)));
}

TEST_F(AreaTextTest, aTextIsFoundByItsLinesAndAnAreaByItsBox) {
    const NodeRef point = add("Hello", 50.0f, 100.0f);
    const NodeRef area = add("x", 300.0f, 50.0f, BLSize(200.0, 100.0));
    EXPECT_EQ(document_.texts(), (std::vector<NodeRef>{point, area}));
    EXPECT_EQ(document_.textAt(BLPoint(60.0, 95.0), 1.0), point);
    EXPECT_EQ(document_.textAt(BLPoint(60.0, 200.0), 1.0), curvy::kNoNode);
    EXPECT_EQ(document_.textAt(BLPoint(480.0, 140.0), 1.0), area) << "empty places in the box too";
    document_.setObjectLocked(layer_, true);
    EXPECT_EQ(document_.textAt(BLPoint(480.0, 140.0), 1.0), curvy::kNoNode);
}

TEST_F(AreaTextTest, theBoxResizesLiveAsOneStepAndWrapsAgain) {
    const NodeRef text = add(kWords, 100.0f, 50.0f, BLSize(100.0, 300.0));
    const auto lines = [&] { return curvy::textLayoutOf(document_.node(document_.textNodeOf(text))).lines.size(); };
    const std::size_t before = lines();
    const auto graph = document_.snapshotGraph();
    const std::size_t steps = document_.undoStack().depth();
    document_.setTextBoxLive(text, BLBox(-20.0, 10.0, 280.0, 200.0));
    EXPECT_EQ(document_.undoStack().depth(), steps);
    EXPECT_LT(lines(), before);
    const jitnodes::Node& inner = document_.node(document_.textNodeOf(text));
    EXPECT_NEAR(inner.getFloat("x"), 80.0f, 1e-3f);
    EXPECT_NEAR(inner.getFloat("y"), 60.0f, 1e-3f);
    EXPECT_NEAR(inner.getFloat("width"), 300.0f, 1e-3f);
    EXPECT_NEAR(inner.getFloat("height"), 190.0f, 1e-3f);
    document_.commitGraphEdit(graph, "Resize Text Box");
    EXPECT_EQ(document_.undoStack().depth(), steps + 1);
    document_.undoStack().undo();
    EXPECT_EQ(lines(), before);
}
