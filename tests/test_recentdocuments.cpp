#include "curvy/base/timetext.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/autosavecontroller.h"
#include "curvy/ui/workspace/dockgeometry.h"
#include "curvy/ui/workspace/recentdocumentscontroller.h"
#include "curvy/ui/workspace/recentdocumentsview.h"
#include "curvy/ui/workspace/topbarmiddle.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "curvy/ui/workspace/workspacemodel.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/filelock.h>
#include <newui/rootview.h>
#include <newui/runloop.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

using curvy::DockMetrics;
using newui::Point;
using newui::Rect;

// ---- When it was saved ----

TEST(TimeText, anIsoTimeReadsBackAsTheSameText) {
    const std::optional<std::time_t> when = curvy::parseIsoUtc("2026-12-14T10:30:05Z");
    ASSERT_TRUE(when.has_value());
    EXPECT_EQ(curvy::formatIsoUtc(*when), "2026-12-14T10:30:05Z");
    EXPECT_FALSE(curvy::parseIsoUtc("").has_value());
    EXPECT_FALSE(curvy::parseIsoUtc("yesterday").has_value());
    EXPECT_FALSE(curvy::parseIsoUtc("2026-12-14T10:30:05").has_value()) << "not UTC";
}

TEST(TimeText, theSavedTimeIsSaidAsHowLongAgo) {
    const std::time_t saved = *curvy::parseIsoUtc("2026-12-14T10:00:00Z");
    const std::string iso = "2026-12-14T10:00:00Z";
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 20), "saved just now");
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 60), "saved 1 minute ago");
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 5 * 60), "saved 5 minutes ago");
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 3 * 3600 + 59), "saved 3 hours ago");
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 30 * 3600), "saved yesterday");
    EXPECT_EQ(curvy::savedAgoText(iso, saved + 4 * 86400), "saved 4 days ago");
    const std::string older = curvy::savedAgoText(iso, saved + 40 * 86400);
    EXPECT_EQ(older.rfind("saved ", 0), 0u) << older;
    EXPECT_NE(older.find("2026"), std::string::npos) << "a date: " << older;
    EXPECT_EQ(curvy::savedAgoText("", saved), "");
}

// ---- The dock's arithmetic ----

TEST(DockGeometry, theMagnificationIsAQuarterCosineAroundThePointer) {
    const DockMetrics m;
    EXPECT_FLOAT_EQ(curvy::dockMagnification(0.0f, m), m.maxScale);
    EXPECT_NEAR(curvy::dockMagnification(m.radius / 2.0f, m), 1.0f + (m.maxScale - 1.0f) * std::cos(0.7853982f), 1e-4f);
    EXPECT_FLOAT_EQ(curvy::dockMagnification(m.radius, m), 1.0f);
    EXPECT_FLOAT_EQ(curvy::dockMagnification(m.radius * 3.0f, m), 1.0f);
    EXPECT_FLOAT_EQ(curvy::dockMagnification(-10.0f, m), curvy::dockMagnification(10.0f, m));
}

TEST(DockGeometry, atRestTheRowIsEvenAndMagnifiedItGrowsDownAndAroundThePointer) {
    const DockMetrics m;
    const float left = 100.0f;
    const std::vector<Rect> rest = curvy::dockTileRects(5, left, 0.0f, 0.0f, m);
    ASSERT_EQ(rest.size(), 5u);
    for (std::size_t i = 0; i < rest.size(); ++i) {
        EXPECT_FLOAT_EQ(rest[i].left(), left + float(i) * (m.tileWidth + m.gap));
        EXPECT_FLOAT_EQ(rest[i].width(), m.tileWidth);
        EXPECT_FLOAT_EQ(rest[i].height(), m.tileHeight);
    }
    EXPECT_FLOAT_EQ(curvy::dockRestWidth(5, m), rest.back().right() - left);

    const float pointer = rest[2].left() + m.tileWidth / 2.0f;
    const std::vector<Rect> big = curvy::dockTileRects(5, left, pointer, 1.0f, m);
    EXPECT_FLOAT_EQ(big[2].width(), m.tileWidth * m.maxScale) << "the one under the pointer is at the full scale";
    EXPECT_FLOAT_EQ(big[2].top(), m.top) << "anchored at the top: it grows downwards";
    EXPECT_FLOAT_EQ(big[2].height(), m.tileHeight * m.maxScale);
    EXPECT_GT(big[1].width(), big[0].width()) << "falling off with distance";
    EXPECT_GT(big[3].width(), big[4].width());
    EXPECT_EQ(curvy::dockIndexAt(big, pointer, m), 2) << "the row widens about the pointer";
    EXPECT_LT(big.front().left(), left) << "neighbours pushed aside";
    EXPECT_GT(big.back().right(), rest.back().right());
}

TEST(DockGeometry, aPointPicksTheSnapshotWhoseColumnHoldsItGapsSplitHalfAndHalf) {
    const DockMetrics m;
    const std::vector<Rect> rest = curvy::dockTileRects(3, 0.0f, 0.0f, 0.0f, m);
    EXPECT_EQ(curvy::dockIndexAt(rest, 1.0f, m), 0);
    EXPECT_EQ(curvy::dockIndexAt(rest, m.tileWidth + 1.0f, m), 0) << "the first half of the gap";
    EXPECT_EQ(curvy::dockIndexAt(rest, m.tileWidth + m.gap - 1.0f, m), 1);
    EXPECT_EQ(curvy::dockIndexAt(rest, -10.0f, m), -1);
    EXPECT_EQ(curvy::dockIndexAt(rest, rest.back().right() + 10.0f, m), -1);
}

TEST(DockGeometry, aPageIsFittedForThePreviewAndCoversASnapshotFrame) {
    const Rect box(0.0f, 0.0f, 256.0f, 256.0f);
    const Rect fitted = curvy::fitAspect(box, 2.0f);
    EXPECT_FLOAT_EQ(fitted.width(), 256.0f);
    EXPECT_FLOAT_EQ(fitted.height(), 128.0f);
    EXPECT_FLOAT_EQ(fitted.top(), 64.0f);
    const Rect covered = curvy::coverAspect(Rect(0.0f, 0.0f, 44.0f, 28.0f), 0.5f);
    EXPECT_FLOAT_EQ(covered.width(), 44.0f);
    EXPECT_FLOAT_EQ(covered.height(), 88.0f);
    EXPECT_FLOAT_EQ(covered.top(), -30.0f);
}

TEST(DockGeometry, theSpringOvershootsAndSettlesOnItsTarget) {
    curvy::DockSpring spring;
    spring.target = 1.0f;
    float highest = 0.0f;
    int steps = 0;
    while (spring.step()) {
        highest = (std::max)(highest, spring.value);
        ASSERT_LT(++steps, 500) << "it settles";
    }
    EXPECT_GT(highest, 1.0f) << "the bounce";
    EXPECT_FLOAT_EQ(spring.value, 1.0f);
    EXPECT_FLOAT_EQ(spring.velocity, 0.0f);
}

TEST(RecentSnapshot, aSnapshotFrameHasRoundedCorners) {
    BLImage target(60, 40, BL_FORMAT_PRGB32);
    BLContext ctx(target);
    ctx.clear_all();
    BLImage snapshot(10, 10, BL_FORMAT_PRGB32);
    {
        BLContext paint(snapshot);
        paint.fill_all(BLRgba32(0xFF2040C0u));
    }
    curvy::paintRecentSnapshot(ctx, Rect(10.0f, 5.0f, 40.0f, 30.0f), 6.0f, snapshot, true);
    ctx.end();
    BLImageData data;
    target.get_data(&data);
    auto pixel = [&data](int x, int y) {
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + intptr_t(y) * data.stride)[x];
    };
    EXPECT_EQ(pixel(30, 20), 0xFF2040C0u) << "the middle shows the page";
    EXPECT_EQ(pixel(10, 5) >> 24, 0u) << "the corner pixel is outside the rounded frame";
    EXPECT_EQ(pixel(49, 34) >> 24, 0u);
    EXPECT_EQ(pixel(30, 5) >> 24, 0xFFu) << "an edge away from the corners is inside";
}

TEST(RecentSnapshot, aFileWithoutASnapshotIsAPlainPage) {
    BLImage target(20, 20, BL_FORMAT_PRGB32);
    BLContext ctx(target);
    ctx.clear_all();
    curvy::paintRecentSnapshot(ctx, Rect(0.0f, 0.0f, 20.0f, 20.0f), 4.0f, BLImage(), false);
    ctx.end();
    BLImageData data;
    target.get_data(&data);
    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + intptr_t(10) * data.stride);
    EXPECT_EQ(row[10], 0xFFFFFFFFu);
}

// ---- In the workspace ----

namespace {

    class RecentDocumentsTest : public curvytest::WorkspaceTest {
    protected:
        void TearDown() override {
            WorkspaceTest::TearDown();
            for (const std::filesystem::path& file : files_) {
                std::filesystem::remove(file);
            }
        }

        curvy::RecentDocumentsView& view() {
            return dynamic_cast<curvy::TopBarMiddle*>(frame_.rootView().findView("topBarMiddle"))->recentDocuments();
        }
        curvy::RecentDocumentsController& controller() { return *window().recentDocuments(); }

        void runUntilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy()) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }

        // A new document of the given page size saved as `name` in the temp folder; returns its normalized full path.
        std::string saved(const char* name, float width, float height) {
            const std::filesystem::path file = curvytest::tempFile(name);
            std::filesystem::remove(file);
            files_.push_back(file);
            window().newDocument(name, width, height);
            window().document().addLayer();
            runUntilIdle([this, &file]() { window().saveFile(file.u8string()); });
            return std::filesystem::absolute(file).lexically_normal().u8string();
        }

        std::vector<std::filesystem::path> files_;
    };

}

TEST_F(RecentDocumentsTest, itStandsInTheMiddleAndSaysWhenThereAreNoRecentDocuments) {
    ASSERT_NE(window().recentDocuments(), nullptr);
    EXPECT_TRUE(view().entries().empty());
    EXPECT_EQ(view().shownCount(), 0u);
    EXPECT_GT(view().addRect().width(), 0.0f);
    const std::vector<curvy::PanelMenuEntry> list = controller().listMenuEntries();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].text, "No recent documents");
    const std::vector<curvy::PanelMenuEntry> add = controller().addMenuEntries();
    ASSERT_EQ(add.size(), 2u);
    EXPECT_EQ(add[0].command, "dialog.new");
    EXPECT_EQ(add[1].command, "file.open");
}

TEST_F(RecentDocumentsTest, savedDocumentsShowNewestFirstWithSnapshotsAndTheOpenOneMarked) {
    const std::string wide = saved("curvyRecentWide.curvy", 800.0f, 400.0f);
    const std::string tall = saved("curvyRecentTall.curvy", 300.0f, 600.0f);
    ASSERT_EQ(view().entries().size(), 2u);
    const curvy::RecentDocumentEntry& first = view().entries()[0];
    const curvy::RecentDocumentEntry& second = view().entries()[1];
    EXPECT_EQ(first.path, tall);
    EXPECT_EQ(first.name, "curvyRecentTall");
    EXPECT_TRUE(first.current);
    EXPECT_FALSE(first.unsaved);
    EXPECT_FALSE(second.current);
    EXPECT_EQ(first.snapshot.height(), curvy::kSnapshotSide);
    EXPECT_EQ(second.snapshot.width(), curvy::kSnapshotSide);
    EXPECT_FALSE(second.saved.empty());
    EXPECT_EQ(view().shownCount(), 2u);

    window().document().addLayer();   // an edit
    window().workspace().setDocumentUnsaved(true);
    EXPECT_TRUE(view().entries()[0].unsaved) << "the amber dot";

    const std::vector<curvy::PanelMenuEntry> list = controller().listMenuEntries();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].text, "curvyRecentTall");
    EXPECT_TRUE(list[0].checked);
    EXPECT_EQ(list[1].shortcut, "saved just now");
}

TEST_F(RecentDocumentsTest, aFileSavedWithoutASnapshotGetsOneDrawnFromItsArtwork) {
    const std::filesystem::path file = curvytest::tempFile("curvyRecentNoSnapshot.curvy");
    std::filesystem::remove(file);
    files_.push_back(file);
    {
        TestOwner owner;
        curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
        document.newBlank("No snapshot", 200.0f, 200.0f);
        document.addCircle(document.addLayer(), 100.0f, 100.0f, 80.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
        ASSERT_TRUE(document.save(file.u8string())) << document.lastError();
    }
    ASSERT_TRUE(curvy::readCurvyFileInfo(file.u8string())->snapshot.is_empty()) << "saved outside the app: no snapshot in its meta";
    settings_.recentDocuments.push_back(file.u8string());
    controller().refresh();
    ASSERT_EQ(view().entries().size(), 1u);
    EXPECT_TRUE(view().entries()[0].snapshot.is_empty());

    EXPECT_TRUE(controller().drawNextSnapshot());
    EXPECT_FALSE(controller().drawNextSnapshot()) << "drawn once per change of the file";
    controller().refresh();
    const BLImage& snapshot = view().entries()[0].snapshot;
    ASSERT_EQ(snapshot.width(), curvy::kSnapshotSide);
    BLImageData data;
    snapshot.get_data(&data);
    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + intptr_t(snapshot.height() / 2) * data.stride);
    EXPECT_EQ(row[snapshot.width() / 2], 0xFFFF0000u) << "the circle, not a blank page";
}

namespace {

    constexpr std::filesystem::perms anyWrite =
        std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;

    std::string fileText(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    // The drawn snapshot written back into the file (WR-36): each test has a settings folder of its own, so the autosave folder beside it
    // is real and empty.
    class StoredSnapshotTest : public RecentDocumentsTest {
    protected:
        void SetUp() override {
            const ::testing::TestInfo* info = ::testing::UnitTest::GetInstance()->current_test_info();
            folder_ = std::filesystem::temp_directory_path() / ("curvyStoredSnapshot-" + std::to_string(::GetCurrentProcessId()) + "-" + info->name());
            std::filesystem::remove_all(folder_);
            std::filesystem::create_directories(folder_);
            RecentDocumentsTest::SetUp();
        }

        void TearDown() override {
            RecentDocumentsTest::TearDown();
            std::error_code problem;
            std::filesystem::permissions(document_, anyWrite, std::filesystem::perm_options::add, problem);
            std::filesystem::remove_all(folder_, problem);
        }

        std::string settingsPath() const override { return (folder_ / "settings.json5").u8string(); }

        // A document with a red circle saved outside the app (no snapshot in its meta), listed in the recent documents.
        std::filesystem::path withoutSnapshot() {
            document_ = folder_ / "noSnapshot.curvy";
            {
                TestOwner owner;
                curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
                document.newBlank("No snapshot", 200.0f, 200.0f);
                document.addCircle(document.addLayer(), 100.0f, 100.0f, 80.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
                EXPECT_TRUE(document.save(document_.u8string())) << document.lastError();
            }
            settings_.recentDocuments.push_back(document_.u8string());
            controller().refresh();
            return document_;
        }

        std::filesystem::path folder_;
        std::filesystem::path document_;
    };

}

TEST_F(StoredSnapshotTest, aDrawnSnapshotIsWrittenIntoTheFileAndNothingElseInItChanges) {
    const std::filesystem::path file = withoutSnapshot();
    const std::string before = fileText(file);
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(file);
    const std::optional<curvy::CurvyFileInfo> old = curvy::readCurvyFileInfo(file.u8string());
    ASSERT_TRUE(old.has_value() && old->snapshot.is_empty());

    EXPECT_TRUE(controller().drawNextSnapshot());
    ASSERT_TRUE(controller().lastStored().has_value());
    EXPECT_EQ(*controller().lastStored(), curvy::StoredSnapshot::Written);

    const std::string after = fileText(file);
    const std::optional<curvy::CurvyFileInfo> stored = curvy::readCurvyFileInfo(file.u8string());
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->snapshot.width(), curvy::kSnapshotSide) << "the snapshot is in the meta";
    EXPECT_EQ(stored->saved, old->saved) << "saved when it was, by the curvy that saved it";
    EXPECT_EQ(stored->appVersion, old->appVersion);
    EXPECT_EQ(after.substr(0, after.find("meta:")), before.substr(0, before.find("meta:"))) << "format and version as they were";
    EXPECT_EQ(after.substr(after.find("\n  document:")), before.substr(before.find("\n  document:"))) << "everything after the meta as it was";
    EXPECT_EQ(std::filesystem::last_write_time(file), written) << "the modified time is kept";
    EXPECT_FALSE(std::filesystem::exists(std::filesystem::path(file).concat(".snapshot.tmp")));

    // The next start: the file is read again (here because its time moved) and its snapshot comes from the meta, nothing is drawn.
    std::filesystem::last_write_time(file, written + std::chrono::seconds(2));
    controller().refresh();
    EXPECT_FALSE(controller().drawNextSnapshot());
    EXPECT_EQ(view().entries()[0].snapshot.width(), curvy::kSnapshotSide);
}

TEST_F(StoredSnapshotTest, aReadOnlyFileKeepsItsTextAndItsSnapshotOnlyInMemory) {
    const std::filesystem::path file = withoutSnapshot();
    const std::string before = fileText(file);
    std::filesystem::permissions(file, anyWrite, std::filesystem::perm_options::remove);   // Windows: the read-only attribute
    ASSERT_EQ(std::filesystem::status(file).permissions() & std::filesystem::perms::owner_write, std::filesystem::perms::none);

    EXPECT_TRUE(controller().drawNextSnapshot());
    ASSERT_TRUE(controller().lastStored().has_value());
    EXPECT_EQ(*controller().lastStored(), curvy::StoredSnapshot::ReadOnly);
    EXPECT_EQ(fileText(file), before);
    controller().refresh();
    EXPECT_EQ(view().entries()[0].snapshot.width(), curvy::kSnapshotSide) << "shown from memory";
}

TEST_F(StoredSnapshotTest, aFileAnotherRunningCurvyKeepsIsLeftAlone) {
    const std::filesystem::path file = withoutSnapshot();
    const std::string before = fileText(file);
    // What another curvy with the file open and changed holds: an autosave whose .source names the file, and the lock beside it.
    const std::filesystem::path autosave = folder_ / "autosave" / "noSnapshot-other.curvy";
    std::filesystem::create_directories(autosave.parent_path());
    std::ofstream(autosave, std::ios::binary) << "{}";
    std::ofstream(std::filesystem::path(autosave).concat(".source"), std::ios::binary) << file.u8string();
    newui::FileLock lock;
    ASSERT_TRUE(lock.acquire(std::filesystem::path(autosave).concat(".lock").u8string()));
    ASSERT_TRUE(window().autosave().keptByRunningCurvy(file.u8string()));

    EXPECT_TRUE(controller().drawNextSnapshot());
    EXPECT_FALSE(controller().lastStored().has_value()) << "not even tried";
    EXPECT_EQ(fileText(file), before);
}

TEST_F(StoredSnapshotTest, aFileThatChangedOnDiskOrIsNotThisFormatsOwnTextIsLeftAlone) {
    const std::filesystem::path file = withoutSnapshot();
    const std::string original = fileText(file);
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(file);
    TestOwner owner;
    curvy::SketchDocument& document = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(document.load(file.u8string())) << document.lastError();
    const std::string png = curvy::encodePng(curvy::renderPageSnapshot(document));

    // Changed on disk since it was read: another text, or the same text written again later.
    const std::string edited = original + "\n";
    std::ofstream(file, std::ios::binary | std::ios::trunc) << edited;
    EXPECT_EQ(curvy::storeSnapshotInFile(document, file.u8string(), original, written, png), curvy::StoredSnapshot::Changed);
    EXPECT_EQ(fileText(file), edited);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << original;
    std::filesystem::last_write_time(file, written + std::chrono::seconds(2));
    EXPECT_EQ(curvy::storeSnapshotInFile(document, file.u8string(), original, written, png), curvy::StoredSnapshot::Changed);
    EXPECT_EQ(fileText(file), original);

    // Text this format's writer would not give back (a comment), and another format version.
    const std::string commented = "// kept by hand\n" + original;
    EXPECT_EQ(curvy::storeSnapshotInFile(document, file.u8string(), commented, written, png), curvy::StoredSnapshot::NotRoundTrip);
    std::string older = original;
    older.replace(older.find("version: 5"), 10, "version: 4");
    EXPECT_EQ(curvy::storeSnapshotInFile(document, file.u8string(), older, written, png), curvy::StoredSnapshot::OtherVersion);
    EXPECT_EQ(fileText(file), original);
}

TEST_F(RecentDocumentsTest, aFileThatIsGoneIsDroppedFromTheList) {
    saved("curvyRecentKept.curvy", 200.0f, 200.0f);
    settings_.recentDocuments.push_back((std::filesystem::temp_directory_path() / "curvyRecentGone.curvy").u8string());
    controller().refresh();
    EXPECT_EQ(view().entries().size(), 1u);
    EXPECT_EQ(settings_.recentDocuments.size(), 1u);
}

TEST_F(RecentDocumentsTest, aPointOnTheRowPicksItsDocumentAndAClickOpensIt) {
    const std::string first = saved("curvyRecentFirst.curvy", 200.0f, 200.0f);
    const std::string second = saved("curvyRecentSecond.curvy", 200.0f, 200.0f);
    ASSERT_EQ(view().shownCount(), 2u);
    const Rect tile = view().tileRect(1);
    EXPECT_EQ(view().indexAt(Point(tile.left() + 5.0f, tile.top() + 5.0f)), 1);
    EXPECT_EQ(view().indexAt(Point(tile.left() + 5.0f, tile.bottom() + 20.0f)), -1) << "below the bar is the dock's";
    EXPECT_GT(view().addRect().left(), tile.right());
    EXPECT_GT(view().listRect().left(), view().addRect().left());

    std::string asked;
    view().onOpen += [&asked](curvy::RecentDocumentsView&, const std::string& path) {
        asked = path;
        return newui::SyncReturn::Ignored;
    };
    runUntilIdle([this, &tile]() { view().onMouseDown(view(), Point(tile.left() + 5.0f, tile.top() + 5.0f), 1, 0); });
    EXPECT_EQ(asked, first);
    EXPECT_EQ(std::filesystem::absolute(window().document().filePath()).lexically_normal().u8string(), first);
    EXPECT_TRUE(view().entries()[0].current) << "now first and open";
    EXPECT_EQ(view().entries()[0].path, first);

    controller().open(first);
    EXPECT_NE(window().workspace().hintKeys().find("is the open document"), std::string::npos);
    (void)second;
}

TEST_F(RecentDocumentsTest, theDockMagnifiesBelowTheBarOverTheCanvasAndClosesAgain) {
    saved("curvyRecentA.curvy", 400.0f, 200.0f);
    saved("curvyRecentB.curvy", 200.0f, 400.0f);
    curvy::RecentDocumentsDock& dock = view().dock();
    EXPECT_TRUE(dock.isRaised());
    EXPECT_FALSE(dock.isVisible());
    const auto& raised = frame_.rootView().raisedViews();
    EXPECT_NE(std::find(raised.begin(), raised.end(), &dock), raised.end());

    const Rect tile = view().tileRect(0);
    bool opened = false;
    runUntilIdle([this, &dock, &tile, &opened]() {
        view().onMouseMove(view(), Point(tile.left() + tile.width() / 2.0f, tile.top() + 4.0f), 0, 0);
        opened = dock.isVisible();
        dock.finishAnimation();
    });
    ASSERT_TRUE(opened);
    ASSERT_TRUE(dock.isVisible());
    EXPECT_EQ(dock.hovered(), 0);
    EXPECT_FLOAT_EQ(dock.magnification(), 1.0f);
    EXPECT_FLOAT_EQ(dock.previewOpen(), 1.0f);
    const std::vector<Rect> tiles = dock.tiles();
    EXPECT_FLOAT_EQ(tiles[0].height(), DockMetrics().tileHeight * DockMetrics().maxScale);
    const Rect card = dock.previewCard();
    EXPECT_FLOAT_EQ(card.width(), curvy::RecentDocumentsDock::kPreviewSide / 2.0f + 12.0f) << "the newest, B, a portrait page: 128 wide";
    EXPECT_FLOAT_EQ(card.height(), curvy::RecentDocumentsDock::kPreviewSide + 12.0f + curvy::RecentDocumentsDock::kCaption) << "and 256 tall";
    EXPECT_GT(card.top(), view().bounds().height()) << "the preview lies below the bar";

    // Below the bar, over a magnified snapshot and over the preview: the dock. Beside them: whatever is underneath.
    newui::RootView& root = frame_.rootView();
    const Point dockOrigin = dock.localToRoot(Point(0.0f, 0.0f));
    newui::Point local;
    EXPECT_EQ(root.hitTest(dockOrigin + Point(tiles[0].left() + 4.0f, tiles[0].bottom() - 4.0f), local), &dock);
    EXPECT_EQ(root.hitTest(dockOrigin + Point(card.left() + card.width() / 2.0f, card.top() + card.height() / 2.0f), local), &dock);
    EXPECT_NE(root.hitTest(dockOrigin + Point(card.right() + 30.0f, card.top() + 30.0f), local), &dock);

    runUntilIdle([&dock]() {
        dock.close();
        dock.finishAnimation();
    });
    EXPECT_FALSE(dock.isVisible());
    EXPECT_EQ(dock.hovered(), -1);
}

TEST_F(RecentDocumentsTest, theDockClosesWhenThePointerGoesBeforeItReachedTheDock) {
    saved("curvyRecentA.curvy", 400.0f, 200.0f);
    curvy::RecentDocumentsDock& dock = view().dock();
    const Rect tile = view().tileRect(0);
    const Point over(tile.left() + tile.width() / 2.0f, tile.top() + 4.0f);
    runUntilIdle([this, &dock, over]() {
        view().onMouseMove(view(), over, 0, 0);
        view().onMouseLeft(view(), Point(over.x, 400.0f), 0, 0);
        dock.finishAnimation();
    });
    EXPECT_FALSE(dock.isVisible());

    // From the row onto the dock: the row is left first, and the dock stays open with its preview.
    runUntilIdle([this, &dock, over]() {
        view().onMouseMove(view(), over, 0, 0);
        view().onMouseLeft(view(), over, 0, 0);
        dock.onMouseEntered(dock, Point(over.x - dock.bounds().left(), over.y), 0, 0);
        dock.finishAnimation();
    });
    EXPECT_TRUE(dock.isVisible());
    EXPECT_FLOAT_EQ(dock.previewOpen(), 1.0f);
}
