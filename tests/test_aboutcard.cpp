#include "curvy/document/documentstats.h"
#include "curvy/services/systemstats.h"
#include "curvy/ui/workspace/aboutcard.h"

#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/runloop.h>

#include <algorithm>

namespace {

    class AboutCardTest : public curvytest::WorkspaceTest {
    protected:
        curvy::AboutCard& card() { return window().aboutCard(); }

        void addCircle() {
            curvy::SketchDocument& document = window().document();
            const curvy::NodeRef layer = document.childrenOf().empty() ? document.addLayer() : document.childrenOf().front();
            document.addCircle(layer, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        }

        // A real click: the window's own messages, as the mouse sends them.
        void clickRoot(const newui::Point& at) {
            const HWND target = newui::win32::toHWND(frame_.rootView().windowHandle());
            const LPARAM where = MAKELPARAM(int(at.x), int(at.y));
            ::SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, where);
            ::SendMessageW(target, WM_LBUTTONUP, 0, where);
        }

        void clickCanvas(const newui::Point& at) { clickRoot(window().canvas().mapTo(frame_.rootView(), at)); }

        static constexpr std::size_t kUndoRow = 5;
        static constexpr std::size_t kShapesRow = 6;
        static constexpr std::size_t kCookRow = 7;
    };

    std::string grouped(std::size_t n) {
        std::string digits = std::to_string(n);
        for (int i = int(digits.size()) - 3; i > 0; i -= 3) {
            digits.insert(std::size_t(i), ",");
        }
        return digits;
    }
}

TEST(SystemStatsTest, theProcessFiguresAreThere) {
    const curvy::SystemStats stats = curvy::systemStats(nullptr, nullptr, 0.0);
    EXPECT_GT(stats.processBytes, 0u);
    EXPECT_GE(stats.threads, 1u);
    const curvy::BuildVersions versions = curvy::buildVersions();
    EXPECT_EQ(CURVY_VERSION, versions.curvy);
    EXPECT_FALSE(versions.python.empty());
    EXPECT_EQ('3', versions.python[0]);
    EXPECT_TRUE(versions.configuration == "release" || versions.configuration == "debug") << "from the header the build writes: "
                                                                                            << versions.configuration;
}

TEST(SystemStatsTest, withoutADocumentOrTasksTheirPartsAreZero) {
    const curvy::SystemStats stats = curvy::systemStats(nullptr, nullptr, 0.0);
    EXPECT_EQ(0u, stats.shapes);
    EXPECT_EQ(0u, stats.artworkBytes);
    EXPECT_EQ(0u, stats.runningTasks);
    EXPECT_GT(stats.processBytes, 0u);
}

TEST(SystemStatsTest, theRowsAreTheCardsInItsOrder) {
    curvy::SystemStats stats;
    stats.versions.curvy = "0.1.0";
    stats.versions.curvyCommit = "abc1234";
    stats.versions.configuration = "release";
    stats.versions.newuiCommit = "d4e1a09";
    stats.versions.python = "3.13.1";
    stats.processBytes = std::size_t(412) * 1024 * 1024;
    stats.undoSteps = 1042;
    stats.undoBytes = std::size_t(3) * 1024 * 1024;
    stats.shapes = 341;
    stats.points = 52180;
    stats.lastCookMs = 4.2;
    stats.canvasPaintMs = 8.0;
    stats.threads = 16;
    stats.queuedTasks = 2;
    const auto rows = curvy::systemStatsRows(stats);
    ASSERT_EQ(curvy::AboutCard::kRows, rows.size());
    EXPECT_EQ("Version", rows[0].first);
    EXPECT_EQ("0.1.0, abc1234 (release)", rows[0].second);
    EXPECT_EQ("d4e1a09 / ?", rows[1].second) << "a commit git could not give shows as ?";
    EXPECT_EQ("3.13.1", rows[2].second);
    EXPECT_EQ("412.0 MB", rows[3].second);
    EXPECT_EQ("Undo steps", rows[5].first);
    EXPECT_EQ("1,042 / 3.0 MB", rows[5].second);
    EXPECT_EQ("341 / 52,180", rows[6].second);
    EXPECT_EQ("4.2 ms", rows[7].second);
    EXPECT_EQ("Canvas paint", rows[8].first);
    EXPECT_EQ("8.0 ms", rows[8].second) << "a paint time, not a frame rate";
    EXPECT_EQ("16 / 0 running, 2 queued", rows[9].second);

    stats.canvasPaintMs = 0.0;
    EXPECT_EQ("-", curvy::systemStatsRows(stats)[8].second) << "nothing painted yet";
}

TEST(SystemStatsTest, theClipboardTextHasEveryRow) {
    const curvy::SystemStats stats = curvy::systemStats(nullptr, nullptr, 5.0);
    const std::string text = curvy::systemStatsText(stats);
    for (const auto& row : curvy::systemStatsRows(stats)) {
        EXPECT_NE(std::string::npos, text.find(row.first + ": " + row.second + "\n")) << row.first;
    }
}

TEST_F(AboutCardTest, theCardStartsHiddenOnTheCanvas) {
    EXPECT_EQ(&window().canvas(), card().parent());
    EXPECT_FALSE(card().isOpen());
}

TEST_F(AboutCardTest, theAboutCommandOpensAndClosesTheCard) {
    window().newDocument("Poster", 400.0f, 300.0f);
    addCircle();
    window().runCommand("app.about");
    ASSERT_TRUE(card().isOpen());
    const curvy::DocumentStats counts = curvy::DocumentStats::of(window().document());
    EXPECT_EQ(grouped(counts.shapes) + " / " + grouped(counts.points), card().valueText(kShapesRow));
    EXPECT_EQ(curvy::DocumentStats::millisText(counts.lastCookMs), card().valueText(kCookRow));
    const newui::UndoStack& undo = window().document().undoStack();
    EXPECT_GT(undo.memoryBytes(), 0u);
    EXPECT_EQ(grouped(undo.undoCount()) + " / " + curvy::DocumentStats::bytesText(undo.memoryBytes()), card().valueText(kUndoRow));
    EXPECT_FALSE(card().valueText(0).empty());
    EXPECT_GT(card().stats().processBytes, 0u);
    window().runCommand("app.about");
    EXPECT_FALSE(card().isOpen());
}

TEST_F(AboutCardTest, theOpenCardRefreshesOnItsTimerNotOnEveryEdit) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().runCommand("app.about");
    EXPECT_EQ(static_cast<bool>(newui::RunLoop::current()), card().refreshing()) << "a timer while open, where there is a run loop";
    const std::size_t before = card().stats().shapes;
    addCircle();
    EXPECT_EQ(before, card().stats().shapes) << "an edit does not gather the figures";
    card().refresh();   // what the timer does
    EXPECT_EQ(before + 1, card().stats().shapes);
    const curvy::DocumentStats counts = curvy::DocumentStats::of(window().document());
    EXPECT_EQ(grouped(counts.shapes) + " / " + grouped(counts.points), card().valueText(kShapesRow));
    card().close();
    EXPECT_FALSE(card().refreshing());
}

TEST_F(AboutCardTest, aPressOnTheCanvasOutsideTheCardClosesIt) {
    window().newDocument("Poster", 400.0f, 300.0f);
    frame_.rootView().updateLayout();
    window().runCommand("app.about");
    ASSERT_TRUE(card().isOpen());
    const newui::Rect canvas = window().canvas().getClientBounds();
    ASSERT_GT(canvas.width(), card().bounds().right() + 20.0f) << "room beside the card";
    const newui::Point inside(card().bounds().left() + 40.0f, card().bounds().bottom() - 20.0f);
    clickCanvas(inside);
    EXPECT_TRUE(card().isOpen()) << "a press on the card keeps it";
    clickCanvas(newui::Point(card().bounds().right() + 10.0f, card().bounds().top() + 10.0f));
    EXPECT_FALSE(card().isOpen());
}

TEST_F(AboutCardTest, theCardIsAboveTheGraphView) {
    window().newDocument("Poster", 400.0f, 300.0f);
    window().runCommand("view.graph");
    ASSERT_TRUE(window().graphShown());
    frame_.rootView().updateLayout();
    const auto& children = window().canvas().childViews();
    const auto at = [&children](const newui::View* view) { return std::find(children.begin(), children.end(), view) - children.begin(); };
    EXPECT_GT(at(&card()), at(frame_.rootView().findView("graphView"))) << "added after the overlay, so drawn and hit above it";
    window().runCommand("app.about");
    ASSERT_TRUE(card().isOpen());
    newui::View* close = card().findView("aboutClose");
    ASSERT_NE(nullptr, close);
    const newui::Rect box = close->getClientBounds();
    clickRoot(close->mapTo(frame_.rootView(), newui::Point(box.width() * 0.5f, box.height() * 0.5f)));
    EXPECT_FALSE(card().isOpen()) << "the card's own button takes the click over the graph";
}

TEST_F(AboutCardTest, escapeClosesTheCard) {
    window().runCommand("app.about");
    ASSERT_TRUE(card().isOpen());
    EXPECT_TRUE(window().canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(card().isOpen());
}

TEST_F(AboutCardTest, theLogoRunsTheAboutCommand) {
    auto* logo = dynamic_cast<newui::ToolbarButton*>(frame_.rootView().findView("appLogo"));
    ASSERT_NE(nullptr, logo);
    logo->onClick(*logo);
    EXPECT_TRUE(card().isOpen());
}

TEST_F(AboutCardTest, withoutADocumentTheCardShowsNoShapes) {
    window().runCommand("app.about");
    EXPECT_EQ("0 / 0", card().valueText(kShapesRow));
}
