#include "curvy/documentpanel.h"
#include "curvy/documentstats.h"

#include "testsupport.h"

using curvy::DockSide;

namespace {

    class DocumentPanelTest : public curvytest::WorkspaceTest {
    protected:
        curvy::DocumentPanel& panel() { return window().documentPanel(); }
    };
}

TEST_F(DocumentPanelTest, LivesInTheRightDock) {
    EXPECT_EQ(&window().rightDock(), panel().parent());
    EXPECT_EQ(window().docks().area(DockSide::Right), panel().parent()->parent()->parent());
    EXPECT_EQ(2u, panel().tabs().tabCount());
    EXPECT_EQ("Document", panel().titleText());
}

TEST_F(DocumentPanelTest, DocumentTabShowsTheDocument) {
    window().document().newBlank("Poster", 400.0f, 300.0f);
    panel().refresh();
    EXPECT_EQ("Poster", panel().nameText());
    EXPECT_EQ("400 x 300 px", panel().pageText());
}

TEST_F(DocumentPanelTest, thePanelAsksForTheHeightOfTheTabThatShows) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().docks().setCollapsed(DockSide::Right, false);
    panel().tabs().selectTab(0);
    const float documentTab = panel().bodyHeight();
    panel().tabs().selectTab(1);
    EXPECT_GT(panel().bodyHeight(), documentTab) << "the Swatches page has the palettes, the tiles, the details and the colours in use";
    EXPECT_FALSE(panel().userResized());

    const float before = panel().bodyHeight();
    std::vector<curvy::Swatch> many;
    for (int i = 0; i < 60; ++i) {
        many.push_back(curvy::Swatch{float(i) / 60.0f, 0.5f, 0.5f, 1.0f, ""});
    }
    window().document().addSwatches(0, many);
    EXPECT_GT(panel().bodyHeight(), before) << "more tiles, more rows, a taller panel";
}

TEST_F(DocumentPanelTest, theMemorySectionFollowsEditsToTheDocument) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().docks().setCollapsed(DockSide::Right, false);
    panel().tabs().selectTab(0);
    panel().refresh();
    curvy::SketchDocument& document = window().document();
    const curvy::DocumentStats before = curvy::DocumentStats::of(document);
    EXPECT_EQ(std::to_string(before.shapes), panel().memoryText(0));
    EXPECT_EQ(curvy::DocumentStats::bytesText(before.artworkBytes), panel().memoryText(3));

    const curvy::NodeRef layer = document.childrenOf().empty() ? document.addLayer() : document.childrenOf().front();
    document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const curvy::DocumentStats after = curvy::DocumentStats::of(document);
    EXPECT_EQ(before.shapes + 1, after.shapes);
    EXPECT_GT(after.points, before.points);
    EXPECT_EQ(std::to_string(after.shapes), panel().memoryText(0)) << "the panel listens to the graph, no refresh call";
    EXPECT_EQ(std::to_string(after.primitives), panel().memoryText(1));
    EXPECT_EQ(std::to_string(after.points), panel().memoryText(2));
    EXPECT_GT(after.artworkBytes, 0u);
    EXPECT_GT(after.processBytes, 0u);
    EXPECT_EQ(curvy::DocumentStats::millisText(after.lastCookMs), panel().memoryText(5));
}

TEST(DocumentStatsTest, millisecondsAreWrittenInTheUnitThatFits) {
    EXPECT_EQ("0.4 ms", curvy::DocumentStats::millisText(0.43));
    EXPECT_EQ("35 ms", curvy::DocumentStats::millisText(35.2));
    EXPECT_EQ("2.31 s", curvy::DocumentStats::millisText(2310.0));
}

TEST(DocumentStatsTest, bytesAreWrittenInTheLargestUnitThatFits) {
    EXPECT_EQ("96 B", curvy::DocumentStats::bytesText(96));
    EXPECT_EQ("2 KB", curvy::DocumentStats::bytesText(2048));
    EXPECT_EQ("1.5 MB", curvy::DocumentStats::bytesText(std::size_t(1536) * 1024));
}

TEST_F(DocumentPanelTest, expandingThePanelCountsWhatWasDrawnWhileItWasCollapsed) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().docks().setCollapsed(DockSide::Right, false);
    panel().tabs().selectTab(0);
    panel().setCollapsed(true);
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.childrenOf().empty() ? document.addLayer() : document.childrenOf().front();
    document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    panel().setCollapsed(false);
    const curvy::DocumentStats stats = curvy::DocumentStats::of(document);
    ASSERT_GT(stats.shapes, 0u);
    EXPECT_EQ(std::to_string(stats.shapes), panel().memoryText(0));
    EXPECT_EQ(std::to_string(stats.points), panel().memoryText(2));
}

TEST_F(DocumentPanelTest, aReleasedPanelNoLongerListensToTheDocument) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().docks().setCollapsed(DockSide::Right, false);
    panel().tabs().selectTab(0);
    panel().refresh();
    const std::string shapes = panel().memoryText(0);
    panel().releaseDocument();
    panel().releaseDocument();
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.childrenOf().empty() ? document.addLayer() : document.childrenOf().front();
    document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_EQ(shapes, panel().memoryText(0));
}

TEST_F(DocumentPanelTest, aHeightTheUserDraggedIsNotChangedByTheContent) {
    window().newDocument("Poster", 400.0f, 300.0f);
    panel().restoreBodyHeight(200.0f);
    panel().tabs().selectTab(1);
    EXPECT_FLOAT_EQ(200.0f, panel().bodyHeight());
}

TEST_F(DocumentPanelTest, SwatchesTabEditsTheSharedPalettes) {
    window().document().newBlank("Poster", 400.0f, 300.0f);
    panel().refresh();
    const std::size_t before = window().document().palettes().size();
    for (const curvy::PanelMenuEntry& entry : window().swatchesTab().paletteMoreMenu()) {
        if (entry.text == "New palette") {
            entry.run();
        }
    }
    EXPECT_EQ(before + 1, window().document().palettes().size());
    EXPECT_EQ(window().document().palettes().size() + 1, window().swatchesTab().paletteRowCount());   // Recent is the last row
}

TEST_F(DocumentPanelTest, thePageIsShownInTheDocumentsUnitAndTheUnitCanBeChangedHere) {
    window().document().newBlank("Poster", 720.0f, 360.0f);
    panel().refresh();
    auto* length = dynamic_cast<newui::DropDownList*>(panel().findView("documentLengthUnit"));
    auto* angle = dynamic_cast<newui::DropDownList*>(panel().findView("documentAngleUnit"));
    ASSERT_NE(nullptr, length);
    ASSERT_NE(nullptr, angle);
    EXPECT_EQ(std::size_t(curvy::LengthUnit::Pixels), *length->selectedIndex());

    length->setSelectedIndex(std::size_t(curvy::LengthUnit::Inches));
    EXPECT_EQ(curvy::LengthUnit::Inches, window().document().units().length);
    EXPECT_EQ("10 x 5 in", panel().pageText());
    EXPECT_FLOAT_EQ(720.0f, window().document().pageWidth()) << "only the display changes, the page stays in points";

    angle->setSelectedIndex(std::size_t(curvy::AngleUnit::Radians));
    EXPECT_EQ(curvy::AngleUnit::Radians, window().document().units().angle);
    EXPECT_EQ(curvy::LengthUnit::Inches, window().document().units().length);

    window().document().setUnits(curvy::DocumentUnits{curvy::LengthUnit::Millimeters, curvy::AngleUnit::Degrees});
    panel().refresh();
    EXPECT_EQ(std::size_t(curvy::LengthUnit::Millimeters), *length->selectedIndex());
    EXPECT_EQ("254 x 127 mm", panel().pageText());
}
