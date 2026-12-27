#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textcaret.h"
#include "curvy/document/textnode.h"
#include "curvy/services/scrubset.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/tools/texttool.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/workspace/scrubdesigner.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace newui;
using curvy::KerningOverrides;
using curvy::NodeRef;
using curvy::ScrubEntry;
using curvy::ScrubParts;
using curvy::ShapePart;
using curvy::TextCarets;
using curvy::TextLayout;
using Style = curvy::TextStyle;

// TX-13: kerning, spacing and fonts on the canvas.
namespace {

    Style plainStyle(double size = 100.0) {
        Style style;
        style.font = curvy::textfonts::available("Arial") ? "Arial" : curvy::textfonts::substitute();
        style.size = size;
        return style;
    }

    // "AVATAR" in 100 point Arial at (100, 300), and the Select tool.
    class TextScrubTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Texts", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            text_ = add("AVATAR", 100.0f, 300.0f);
            frame_.rootView().setFocusedSubView(&canvas());
        }

        NodeRef add(const std::string& text, float x, float y, const std::optional<BLSize>& box = std::nullopt) {
            curvy::SketchDocument::PathLook look;
            look.hasFill = true;
            look.hasStroke = false;
            return document().addText(layer_, text, x, y, plainStyle().font, 100.0f, look, "", box);
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::CanvasInputController& controller() { return window().canvasInput(); }
        curvy::SelectScrub& scrub() { return controller().selectTool().scrub(); }
        curvy::TextEditor& editor() { return controller().textTool().editor(); }
        const jitnodes::Node& inner() { return document().node(document().textNodeOf(text_)); }
        TextCarets carets() { return TextCarets(curvy::textLayoutOf(inner())); }
        double kerning(std::size_t character) { return curvy::kerningAt(document().textKerning(text_), character); }

        Point at(double x, double y) {
            const auto [dx, dy] = document().textToDocument(text_).apply(x, y);
            const BLPoint p = canvas().toView(BLPoint(dx, dy));
            return Point(float(p.x), float(p.y));
        }
        Point gapAt(std::size_t character, double above = 40.0) { return at(carets().gapOf(character)->x, -above); }
        Point letterAt(std::size_t index) {
            const BLBox box = carets().letters().at(index).box;
            return at((box.x0 + box.x1) / 2.0, -30.0);
        }
        void moveTo(const Point& pt, std::uint32_t buttons = 0, std::uint32_t keys = 0) { controller().mouseMoved(pt, buttons, keys); }
        void restOn(const Point& pt) {
            moveTo(pt);
            scrub().settle();
        }
        bool keyDown(std::uint32_t vk, std::uint32_t mask = 0) { return canvas().filterKey(mask, vk); }
        void keyUp(std::uint32_t vk) { controller().keyUp(vk); }
        bool key(std::uint32_t vk, std::uint32_t mask = 0) {
            return UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), mask, vk) ||
                   canvas().onKeyFilter.syncCallFirst(canvas(), mask, vk).handled();
        }
        // Holds a key at a point and moves this many pixels right.
        void scrubBy(const Point& from, std::uint32_t vk, float dx, std::uint32_t keys = 0) {
            restOn(from);
            ASSERT_TRUE(keyDown(vk));
            ASSERT_TRUE(scrub().scrubbing());
            moveTo(Point(from.x + dx, from.y), 0, keys);
            keyUp(vk);
        }
        std::string chipKeys() {
            std::string keys;
            for (const ScrubEntry& entry : scrub().entries()) {
                keys += entry.key;
            }
            return keys;
        }
        void selectText() { window().graph().selectionModel().set(document().outlineNodeOf(document().textNodeOf(text_))); }

        PenState pen_;
        NodeRef layer_;
        NodeRef text_;
    };

}

// ---- The layout ----

TEST(TextGapsTest, everyGapIsBetweenItsLettersAndOverridesWidenIt) {
    const TextCarets plain(curvy::layoutText("AVA", plainStyle()));
    ASSERT_EQ(plain.gaps().size(), 2u);
    ASSERT_EQ(plain.letters().size(), 3u);
    EXPECT_EQ(plain.gaps()[0].character, 1u);
    EXPECT_EQ(plain.gaps()[0].left, 0u);
    EXPECT_EQ(plain.gaps()[0].right, 1u);
    EXPECT_NEAR(plain.gaps()[0].x, plain.letters()[1].box.x0, 1e-9);

    const TextCarets kerned(curvy::layoutText("AVA", plainStyle(), {{1, 200.0}}));
    EXPECT_NEAR(kerned.gaps()[0].space, 20.0, 1e-9);
    EXPECT_NEAR(kerned.gaps()[0].x, plain.gaps()[0].x + 10.0, 1e-6) << "the middle of the wider gap";
    EXPECT_NEAR(kerned.letters()[2].box.x0, plain.letters()[2].box.x0 + 20.0, 1e-6);
    EXPECT_NEAR(kerned.letters()[2].moved, 20.0, 1e-6);
}

TEST(TextGapsTest, aPointFindsAGapNearItsMiddleAndALetterElsewhere) {
    const TextCarets carets(curvy::layoutText("AVA\nHi", plainStyle()));
    const TextCarets::Gap& gap = carets.gaps()[1];
    ASSERT_NE(carets.gapAt(BLPoint(gap.x + 5.0, -30.0), 7.0), nullptr);
    EXPECT_EQ(carets.gapAt(BLPoint(gap.x + 5.0, -30.0), 7.0)->character, 2u);
    EXPECT_EQ(carets.gapAt(BLPoint(gap.x + 8.0, -30.0), 7.0), nullptr);
    EXPECT_EQ(carets.letterAt(BLPoint(gap.x + 8.0, -30.0))->first, 2u);
    EXPECT_EQ(carets.letterAt(BLPoint(-20.0, -30.0)), nullptr);
    EXPECT_EQ(carets.gapAt(BLPoint(gap.x, 400.0), 7.0), nullptr) << "below the text";
    // A narrow letter keeps its middle for itself.
    const auto narrow = std::find_if(carets.letters().begin(), carets.letters().end(), [](const TextCarets::Letter& each) { return each.first == 5; });
    ASSERT_NE(narrow, carets.letters().end());
    const BLPoint middle((narrow->box.x0 + narrow->box.x1) / 2.0, 100.0);
    EXPECT_EQ(carets.gapAt(middle, 100.0 / 6.0), nullptr);
    EXPECT_EQ(carets.letterAt(middle)->first, 5u);
}

TEST(TextGapsTest, theCaretsGapAndNoneAtALinesEnds) {
    const TextCarets carets(curvy::layoutText("AV\nTo", plainStyle()));
    EXPECT_EQ(carets.gapAtCaret(0), nullptr);
    ASSERT_NE(carets.gapAtCaret(1), nullptr);
    EXPECT_EQ(carets.gapAtCaret(1)->character, 1u);
    EXPECT_EQ(carets.gapAtCaret(2), nullptr);
    EXPECT_EQ(carets.gapAtCaret(3), nullptr);
    ASSERT_NE(carets.gapAtCaret(4), nullptr);
    EXPECT_EQ(carets.gapAtCaret(5), nullptr);
}

TEST(TextGapsTest, hebrewGapsBelongToTheLetterOnTheirRight) {
    const TextCarets carets(curvy::layoutText("\xD7\xA9\xD7\x9C\xD7\x95", plainStyle()));   // three letters, the first drawn rightmost
    ASSERT_EQ(carets.gaps().size(), 2u);
    EXPECT_EQ(carets.gaps()[0].left, 2u);
    EXPECT_EQ(carets.gaps()[0].right, 1u);
    EXPECT_EQ(carets.gaps()[0].character, 1u);
    EXPECT_EQ(carets.gapAtCaret(2)->character, 1u);
}

TEST(TextGapsTest, aWrappedLinesTrailingSpaceHasNoGap) {
    Style style = plainStyle(20.0);
    style.area = true;
    style.width = 60.0;
    style.height = 200.0;
    const TextLayout layout = curvy::layoutText("one two three", style);
    ASSERT_GT(layout.lines.size(), 1u);
    const TextCarets carets(layout);
    for (const TextCarets::Gap& gap : carets.gaps()) {
        EXPECT_LT(gap.right, layout.lines[gap.line].filled);
    }
}

TEST(TextGapsTest, labelsNameThePair) {
    const TextCarets carets(curvy::layoutText("A V", plainStyle()));
    EXPECT_EQ(curvy::kerningPair("A V", carets.gaps()[0]), "A|\xE2\x90\xA3");
    EXPECT_EQ(curvy::kerningLabel("A V", carets.gaps()[1], -40.0), "\xE2\x90\xA3|V \xE2\x88\x92" "40");
    EXPECT_EQ(curvy::kerningLabel("A V", carets.gaps()[1], 20.0), "\xE2\x90\xA3|V +20");
}

TEST(TextKerningTest, oneGapsKerningIsReadSetAndTakenOut) {
    KerningOverrides kerning = curvy::kerningWith({}, 3, 20.4);
    kerning = curvy::kerningWith(kerning, 1, -40.0);
    EXPECT_EQ(curvy::kerningToText(kerning), "1:-40,3:20");
    EXPECT_EQ(curvy::kerningAt(kerning, 3), 20.0);
    EXPECT_EQ(curvy::kerningAt(kerning, 2), 0.0);
    EXPECT_EQ(curvy::kerningToText(curvy::kerningWith(kerning, 1, 0.0)), "3:20");
}

TEST(TextLayoutTest, theBaselineShiftRaisesTheLinesWithoutChangingWhatFits) {
    Style style = plainStyle(20.0);
    style.area = true;
    style.width = 200.0;
    style.height = 30.0;
    const TextLayout plain = curvy::layoutText("one\ntwo", style);
    style.baseline = -15.0;
    const TextLayout shifted = curvy::layoutText("one\ntwo", style);
    EXPECT_NEAR(shifted.lines[0].baseline, plain.lines[0].baseline + 15.0, 1e-9);
    EXPECT_NEAR(shifted.glyphs[0].y, plain.glyphs[0].y + 15.0, 1e-9);
    EXPECT_EQ(shifted.shown, plain.shown);
    EXPECT_GT(plain.capHeight, plain.xHeight);
    EXPECT_GT(plain.xHeight, 0.0);
}

TEST(TextFontsTest, familiesAreSortedOnceEachWithoutTheirBoldAndItalic) {
    const std::vector<std::string>& families = curvy::textfonts::families();
    ASSERT_FALSE(families.empty());
    EXPECT_EQ(std::count(families.begin(), families.end(), std::string("Arial Bold")), 0);
    if (curvy::textfonts::available("Arial")) {
        EXPECT_EQ(std::count(families.begin(), families.end(), std::string("Arial")), 1);
    }
    for (const std::string& family : families) {
        EXPECT_TRUE(curvy::textfonts::available(family)) << family;
    }
}

// ---- The entries ----

TEST(ScrubPartsTest, whatShowsWhere) {
    EXPECT_TRUE(curvy::scrubShowsOn(ScrubParts::Text, ShapePart::Gap));
    EXPECT_TRUE(curvy::scrubShowsOn(ScrubParts::Text, ShapePart::Glyph));
    EXPECT_FALSE(curvy::scrubShowsOn(ScrubParts::Text, ShapePart::Fill));
    EXPECT_TRUE(curvy::scrubShowsOn(ScrubParts::Fill, ShapePart::Glyph));
    EXPECT_FALSE(curvy::scrubShowsOn(ScrubParts::Outline, ShapePart::Glyph));
    EXPECT_FALSE(curvy::scrubShowsOn(ScrubParts::Both, ShapePart::Gap));
    EXPECT_FALSE(curvy::scrubPartsMeet(ScrubParts::Gap, ScrubParts::Glyph));
    EXPECT_TRUE(curvy::scrubPartsMeet(ScrubParts::Text, ScrubParts::Glyph));
    for (const char* name : {"outline", "fill", "both", "gap", "glyph", "text"}) {
        ASSERT_TRUE(curvy::scrubPartsNamed(name).has_value());
        EXPECT_STREQ(curvy::scrubPartsName(*curvy::scrubPartsNamed(name)), name);
    }
    EXPECT_FALSE(curvy::scrubPartsNamed("letter").has_value());
}

TEST(ScrubSetTextTest, aGapAndALetterMayShareAKeyButTwoOfALetterMayNot) {
    curvy::registerTextNodes();
    curvy::ScrubSet set(jitnodes::NodeRegistry::instance());
    set.fromText(R"({ version: 1, types: { curvyText: [
        { key: "K", param: "kerning", part: "gap" }, { key: "K", param: "tracking", part: "glyph" }, { key: "K", param: "size", part: "text" },
        { key: "J", param: "text" } ] } })");
    ASSERT_NE(set.entries("curvyText"), nullptr);
    EXPECT_EQ(set.entries("curvyText")->size(), 2u);
    EXPECT_EQ(set.problems().size(), 2u);
    const std::vector<std::string> ids = set.availableIds("curvyText");
    EXPECT_EQ(std::count(ids.begin(), ids.end(), std::string("font")), 1);
    EXPECT_EQ(std::count(ids.begin(), ids.end(), std::string("kerning")), 0);
}

// ---- On the canvas ----

TEST_F(TextScrubTest, theGapAndTheLetterShowTheirKeys) {
    restOn(gapAt(1));
    ASSERT_TRUE(scrub().chipShown());
    EXPECT_EQ(scrub().part(), ShapePart::Gap);
    EXPECT_EQ(scrub().textTarget(), text_);
    EXPECT_EQ(scrub().character(), 1u);
    EXPECT_EQ(chipKeys(), "KYB");

    restOn(letterAt(2));
    ASSERT_TRUE(scrub().chipShown());
    EXPECT_EQ(scrub().part(), ShapePart::Glyph);
    EXPECT_EQ(scrub().character(), 2u);
    EXPECT_EQ(chipKeys(), "YKLENFOHB");

    moveTo(letterAt(3));
    EXPECT_TRUE(scrub().chipShown()) << "the chip stays from letter to letter";
    EXPECT_EQ(scrub().character(), 3u);
}

TEST_F(TextScrubTest, kOnAGapKernsThatPairAsOneStep) {
    const std::size_t steps = document().undoStack().depth();
    scrubBy(gapAt(2), vkLetterK, 20.0f);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Scrub Kerning");
    EXPECT_EQ(kerning(2), 60.0);
    EXPECT_EQ(document().textKerning(text_).size(), 1u);
    EXPECT_TRUE(scrub().flash().shown());
    EXPECT_EQ(scrub().flash().character(), 2u);
    document().undoStack().undo();
    EXPECT_TRUE(document().textKerning(text_).empty());
}

TEST_F(TextScrubTest, escapePutsTheKerningBack) {
    const std::size_t steps = document().undoStack().depth();
    const Point from = gapAt(2);
    restOn(from);
    ASSERT_TRUE(keyDown(vkLetterK));
    moveTo(Point(from.x + 30.0f, from.y));
    EXPECT_NE(kerning(2), 0.0);
    keyDown(vkEscape);
    EXPECT_EQ(kerning(2), 0.0);
    EXPECT_EQ(document().undoStack().depth(), steps);
    keyUp(vkLetterK);
}

TEST_F(TextScrubTest, theOtherKeysChangeTheTextsValues) {
    scrubBy(letterAt(0), vkLetterK, 10.0f);
    EXPECT_NEAR(inner().getFloat("tracking"), 30.0f, 1e-3f);
    scrubBy(letterAt(0), vkLetterY, 1.0f, kmShift);
    EXPECT_NEAR(inner().getFloat("size"), 96.0f, 1e-3f) << "Shift goes to common sizes";
    scrubBy(gapAt(1), vkLetterB, 25.0f);
    EXPECT_NEAR(inner().getFloat("baseline"), 5.0f, 0.21f);
}

TEST_F(TextScrubTest, leadingSaysThatItNeedsTwoLines) {
    const std::size_t steps = document().undoStack().depth();
    restOn(letterAt(0));
    EXPECT_TRUE(keyDown(vkLetterL));
    EXPECT_FALSE(scrub().scrubbing());
    EXPECT_EQ(document().undoStack().depth(), steps);
    scrub().hide();
    document().setGraphString(document().textNodeOf(text_), "text", "AVATAR\nTo");
    scrubBy(letterAt(0), vkLetterL, 30.0f);
    EXPECT_NEAR(inner().getFloat("leading"), 1.5f, 0.02f);
}

TEST_F(TextScrubTest, holdingFStepsThroughTheFontsAndATapIsTheKeysOwnCommand) {
    const std::vector<std::string>& families = curvy::textfonts::families();
    if (families.size() < 3) {
        GTEST_SKIP() << "too few fonts";
    }
    const std::string before = inner().getString("font");
    const auto found = std::find(families.begin(), families.end(), before);
    const bool atEnd = found == families.end() || std::next(found) == families.end();
    scrubBy(letterAt(0), vkLetterF, atEnd ? -20.0f : 20.0f);
    EXPECT_NE(inner().getString("font"), before);
    EXPECT_EQ(document().undoStack().undoDescription(), "Scrub Font");

    document().addCamera(document().activeArtboard(), "Camera");
    ASSERT_TRUE(document().activeCamera().valid());
    const std::string font = inner().getString("font");
    const std::size_t steps = document().undoStack().depth();
    restOn(letterAt(0));
    ASSERT_TRUE(keyDown(vkLetterF));
    keyUp(vkLetterF);
    EXPECT_EQ(controller().tools().current()->id(), "focus");
    EXPECT_EQ(inner().getString("font"), font);
    EXPECT_EQ(document().undoStack().depth(), steps);
}

TEST_F(TextScrubTest, whatLiesOnATextIsScrubbedInstead) {
    const NodeRef circle = document().addCircle(layer_, 130.0f, 270.0f, 60.0f, Color(1.0f, 0.0f, 0.0f, 1.0f));
    restOn(letterAt(0));
    EXPECT_FALSE(scrub().textTarget().valid());
    EXPECT_EQ(scrub().part(), ShapePart::Fill);
    document().removeItems({document().itemOf(circle)});
    restOn(letterAt(0));
    EXPECT_EQ(scrub().textTarget(), text_);
}

TEST_F(TextScrubTest, aStrokedLettersStrokeIsItsOutline) {
    const NodeRef node = document().textNodeOf(text_);
    document().setShapesColor({node}, curvy::SketchDocument::LookKind::Stroke, Color(0.0f, 0.0f, 0.0f, 1.0f));
    const auto keysOn = [&](ShapePart part) {
        std::string keys;
        for (const ScrubEntry& entry : curvy::scrubEntries(document(), node, part)) {
            keys += entry.key;
        }
        return keys;
    };
    EXPECT_EQ(keysOn(ShapePart::Outline), "OHW");
    EXPECT_EQ(keysOn(ShapePart::Glyph), "YKLENFOHB");
    document().setShapesColor({node}, curvy::SketchDocument::LookKind::Fill, std::nullopt);
    EXPECT_EQ(keysOn(ShapePart::Glyph), "YKLENFOHW") << "without a fill a letter has its stroke's keys";
}

TEST_F(TextScrubTest, everythingPaints) {
    BLImage image(800, 900, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    settings_.showKerning = true;
    settings_.showTypeGuides = true;
    document().setTextKerning(text_, {{1, -40.0}});
    selectText();
    for (const auto& [from, vk] : {std::pair<Point, std::uint32_t>{gapAt(1), vkLetterK}, {letterAt(0), vkLetterY}, {letterAt(1), vkLetterF}}) {
        restOn(from);
        controller().tools().current()->paintOverlay(ctx);
        ASSERT_TRUE(keyDown(vk));
        moveTo(Point(from.x + 25.0f, from.y));
        controller().tools().current()->paintOverlay(ctx);
        keyUp(vk);
        controller().tools().current()->paintOverlay(ctx);
    }
    ctx.end();
}

// ---- The kerning view ----

TEST_F(TextScrubTest, aTickIsDraggedToKernItsPair) {
    selectText();
    const Point off = gapAt(3, -12.0);
    settings_.showKerning = true;
    const std::size_t steps = document().undoStack().depth();
    window().pressed(pen_, off, mbmLeftButton, 0);
    moveTo(Point(off.x + 10.0f, off.y), mbmLeftButton);
    canvas().onMouseUp(canvas(), Point(off.x + 10.0f, off.y), 0, 0);
    EXPECT_NEAR(kerning(3), 100.0 / double(canvas().zoom()), 1.0);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Kern");

    window().pressed(pen_, gapAt(1, -12.0), mbmLeftButton, 0);
    moveTo(Point(gapAt(1).x + 30.0f, off.y), mbmLeftButton);
    EXPECT_NE(kerning(1), 0.0);
    key(vkEscape);
    EXPECT_EQ(kerning(1), 0.0);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
}

// ---- While typing ----

TEST_F(TextScrubTest, altArrowsKernThePairAtTheCaretAndUndoWithTheTyping) {
    window().runCommand("tool.text");
    ASSERT_TRUE(controller().textTool().edit(text_));
    editor().selectInput(newui::text::TextRange(1, 0));
    key(vkRightArrow, kmAlt);
    EXPECT_EQ(kerning(1), 20.0);
    key(vkLeftArrow, kmAlt | kmCtrl);
    EXPECT_EQ(kerning(1), -80.0);
    editor().typed(U'x');
    EXPECT_EQ(inner().getString("text"), "AxVATAR");
    editor().undo();
    EXPECT_EQ(inner().getString("text"), "AVATAR");
    EXPECT_EQ(kerning(1), -80.0);
    editor().undo();
    EXPECT_EQ(kerning(1), 20.0);
    editor().undo();
    EXPECT_EQ(kerning(1), 0.0);
    editor().redo();
    editor().redo();
    EXPECT_EQ(kerning(1), -80.0);
    editor().redo();
    EXPECT_EQ(inner().getString("text"), "AxVATAR");
}

TEST_F(TextScrubTest, altArrowsSpaceASelectionAndDoNothingAtTheTextsStart) {
    window().runCommand("tool.text");
    ASSERT_TRUE(controller().textTool().edit(text_));
    editor().selectInput(newui::text::TextRange(0, 0));
    key(vkRightArrow, kmAlt);
    EXPECT_TRUE(document().textKerning(text_).empty());
    editor().selectInput(newui::text::TextRange(1, 3));
    key(vkRightArrow, kmAlt);
    EXPECT_EQ(curvy::kerningToText(document().textKerning(text_)), "2:20,3:20");
}

// ---- The text ring, its commands and the Node panel's section ----

TEST_F(TextScrubTest, theTextRingOpensOverLettersAndTheGapsBetweenThem) {
    const auto ringAt = [this](const Point& at) {
        window().menu().close();
        moveTo(at);
        window().openRing(false);
        return window().menu().isOpen() ? window().menu().ring().title : std::string();
    };
    EXPECT_EQ(ringAt(letterAt(1)), "Text");
    EXPECT_EQ(document().textsAmong(window().graph().selectionModel().items()), std::vector<NodeRef>{text_});
    const auto& slots = window().menu().ring().slots;
    ASSERT_EQ(slots.size(), 8u);
    EXPECT_TRUE(window().menu().commandEnabled("text.style"));
    EXPECT_FALSE(window().menu().commandEnabled("text.toOutlines"));
    window().graph().selectionModel().clear();
    EXPECT_EQ(ringAt(gapAt(1, 5.0)), "Text");
    EXPECT_FALSE(window().graph().selectionModel().empty());
    EXPECT_EQ(ringAt(at(20.0, 200.0)), "Create");
    window().menu().close();
}

TEST_F(TextScrubTest, theTextCommandsWorkOnEverySelectedTextAsOneStepEach) {
    const NodeRef other = add("Second", 100.0f, 500.0f);
    window().graph().selectionModel().selectNodes({text_, other}, curvy::SelectionModel::Combine::Replace);
    const auto value = [this](const NodeRef& text, const char* name) { return document().node(document().textNodeOf(text)).getFloat(name); };
    const std::size_t steps = document().undoStack().depth();
    window().runCommand("text.style");
    EXPECT_EQ(value(text_, "bold"), 1.0f);
    EXPECT_EQ(value(other, "bold"), 1.0f);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    window().runCommand("text.style");
    EXPECT_EQ(value(text_, "bold"), 0.0f);
    EXPECT_EQ(value(text_, "italic"), 1.0f);
    for (const float align : {1.0f, 2.0f, 0.0f}) {
        window().runCommand("text.align");
        EXPECT_EQ(value(other, "align"), align) << "point text is never justified";
    }
    const auto fill = [this](const NodeRef& text) { return document().shapeColor(document().textNodeOf(text), curvy::SketchDocument::LookKind::Fill); };
    document().setShapesColor({document().textNodeOf(text_)}, curvy::SketchDocument::LookKind::Fill, Color(0.123f, 0.4f, 0.6f, 1.0f));
    window().runCommand("text.fill");
    const curvy::Swatch& first = document().palettes()[document().activePalette()].swatches[0];
    EXPECT_NEAR(fill(other)->r, first.r, 1e-3f);
    window().runCommand("text.fill");
    const curvy::Swatch& second = document().palettes()[document().activePalette()].swatches[1];
    EXPECT_NEAR(fill(text_)->r, second.r, 1e-3f);
    EXPECT_NEAR(fill(other)->g, second.g, 1e-3f);
    document().setTextKerning(text_, {{1, -40.0}});
    document().setTextKerning(other, {{2, 30.0}});
    const std::size_t before = document().undoStack().depth();
    window().runCommand("text.clearKerning");
    EXPECT_TRUE(document().textKerning(text_).empty());
    EXPECT_TRUE(document().textKerning(other).empty());
    EXPECT_EQ(document().undoStack().depth(), before + 1);
}

TEST_F(TextScrubTest, editTypesInTheTextAndGoesBackAfterIt) {
    selectText();
    window().runCommand("text.edit");
    EXPECT_TRUE(editor().active());
    EXPECT_EQ(editor().text(), text_);
    key(vkEscape);
    EXPECT_FALSE(editor().active());
    EXPECT_EQ(controller().tools().current()->id(), "select");
}

TEST_F(TextScrubTest, theViewCommandsSwitchTheSettings) {
    EXPECT_FALSE(settings_.showKerning);
    window().runCommand("view.kerning");
    EXPECT_TRUE(settings_.showKerning);
    window().runCommand("view.typographyGuides");
    EXPECT_TRUE(settings_.showTypeGuides);
    window().runCommand("view.kerning");
    EXPECT_FALSE(settings_.showKerning);
}

TEST_F(TextScrubTest, theNodePanelsPairsFollowAChangeOfTheText) {
    curvy::TextSection& section = window().nodePanel().textSection();
    document().setTextKerning(text_, {{1, -40.0}});
    selectText();
    ASSERT_EQ(section.pairCount(), 1u);
    const std::string pair = section.pairText(0);
    const std::size_t steps = document().undoStack().depth();
    document().setGraphString(document().textNodeOf(text_), "text", "Big AVATAR");
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    EXPECT_EQ(curvy::kerningToText(document().textKerning(text_)), "5:-40");
    EXPECT_EQ(section.pairText(0), pair) << "still A|V";
    document().setGraphString(document().textNodeOf(text_), "text", "Hello");
    EXPECT_EQ(section.pairCount(), 0u);
    window().runCommand("edit.undo");
    window().runCommand("edit.undo");
    EXPECT_EQ(inner().getString("text"), "AVATAR");
    EXPECT_EQ(section.pairText(0), pair);
}

TEST_F(TextScrubTest, typingBesideTheSameLetterKeepsThePairThatWasKerned) {
    document().setTextKerning(text_, {{1, -40.0}});
    window().runCommand("tool.text");
    ASSERT_TRUE(controller().textTool().edit(text_));
    editor().selectInput(newui::text::TextRange(0, 0));
    editor().typed(U'A');
    EXPECT_EQ(inner().getString("text"), "AAVATAR");
    EXPECT_EQ(curvy::kerningToText(document().textKerning(text_)), "2:-40");
    editor().selectInput(newui::text::TextRange(2, 0));
    editor().typed(U'A');
    EXPECT_EQ(document().textKerning(text_).size(), 0u) << "typed between the two, though the text alone does not say so";
    editor().undo();
    editor().undo();
    EXPECT_EQ(curvy::kerningToText(document().textKerning(text_)), "1:-40");
}

TEST_F(TextScrubTest, theNodePanelShowsTheTextsSectionAndEditsIt) {
    curvy::NodePanel& panel = window().nodePanel();
    curvy::TextSection& section = panel.textSection();
    EXPECT_FALSE(section.isVisible());
    document().setTextKerning(text_, {{1, -40.0}, {3, 20.0}});
    selectText();
    ASSERT_TRUE(section.isVisible());
    EXPECT_GT(section.desiredSize().height, 100.0f);
    EXPECT_EQ(section.text(), text_);
    ASSERT_EQ(section.pairCount(), 2u);
    EXPECT_EQ(section.pairText(0), "A|V \xE2\x88\x92" "40");
    EXPECT_EQ(section.pairText(1), "A|T +20");
    EXPECT_EQ(section.missingText(), "");
    panel.setBounds(Rect(0.0f, 0.0f, 260.0f, 300.0f));
    panel.updateLayout();
    ASSERT_TRUE(panel.body().vBar()->isVisible());
    EXPECT_LE(section.bounds().width(), panel.body().bounds().width() - panel.body().vBar()->bounds().width()) << "beside the scroll bar, not under it";
    const std::size_t steps = document().undoStack().depth();
    section.styles().setSelectedIndex(3);
    EXPECT_EQ(inner().getFloat("bold"), 1.0f);
    EXPECT_EQ(inner().getFloat("italic"), 1.0f);
    section.alignments().setSelectedIndex(1);
    EXPECT_EQ(inner().getFloat("align"), 1.0f);
    section.autoKern().setSelectedIndex(0);
    EXPECT_EQ(inner().getFloat("autoKern"), 0.0f);
    section.removePair(0);
    EXPECT_EQ(curvy::kerningToText(document().textKerning(text_)), "3:20");
    EXPECT_EQ(section.pairCount(), 1u);
    section.clearKerning();
    EXPECT_EQ(section.pairCount(), 0u);
    EXPECT_EQ(section.fontButton().text(), inner().getString("font"));
    EXPECT_EQ(document().undoStack().depth(), steps + 5);

    document().setGraphString(document().textNodeOf(text_), "font", "No Such Font");
    EXPECT_EQ(section.missingText(), "No Such Font is not installed");
    EXPECT_EQ(section.fontButton().text(), "No Such Font");

    window().graph().selectionModel().set(document().textNodeOf(text_));
    const auto shown = [&panel](const std::string& param) {
        for (std::size_t row = 0; row < panel.paramCount(); ++row) {
            if (panel.paramCaption(row) == param) {
                return panel.paramValue(row);
            }
        }
        return std::string("no row");
    };
    const std::string before = shown("tracking");
    scrubBy(letterAt(0), vkLetterK, 10.0f);
    EXPECT_NE(shown("tracking"), before) << "the rows follow a scrub on the canvas";

    window().graph().selectionModel().clear();
    EXPECT_FALSE(section.isVisible());
}

// ---- The designer's sample ----

TEST(ScrubSampleTest, aTextTypesSampleIsAWord) {
    TestOwner owner;
    curvy::SketchDocument& sample = *owner.make<curvy::SketchDocument>();
    const NodeRef node = curvy::buildScrubSample(sample, "curvyText");
    ASSERT_TRUE(node.valid());
    EXPECT_EQ(sample.node(node).getString("text"), "Curvy");
    EXPECT_EQ(sample.texts().size(), 1u);
}
