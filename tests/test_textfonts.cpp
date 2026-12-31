#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/textnode.h"
#include "curvy/services/settings.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/panels/documentpanel.h"
#include "curvy/ui/panels/fontcard.h"
#include "curvy/ui/panels/fontstab.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/tools/texttool.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/assetDefinition.h>
#include <jitnodes/graph/assetLibrary.h>

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace newui;
using curvy::FontCard;
using curvy::FontFilter;
using curvy::NodeRef;
using curvy::SketchDocument;
using curvy::TextAxis;
using curvy::TextLayout;
using Style = curvy::TextStyle;
namespace textfonts = curvy::textfonts;

// TX-14: fonts by kind, variable fonts, the font card and the document's fonts.
namespace {

    // Installed with Windows: weight and width axes.
    constexpr const char* kVariable = "Bahnschrift";

    Style styleOf(const std::string& font) {
        Style style;
        style.font = font;
        style.size = 100.0;
        return style;
    }

    // How much ink the glyphs of a text have: the area inside its outlines.
    double inkOf(const std::string& text, const Style& style) {
        const TextLayout layout = curvy::layoutText(text, style);
        double ink = 0.0;
        for (const curvy::LaidGlyph& glyph : layout.glyphs) {
            const auto outline = textfonts::outline(layout.faces.at(glyph.face), glyph.id);
            double area = 0.0;
            for (std::size_t i = 1; i < outline->points.size(); ++i) {
                area += double(outline->points[i - 1].x) * double(outline->points[i].y) - double(outline->points[i].x) * double(outline->points[i - 1].y);
            }
            ink += std::fabs(area) / 2.0;
        }
        return ink;
    }

    double widthOf(const std::string& text, const Style& style) {
        double width = 0.0;
        for (const curvy::LaidGlyph& glyph : curvy::layoutText(text, style).glyphs) {
            width += glyph.advance;
        }
        return width;
    }

    std::optional<TextAxis> axisOf(const Style& style, const std::string& tag) {
        for (const TextAxis& axis : textfonts::axes(style)) {
            if (axis.tag == tag) {
                return axis;
            }
        }
        return std::nullopt;
    }

    std::string plainFont() { return textfonts::available("Arial") ? "Arial" : textfonts::substitute(); }

    // Two texts, "AVATAR" (selected) in Arial and "Second" in the font "No Such Font".
    class FontCardTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Texts", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            first_ = add("AVATAR", 200.0f, plainFont());
            second_ = add("Second", 400.0f, "No Such Font");
            selection().set(document().outlineNodeOf(document().textNodeOf(first_)));
            frame_.rootView().setFocusedSubView(&window().canvas());
            if (textfonts::families().size() < 8) {
                GTEST_SKIP() << "too few fonts";
            }
        }

        NodeRef add(const std::string& text, float y, const std::string& font) {
            SketchDocument::PathLook look;
            look.hasFill = true;
            look.hasStroke = false;
            return document().addText(layer_, text, 40.0f, y, font, 60.0f, look);
        }

        SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        FontCard& card() { return window().fontCard(); }
        std::string fontOf(const NodeRef& text) { return document().node(document().textNodeOf(text)).getString("font"); }
        std::size_t steps() { return document().undoStack().depth(); }
        void open() {
            window().runCommand("text.font");
            ASSERT_TRUE(card().isOpen());
        }

        NodeRef layer_, first_, second_;
    };

}

// ---- Fonts ----

TEST(FontKindsTest, theFontsSayWhatTheyAre) {
    using textfonts::Kind;
    const std::pair<const char*, Kind> known[] = {
        {"Arial", Kind::Sans},      {"Segoe UI", Kind::Sans}, {"Times New Roman", Kind::Serif}, {"Georgia", Kind::Serif},   {"Consolas", Kind::Mono},
        {"Courier New", Kind::Mono}, {"Cascadia Code", Kind::Mono}, {"Segoe Script", Kind::Script}, {"Wingdings", Kind::Symbol},
    };
    for (const auto& [family, kind] : known) {
        if (textfonts::available(family)) {
            EXPECT_EQ(int(textfonts::kind(family)), int(kind)) << family;
        }
    }
    EXPECT_EQ(int(textfonts::kind("No Such Font")), int(Kind::Other));
}

TEST(FontKindsTest, aFamilyRegisteredOnlyAsRegularIsListed) {
    if (!textfonts::available("Cascadia Code")) {
        GTEST_SKIP() << "no Cascadia Code";
    }
    const std::vector<std::string>& families = textfonts::families();
    EXPECT_EQ(std::count(families.begin(), families.end(), std::string("Cascadia Code")), 1);
    EXPECT_EQ(std::count(families.begin(), families.end(), std::string("Cascadia Code Regular")), 0);
}

TEST(VariableFontsTest, axisValuesGoThroughTheirText) {
    const curvy::AxisValues values = curvy::axisValuesFromText("GRAD:80,junk,CASL:0.5,GRAD:90,:3,ABCD:x");
    EXPECT_EQ(curvy::axisValuesFromText(curvy::axisValuesToText(values)), values);
    ASSERT_EQ(values.size(), 2u);
    EXPECT_EQ(values[0].first, "CASL");
    EXPECT_DOUBLE_EQ(values[0].second, 0.5);
    EXPECT_EQ(values[1].first, "GRAD");
    EXPECT_TRUE(curvy::axisValuesFromText("").empty());
    EXPECT_EQ(curvy::axisValuesToText({}), "");
}

TEST(VariableFontsTest, weightAndWidthChangeTheLettersAndStayInTheFontsRange) {
    if (!textfonts::available(kVariable)) {
        GTEST_SKIP() << "no variable font";
    }
    Style style = styleOf(kVariable);
    EXPECT_TRUE(textfonts::variable(kVariable));
    const std::optional<TextAxis> weight = axisOf(style, "wght");
    ASSERT_TRUE(weight.has_value());
    ASSERT_TRUE(axisOf(style, "wdth").has_value());
    const double regular = inkOf("HHH", style), wide = widthOf("HHH", style);
    style.weight = weight->highest;
    EXPECT_GT(inkOf("HHH", style), regular * 1.2);
    const double heaviest = inkOf("HHH", style);
    style.weight = 5000.0;
    EXPECT_DOUBLE_EQ(textfonts::axisValue(style, *weight), weight->highest);
    EXPECT_NEAR(inkOf("HHH", style), heaviest, 1e-6);
    style.weight = weight->lowest;
    EXPECT_LT(inkOf("HHH", style), regular);
    style.weight = 400.0;
    style.fontWidth = 75.0;
    EXPECT_LT(widthOf("HHH", style), wide * 0.95);
    style.fontWidth = 100.0;
    EXPECT_NEAR(inkOf("HHH", style), regular, 1e-6) << "back to the standard outlines";
}

TEST(VariableFontsTest, boldIsTheVariableFontsOwnWeight) {
    if (!textfonts::available(kVariable)) {
        GTEST_SKIP() << "no variable font";
    }
    Style style = styleOf(kVariable);
    style.weight = curvy::kBoldWeight;
    const double heavy = inkOf("HHH", style);
    style.weight = 400.0;
    style.bold = true;
    EXPECT_DOUBLE_EQ(curvy::weightOf(style), curvy::kBoldWeight);
    EXPECT_NEAR(inkOf("HHH", style), heavy, 1e-6);
}

TEST(VariableFontsTest, anotherFontTakesNoNotice) {
    Style style = styleOf(plainFont());
    if (textfonts::variable(style.font)) {
        GTEST_SKIP() << "the plain font is variable";
    }
    EXPECT_TRUE(textfonts::axes(style).empty());
    const double before = inkOf("AV", style);
    style.weight = 700.0;
    style.fontWidth = 75.0;
    style.axes = {{"GRAD", 80.0}};
    EXPECT_NEAR(inkOf("AV", style), before, 1e-9);
}

// ---- The document's fonts ----

TEST(DocumentFontsTest, usedFontsAreCountedAndReplacedInOneStep) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Fonts", 300.0f, 200.0f);
    const NodeRef layer = document.addLayer();
    SketchDocument::PathLook look;
    look.hasFill = true;
    const auto add = [&](const std::string& font) { return document.addText(layer, "x", 10.0f, 50.0f, font, 20.0f, look); };
    const NodeRef a = add("Missing One"), b = add(plainFont()), c = add("Missing One");
    const std::vector<SketchDocument::UsedFont> used = document.usedFonts();
    ASSERT_EQ(used.size(), 2u);
    const auto missing = std::find_if(used.begin(), used.end(), [](const auto& each) { return !each.installed; });
    ASSERT_NE(missing, used.end());
    EXPECT_EQ(missing->name, "Missing One");
    EXPECT_EQ(missing->texts, 2u);
    EXPECT_EQ(missing->inAssets, 0u);
    EXPECT_EQ(document.missingFonts(), std::vector<std::string>{"Missing One"});
    const std::size_t steps = document.undoStack().depth();
    EXPECT_EQ(document.replaceFont("Missing One", "Georgia"), 2u);
    EXPECT_EQ(document.node(document.textNodeOf(a)).getString("font"), "Georgia");
    EXPECT_EQ(document.node(document.textNodeOf(c)).getString("font"), "Georgia");
    EXPECT_EQ(document.node(document.textNodeOf(b)).getString("font"), plainFont());
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    EXPECT_EQ(document.undoStack().undoDescription(), "Replace Font");
    EXPECT_EQ(document.replaceFont("Nobody Uses This", "Georgia"), 0u);
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    document.undoStack().undo();
    EXPECT_EQ(document.missingFonts(), std::vector<std::string>{"Missing One"});
}

TEST(DocumentFontsTest, textsInAssetInstancesAreCountedApartAndLeftAlone) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Fonts", 300.0f, 200.0f);
    const NodeRef subnet = document.addGraphNode("subnet");
    const NodeRef inside = document.addGraphNode(curvy::textNodeType, "words", document.scopeOfSubnet(subnet));
    document.setGraphString(inside, "font", "Missing One");
    jitnodes::AssetLibrary::instance().apply(jitnodes::AssetDefinition::fromNode(document.network(), subnet.id, "fontTestAsset"));
    const NodeRef instance = document.addGraphNode("fontTestAsset");
    ASSERT_TRUE(document.node(instance).isAssetInstance());
    const std::vector<SketchDocument::UsedFont> used = document.usedFonts();
    ASSERT_EQ(used.size(), 1u);
    EXPECT_EQ(used[0].texts, 1u);
    EXPECT_EQ(used[0].inAssets, 1u);
    EXPECT_EQ(document.textNodesIn("Missing One"), std::vector<NodeRef>{inside});
    EXPECT_EQ(document.replaceFont("Missing One", plainFont()), 1u);
    EXPECT_EQ(document.missingFonts(), std::vector<std::string>{"Missing One"}) << "the asset's own text";
    jitnodes::AssetLibrary::instance().uninstall("fontTestAsset");
}

TEST(FontSettingsTest, recentAndFavouriteFontsAreKept) {
    curvy::Settings written;
    for (int i = 0; i < 15; ++i) {
        written.addRecentFont("Font " + std::to_string(i));
    }
    written.addRecentFont("Font 9");
    written.addRecentFont("");
    ASSERT_EQ(written.recentFonts.size(), curvy::Settings::kRecentFonts);
    EXPECT_EQ(written.recentFonts[0], "Font 9");
    EXPECT_EQ(written.recentFonts[1], "Font 14");
    EXPECT_EQ(std::count(written.recentFonts.begin(), written.recentFonts.end(), std::string("Font 9")), 1);
    written.favouriteFonts = {"Georgia", "Arial"};
    curvy::Settings read;
    read.fromText(written.toText());
    EXPECT_EQ(read.recentFonts, written.recentFonts);
    EXPECT_EQ(read.favouriteFonts, written.favouriteFonts);
}

// ---- The card ----

TEST_F(FontCardTest, theLitFontShowsOnTheTextAndEscPutsItBack) {
    const std::string was = fontOf(first_);
    document().markUnmodified();
    const std::size_t before = steps();
    open();
    EXPECT_EQ(card().title(), "Font");
    EXPECT_EQ(card().litFamily(), was);
    EXPECT_EQ(fontOf(first_), was);
    EXPECT_FALSE(document().isModified());
    EXPECT_TRUE(card().hasKeyboard());
    card().move(card().list().lit() + 1 < card().list().items().size() ? 1 : -1);
    EXPECT_NE(fontOf(first_), was);
    EXPECT_EQ(fontOf(first_), card().litFamily());
    EXPECT_EQ(fontOf(second_), "No Such Font");
    EXPECT_TRUE(card().handleKey(vkEscape, 0));
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), was);
    EXPECT_EQ(steps(), before);
    EXPECT_FALSE(document().isModified()) << "nothing was changed";
    EXPECT_EQ(frame_.rootView().focusedSubView(), &window().canvas());
    EXPECT_TRUE(settings_.recentFonts.empty());
}

TEST_F(FontCardTest, enterKeepsTheFontAsOneStepForAllSelectedTexts) {
    selection().selectNodes({first_, second_}, curvy::SelectionModel::Combine::Replace);
    const std::string was = fontOf(first_);
    const std::size_t before = steps();
    open();
    card().move(3);
    card().move(-1);
    const std::string font = card().litFamily();
    ASSERT_NE(font, was);
    card().searchField().onReturnPressed(card().searchField());
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), font);
    EXPECT_EQ(fontOf(second_), font);
    EXPECT_EQ(steps(), before + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Set Font");
    EXPECT_EQ(settings_.recentFonts, std::vector<std::string>{font});
    document().undoStack().undo();
    EXPECT_EQ(fontOf(first_), was);
    EXPECT_EQ(fontOf(second_), "No Such Font");
}

TEST_F(FontCardTest, hoveringPreviewsAndAClickKeepsWhileTheStarOnlyMarks) {
    open();
    curvy::FontList& list = card().list();
    const auto rowPoint = [&list](std::size_t row, float x) {
        for (float y = 1.0f; y < list.getClientBounds().height(); y += 4.0f) {
            if (list.rowAt(Point(x, y)) == row) {
                return Point(x, y + 2.0f);
            }
        }
        return Point(-1.0f, -1.0f);
    };
    card().setSearch("a");
    ASSERT_GT(list.items().size(), 3u);
    list.onRequestScrollIntoView(list, Rect(0.0f, 0.0f, 10.0f, 10.0f));   // it shows the text's own font, wherever the fonts installed put that
    const Point third = rowPoint(2, 80.0f);
    ASSERT_GE(third.y, 0.0f);
    list.onMouseMove(list, third, 0, 0);
    EXPECT_EQ(list.lit(), 2u);
    const std::string font = list.items()[2].family;
    EXPECT_EQ(fontOf(first_), font);
    list.onMouseDown(list, rowPoint(1, 10.0f), mbmLeftButton, 0);
    EXPECT_TRUE(card().isOpen());
    EXPECT_TRUE(list.items()[1].favourite);
    EXPECT_EQ(settings_.favouriteFonts, std::vector<std::string>{list.items()[1].family});
    EXPECT_EQ(fontOf(first_), font);
    list.onMouseDown(list, third, mbmLeftButton, 0);
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), font);
}

TEST_F(FontCardTest, searchAndFiltersNarrowTheList) {
    settings_.recentFonts = {textfonts::families()[3], "Gone Font", textfonts::families()[1]};
    open();
    const std::vector<std::string>& all = textfonts::families();
    EXPECT_EQ(card().shownFamilies(), all);
    EXPECT_EQ(card().countText(), std::to_string(all.size()) + " of " + std::to_string(all.size()) + " fonts");
    card().setSearch(plainFont());
    EXPECT_EQ(card().litFamily(), plainFont());
    card().setSearch("zzzz no font");
    EXPECT_TRUE(card().shownFamilies().empty());
    EXPECT_EQ(card().litFamily(), "");
    EXPECT_FALSE(card().choose());
    EXPECT_EQ(fontOf(first_), plainFont()) << "nothing lit: the text has its own font";
    card().setSearch("");
    card().setFilter(FontFilter::Recent);
    EXPECT_EQ(card().shownFamilies(), (std::vector<std::string>{all[3], all[1]})) << "newest first, without one that is not installed";
    card().setFilter(FontFilter::Document);
    EXPECT_EQ(card().shownFamilies(), std::vector<std::string>{plainFont()});
    card().setFilter(FontFilter::Mono);
    for (const std::string& family : card().shownFamilies()) {
        EXPECT_EQ(int(textfonts::kind(family)), int(textfonts::Kind::Mono)) << family;
    }
    card().setFilter(FontFilter::Favourites);
    EXPECT_TRUE(card().shownFamilies().empty());
    card().stepFilter(-1);
    EXPECT_EQ(int(card().filter()), int(FontFilter::Recent));
    EXPECT_TRUE(card().handleKey(vkTab, 0));
    EXPECT_EQ(int(card().filter()), int(FontFilter::Favourites));
}

TEST_F(FontCardTest, aCommandANewSelectionAndAPressBesideItCloseItWithoutAChange) {
    const std::string was = fontOf(first_);
    const auto tryOne = [this, &was] {
        open();
        card().move(card().list().lit() + 1 < card().list().items().size() ? 1 : -1);
        EXPECT_NE(fontOf(first_), was);
    };
    tryOne();
    window().runCommand("text.style");
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), was);
    EXPECT_EQ(document().node(document().textNodeOf(first_)).getFloat("bold"), 1.0f);
    tryOne();
    selection().clear();
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), was);
    selection().set(document().textNodeOf(first_));
    tryOne();
    const Rect bounds = card().bounds();
    const float x = bounds.left() > 20.0f ? bounds.left() - 10.0f : bounds.right() + 10.0f;
    window().canvasInput().pressed(PenState(), Point(x, bounds.top() + 5.0f), mbmLeftButton, 0);
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(fontOf(first_), was);
    window().canvasInput().mouseReleased(Point(x, bounds.top() + 5.0f), 0, 0);
}

TEST_F(FontCardTest, aNewDocumentClosesIt) {
    document().markUnmodified();
    open();
    card().move(2);
    EXPECT_TRUE(document().isModified());
    window().newDocument("Other", 200.0f, 200.0f);
    EXPECT_FALSE(card().isOpen());
    EXPECT_TRUE(document().usedFonts().empty());
}

TEST_F(FontCardTest, theCardStaysInsideTheCanvasAndPaints) {
    open();
    const Rect client = window().canvas().getClientBounds();
    EXPECT_GE(card().bounds().left(), 0.0f);
    EXPECT_GE(card().bounds().top(), 0.0f);
    EXPECT_LE(card().bounds().right(), (std::max)(client.width(), card().bounds().width()));
    BLImage image(340, 430, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    ctx.clear_all();
    card().list().paint(ctx);
    card().filters().paint(ctx);
    ctx.end();
    BLImageData data;
    image.get_data(&data);
    std::size_t inked = 0;
    for (int y = 0; y < 430; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride);
        inked += std::size_t(std::count_if(row, row + 340, [](std::uint32_t pixel) { return pixel != 0; }));
    }
    EXPECT_GT(inked, 1000u);
}

TEST_F(FontCardTest, theListScrollsThreeRowsANotchAndHasAScrollBar) {
    open();
    curvy::FontList& list = card().list();
    newui::ScrollView& scroll = card().scrollView();
    if (float(list.items().size()) * curvy::FontList::rowHeight < list.bounds().height() * 2.0f) {
        GTEST_SKIP() << "too few fonts to scroll";
    }
    EXPECT_TRUE(scroll.vBar()->isVisible());
    EXPECT_FALSE(scroll.hBar()->isVisible());
    scroll.vBar()->setValue(0.0f);
    EXPECT_EQ(list.rowAt(Point(50.0f, 1.0f)), 0u);
    const Rect at = scroll.vBar()->bounds();
    EXPECT_LE(list.bounds().right(), at.left() + 0.5f) << "the rows end beside the bar";

    EXPECT_TRUE(list.onMouseWheel.empty()) << "the scroll view has the wheel";
    scroll.onMouseWheel(scroll, Point(60.0f, 40.0f), -120.0f);
    EXPECT_EQ(list.rowAt(Point(50.0f, 1.0f)), 3u);
    scroll.onMouseWheel(scroll, Point(60.0f, 40.0f), 120.0f);
    EXPECT_EQ(list.rowAt(Point(50.0f, 1.0f)), 0u);

    card().move(int(list.items().size()));
    EXPECT_EQ(list.lit(), list.items().size() - 1);
    EXPECT_EQ(list.rowAt(Point(50.0f, list.bounds().height() - 2.0f)), list.items().size() - 1) << "the lit row is kept in sight";
    card().setSearch(list.items().back().family);
    EXPECT_FALSE(scroll.vBar()->isVisible()) << "what fits needs no bar";
    EXPECT_EQ(list.rowAt(Point(50.0f, 1.0f)), 0u);
}

TEST_F(FontCardTest, ctrlTOpensItOverTheCanvas) {
    EXPECT_TRUE(UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), kmCtrl, vkLetterT));
    EXPECT_TRUE(card().isOpen());
    card().dismiss();
    selection().clear();
    window().runCommand("text.font");
    EXPECT_FALSE(card().isOpen()) << "no text selected";
}

// ---- The Fonts tab and the Node panel ----

TEST_F(FontCardTest, theFontsTabListsThemAndReplacesAMissingOne) {
    curvy::DocumentPanel& panel = window().documentPanel();
    curvy::FontsTab& tab = panel.fonts();
    panel.tabs().selectTab(3);
    ASSERT_EQ(tab.rowCount(), 2u);
    const std::size_t missing = tab.fontOf(0) == "No Such Font" ? 0u : 1u;
    EXPECT_EQ(tab.noteOf(missing), "not installed, 1 text");
    EXPECT_EQ(tab.noteOf(1 - missing), "1 text");
    EXPECT_EQ(tab.replaceButton(1 - missing), nullptr);
    ASSERT_NE(tab.replaceButton(missing), nullptr);
    const std::size_t before = steps();
    tab.replaceButton(missing)->onClick(*tab.replaceButton(missing));
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(card().title(), "Replace No Such Font");
    EXPECT_EQ(card().litFamily(), "") << "the missing font is not in the list";
    card().setSearch(plainFont());
    EXPECT_EQ(fontOf(second_), plainFont());
    EXPECT_TRUE(card().choose());
    EXPECT_EQ(fontOf(second_), plainFont());
    EXPECT_EQ(steps(), before + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Replace Font");
    ASSERT_EQ(tab.rowCount(), 1u);
    EXPECT_EQ(tab.noteOf(0), "2 texts");
}

TEST_F(FontCardTest, aDoubleClickOnTheOutlinesMarkReplacesAMissingFont) {
    curvy::OutlinePanel& panel = window().outlinePanel();
    panel.setBounds(Rect(0.0f, 0.0f, 280.0f, 420.0f));   // the test window does not lay the dock out
    panel.updateLayout();
    newui::TreeView& tree = panel.tree();
    const auto rowOf = [&](const NodeRef& text) {
        const auto& rows = panel.rows();
        return std::find_if(rows.begin(), rows.end(), [&](const curvy::OutlineRow& row) {
            return row.kind == curvy::OutlineRow::Kind::Shape && document().itemOf(row.node) == document().itemOf(text);
        });
    };
    const auto row = rowOf(second_);
    ASSERT_NE(row, panel.rows().end());
    ASSERT_TRUE(row->missing);
    EXPECT_FALSE(rowOf(first_)->missing);
    const std::optional<Rect> rect = tree.rectForPath(*panel.pathOfNode(row->node));
    ASSERT_TRUE(rect.has_value());
    float markX = -1.0f;
    for (float x = 0.0f; x < rect->width(); x += 1.0f) {
        EXPECT_NE(curvy::outlineHitAt(*rowOf(first_), rect->width(), x), curvy::OutlineHit::Missing);
        if (markX < 0.0f && curvy::outlineHitAt(*row, rect->width(), x) == curvy::OutlineHit::Missing) {
            markX = x + 5.0f;
        }
    }
    ASSERT_GE(markX, 0.0f);
    const auto doubleClick = [&](float x) {
        const Point at(rect->left() + x, rect->top() + rect->height() * 0.5f);
        tree.onMouseDown(tree, at, mbmLeftButton, 0);
        tree.onMouseUp(tree, at, 0, 0);
        EXPECT_FALSE(card().isOpen()) << "one click only selects";
        tree.onMouseDblClick(tree, at, mbmLeftButton, 0);
        EXPECT_FALSE(card().isOpen()) << "not before the button is let go";
        tree.onMouseUp(tree, at, 0, 0);
    };
    doubleClick(markX);
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(card().title(), "Replace No Such Font");
    EXPECT_FALSE(panel.renaming().has_value());
    card().setSearch(plainFont());
    ASSERT_TRUE(card().choose());
    EXPECT_EQ(fontOf(second_), plainFont());
    EXPECT_FALSE(rowOf(second_)->missing);

    doubleClick(markX);
    EXPECT_FALSE(card().isOpen());
    EXPECT_TRUE(panel.renaming().has_value()) << "without the mark a double-click there renames";
}

TEST_F(FontCardTest, theNodePanelsButtonsOpenIt) {
    curvy::TextSection& section = window().nodePanel().textSection();
    ASSERT_TRUE(section.isVisible());
    section.fontButton().onClick(section.fontButton());
    EXPECT_TRUE(card().isOpen());
    EXPECT_EQ(card().title(), "Font");
    card().dismiss();
    selection().set(document().textNodeOf(second_));
    EXPECT_EQ(section.missingText(), "No Such Font is not installed");
    section.replaceButton().onClick(section.replaceButton());
    EXPECT_TRUE(card().isOpen());
    EXPECT_EQ(card().title(), "Replace No Such Font");
}

TEST_F(FontCardTest, theNodePanelsSlidersSetAVariableFontsAxes) {
    if (!textfonts::available(kVariable)) {
        GTEST_SKIP() << "no variable font";
    }
    curvy::TextSection& section = window().nodePanel().textSection();
    EXPECT_EQ(section.axisCount(), 0u);
    const NodeRef inner = document().textNodeOf(first_);
    document().setTextFont({first_}, kVariable);
    ASSERT_EQ(section.axisCount(), 2u);
    EXPECT_EQ(section.axisText(0), "Weight 400");
    document().setTextFloats({first_}, {{"bold", 1.0f}}, "Set Style");
    EXPECT_EQ(section.axisText(0), "Weight 700");
    const std::size_t before = steps();
    section.axisSlider(0).setValue(500.0f);
    section.axisSlider(0).setValue(620.0f);
    EXPECT_EQ(document().node(inner).getFloat("weight"), 620.0f);
    EXPECT_EQ(document().node(inner).getFloat("bold"), 0.0f);
    EXPECT_EQ(section.axisText(0), "Weight 620");
    EXPECT_EQ(steps(), before);
    section.finishAxis();
    EXPECT_EQ(steps(), before + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Set Weight");
    section.axisSlider(1).setValue(80.0f);
    section.finishAxis();
    EXPECT_EQ(document().node(inner).getFloat("fontWidth"), 80.0f);
    document().undoStack().undo();
    document().undoStack().undo();
    EXPECT_EQ(document().node(inner).getFloat("bold"), 1.0f);
    EXPECT_EQ(document().node(inner).getFloat("weight"), 400.0f);
}

TEST_F(FontCardTest, weightAndWidthAreScrubbedWhereTheFontHasThem) {
    const NodeRef inner = document().textNodeOf(first_);
    const auto entry = [&](char key) -> std::optional<curvy::ScrubEntry> {
        for (const curvy::ScrubEntry& each : curvy::scrubEntries(document(), inner, curvy::ShapePart::Glyph)) {
            if (each.key == key) {
                return each;
            }
        }
        return std::nullopt;
    };
    ASSERT_TRUE(entry('E').has_value());
    ASSERT_TRUE(entry('N').has_value());
    if (!textfonts::variable(plainFont())) {
        EXPECT_NE(entry('E')->refusal.find("no weight"), std::string::npos) << entry('E')->refusal;
        EXPECT_NE(entry('N')->refusal.find("no width"), std::string::npos) << entry('N')->refusal;
    }
    if (!textfonts::available(kVariable)) {
        GTEST_SKIP() << "no variable font";
    }
    document().setTextFont({first_}, kVariable);
    EXPECT_EQ(entry('E')->refusal, "");
    EXPECT_NEAR(entry('E')->minimum.value_or(0.0), 300.0, 1e-3);
    EXPECT_NEAR(entry('E')->maximum.value_or(0.0), 700.0, 1e-3);
    document().setTextFloats({first_}, {{"bold", 1.0f}}, "Set Style");
    EXPECT_NEAR(curvy::scrubValue(document(), *entry('E')), 700.0, 1e-3);
    document().setScrubValue(*entry('E'), 550.0);
    EXPECT_NEAR(document().node(inner).getFloat("weight"), 550.0f, 1e-3f);
    EXPECT_EQ(document().node(inner).getFloat("bold"), 0.0f);
}
