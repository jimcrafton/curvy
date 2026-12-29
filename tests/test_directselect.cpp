#include "curvy/document/pathediting.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/tools/directselecttool.h"
#include "curvy/ui/tools/selecttool.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/runloop.h>
#include <newui/uiinputmanager.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::PointSelection;
    using curvy::PointType;

    // An open curve through (100, 100), (200, 100) and (300, 100), its middle anchor smooth with handles 20 back and 40 on; a filled square
    // from (100, 200) to (200, 300).
    class DirectSelectTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Points", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            curvy::SketchDocument::PathLook line;
            line.hasFill = false;
            line.hasStroke = true;
            wave_ = add({{100, 100}, {130, 70}, {180, 100}, {200, 100}, {240, 100}, {270, 130}, {300, 100}}, false, true, line);
            square_ = add({{100, 200}, {200, 200}, {200, 300}, {100, 300}}, true, false, curvy::SketchDocument::PathLook());
            window().runCommand("tool.directSelect");
        }

        NodeRef add(const std::vector<std::pair<float, float>>& at, bool closed, bool cubic, const curvy::SketchDocument::PathLook& look) {
            std::vector<curvy::SketchDocument::PathPoint> points;
            for (const auto& [x, y] : at) {
                points.push_back({x, y});
            }
            return curvy::storedPathOf(document(), document().addPath(layer_, points, closed, cubic, look));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::DirectSelectTool& tool() { return static_cast<curvy::DirectSelectTool&>(*window().tools().find("directSelect")); }
        newui::UndoStack& undo() { return document().undoStack(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void press(double x, double y, std::uint32_t keys = 0) { window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void click(double x, double y, std::uint32_t keys = 0) {
            press(x, y, keys);
            release(x, y, keys);
        }
        void drag(double x0, double y0, double x1, double y1, std::uint32_t keys = 0) {
            press(x0, y0, keys);
            moveTo((x0 + x1) / 2.0, (y0 + y1) / 2.0, keys);
            moveTo(x1, y1, keys);
            release(x1, y1, keys);
        }
        void hover(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), 0, keys); }
        bool key(std::uint32_t vk, std::uint32_t mask = 0) { return canvas().filterKey(mask, vk); }

        curvy::PathShape shape(const NodeRef& node) { return curvy::pathShapeOf(document(), node).value(); }
        // An anchor's place in the document.
        BLPoint anchor(const NodeRef& node, std::size_t number) {
            const curvy::PathShape found = shape(node);
            return found.shown(found.points.anchor(*found.points.find(number)).at);
        }
        void expectAt(const BLPoint& got, double x, double y, double within = 0.6) {
            EXPECT_NEAR(got.x, x, within);
            EXPECT_NEAR(got.y, y, within);
        }
        std::size_t selected() {
            std::size_t count = 0;
            for (const PointSelection& part : selection().points()) {
                count += part.anchors.size();
            }
            return count;
        }
        curvy::ToolOption option(const std::string& id) {
            for (const curvy::ToolOption& one : tool().options()) {
                if (one.id == id) {
                    return one;
                }
            }
            ADD_FAILURE() << "no option " << id;
            return {};
        }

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

        newui::PenState pen_;
        NodeRef layer_, wave_, square_;
    };

}

TEST_F(DirectSelectTest, clicksSelectAnchorsAndSegmentsAndShiftAddsOrRemoves) {
    click(200, 100);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{wave_, {1}}}));
    EXPECT_TRUE(selection().contains(document().itemOf(wave_))) << "the panels follow";
    click(300, 100, newui::kmShift);
    EXPECT_EQ(selected(), 2u);
    click(200, 200, newui::kmShift);
    EXPECT_EQ(selection().points().size(), 2u) << "two paths";
    click(300, 100, newui::kmShift);
    EXPECT_EQ(selected(), 2u) << "taken out again";
    click(150, 200);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{square_, {0, 1}}})) << "a segment is its two anchors";
    click(150, 250);
    EXPECT_TRUE(selection().points().empty()) << "a fill shows its path's anchors";
    EXPECT_TRUE(selection().contains(document().itemOf(square_)));
    click(200, 100);
    click(500, 600);
    EXPECT_TRUE(selection().points().empty() && selection().empty());
    click(200, 100);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_TRUE(selection().points().empty() && selection().empty());
}

TEST_F(DirectSelectTest, draggingAnAnchorMovesItWithItsHandlesAsOneStep) {
    const std::size_t steps = undo().depth();
    drag(200, 100, 210, 130);
    expectAt(anchor(wave_, 1), 210, 130);
    const curvy::PathShape moved = shape(wave_);
    expectAt(moved.points.anchor({0, 1}).in, 190, 130);
    expectAt(moved.points.anchor({0, 1}).out, 250, 130);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Move Points");
    undo().undo();
    expectAt(anchor(wave_, 1), 200, 100, 1e-4);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{wave_, {1}}})) << "kept through undo";
    undo().redo();
    expectAt(anchor(wave_, 1), 210, 130);
    EXPECT_EQ(selected(), 1u);
}

TEST_F(DirectSelectTest, aDragThatComesBackMakesNoStepAndEscapeDropsOne) {
    const std::size_t steps = undo().depth();
    press(200, 100);
    moveTo(230, 150);
    moveTo(200, 100);
    release(200, 100);
    EXPECT_EQ(undo().depth(), steps);
    press(200, 100);
    moveTo(230, 150);
    EXPECT_TRUE(key(newui::vkEscape));
    expectAt(anchor(wave_, 1), 200, 100, 1e-4);
    release(230, 150);
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_EQ(selected(), 1u);
}

TEST_F(DirectSelectTest, handlesFollowTheTypeAndAltBreaksThem) {
    click(200, 100);
    drag(240, 100, 200, 150);
    expectAt(shape(wave_).points.anchor({0, 1}).in, 200, 80);
    undo().undo();
    drag(240, 100, 200, 150, newui::kmAlt);
    const curvy::PathAnchor broken = shape(wave_).points.anchor({0, 1});
    expectAt(broken.in, 180, 100);
    expectAt(broken.out, 200, 150);
    EXPECT_EQ(broken.type, PointType::Corner);
    EXPECT_EQ(undo().undoDescription(), "Break Handle");
}

TEST_F(DirectSelectTest, altDragPullsHandlesOutOfACorner) {
    drag(200, 200, 220, 210, newui::kmAlt);
    const curvy::PathAnchor pulled = shape(square_).points.anchor({0, 1});
    expectAt(pulled.at, 200, 200);
    expectAt(pulled.out, 220, 210);
    expectAt(pulled.in, 180, 190);
    EXPECT_EQ(pulled.type, PointType::Symmetric);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{square_, {1}}})) << "the numbers hold when straight lines become curves";
    undo().undo();
    EXPECT_FALSE(shape(square_).points.contours()[0].cubic);
    EXPECT_EQ(selected(), 1u);
}

TEST_F(DirectSelectTest, draggingASegmentBendsItUnderThePointer) {
    drag(150, 200, 150, 170);
    const curvy::PathHit hit = tool().hitAt(at(150, 170));
    EXPECT_EQ(hit.kind, curvy::PathHit::Kind::Segment) << "the curve passes where the drag ended";
    expectAt(anchor(square_, 0), 100, 200, 1e-4);
    expectAt(anchor(square_, 1), 200, 200, 1e-4);
    EXPECT_EQ(undo().undoDescription(), "Bend Segment");
}

TEST_F(DirectSelectTest, aMarqueeTakesTheAnchorsOfEveryPathAndTheyMoveTogether) {
    drag(190, 80, 320, 220);   // the wave's last two and the square's second
    EXPECT_EQ(selected(), 3u);
    EXPECT_EQ(selection().points().size(), 2u);
    const std::size_t steps = undo().depth();
    drag(200, 200, 205, 220);
    expectAt(anchor(square_, 1), 205, 220);
    expectAt(anchor(wave_, 1), 205, 120);
    expectAt(anchor(wave_, 2), 305, 120);
    expectAt(anchor(wave_, 0), 100, 100, 1e-4);
    EXPECT_EQ(undo().depth(), steps + 1);
    drag(80, 290, 120, 320, newui::kmShift);
    EXPECT_EQ(selected(), 4u) << "Shift adds";
    click(200 + 5, 220);
    EXPECT_EQ(selected(), 1u) << "a click on one of several selects it alone";
}

TEST_F(DirectSelectTest, arrowsNudgeByOneAndTenAndRunsMerge) {
    click(200, 100);
    const std::size_t steps = undo().depth();
    EXPECT_TRUE(key(newui::vkRightArrow));
    expectAt(anchor(wave_, 1), 201, 100, 1e-3);
    EXPECT_TRUE(key(newui::vkDownArrow, newui::kmShift));
    expectAt(anchor(wave_, 1), 201, 110, 1e-3);
    EXPECT_EQ(undo().depth(), steps + 1) << "nudges in a row are one step";
    undo().undo();
    expectAt(anchor(wave_, 1), 200, 100, 1e-3);
}

TEST_F(DirectSelectTest, deleteJoinsWhatIsLeftDownToRemovingThePath) {
    const std::size_t steps = undo().depth();
    click(200, 100);
    EXPECT_TRUE(key(newui::vkDelete));
    EXPECT_EQ(shape(wave_).points.anchorCount(), 2u);
    EXPECT_TRUE(selection().points().empty());
    EXPECT_EQ(undo().depth(), steps + 1);
    click(200, 200);
    EXPECT_TRUE(key(newui::vkDelete));
    EXPECT_EQ(shape(square_).points.anchorCount(), 3u);
    EXPECT_TRUE(shape(square_).points.contours()[0].closed);

    const NodeRef item = document().itemOf(wave_);
    drag(80, 80, 320, 120);   // both ends of the wave
    ASSERT_EQ(selected(), 2u);
    const std::size_t before = undo().depth();
    window().runCommand("edit.delete");
    EXPECT_FALSE(document().hasNode(item)) << "the shape goes with its last points";
    EXPECT_EQ(undo().depth(), before + 1);
    undo().undo();
    EXPECT_TRUE(document().hasNode(item));
    EXPECT_EQ(shape(wave_).points.anchorCount(), 2u);
}

TEST_F(DirectSelectTest, pointsAreEditedThroughAGroupThatIsTurned) {
    const NodeRef group = document().groupItems({square_});
    square_ = curvy::storedPathOf(document(), document().itemsOf(group).front());   // it is in the group's network now
    ASSERT_TRUE(square_.valid());
    ASSERT_TRUE(document().transformItems({group}, jitnodes::Matrix2D::rotation(0.5), "Turn", curvy::TransformMode::Object).changed == 1);
    const BLPoint corner = anchor(square_, 2);
    for (const curvy::TransformMode mode : {curvy::TransformMode::Object, curvy::TransformMode::Local}) {
        selection().setTransformMode(mode);
        drag(corner.x + 20, corner.y + 20, corner.x - 8, corner.y - 8);
        EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{square_, {2}}})) << "the marquee is the document's, not the group's";
        drag(corner.x, corner.y, corner.x + 30, corner.y - 5);
        expectAt(anchor(square_, 2), corner.x + 30, corner.y - 5);
        undo().undo();
    }
}

TEST_F(DirectSelectTest, liveShapesAndTextsRefuseWithTheHint) {
    curvy::SketchDocument::PathLook look;
    const NodeRef rect = document().addShape(layer_, "rect", {{"x", 400.0f}, {"y", 400.0f}, {"width", 100.0f}, {"height", 60.0f}}, look);
    const NodeRef text = document().addText(layer_, "H", 100.0f, 500.0f, "", 96.0f, look);
    for (const NodeRef& live : {rect, text}) {
        const std::size_t steps = undo().depth();
        const BLPoint corner = anchor(live, 0);
        hover(corner.x, corner.y);
        EXPECT_NE(tool().badge().find("PI-27"), std::string::npos);
        drag(corner.x, corner.y, corner.x + 30, corner.y + 30);
        EXPECT_NE(window().workspace().hintKeys().find("a live shape: point edits come with the edit node (PI-27)"), std::string::npos);
        EXPECT_EQ(selected(), 1u) << "it can be selected";
        EXPECT_FALSE(tool().nudge(1, 0, false));
        EXPECT_FALSE(tool().deletePoints());
        EXPECT_EQ(undo().depth(), steps);
        expectAt(anchor(live, 0), corner.x, corner.y, 1e-3);
    }
}

TEST_F(DirectSelectTest, lockedShapesArePassedOver) {
    document().setObjectLocked(layer_, true);
    click(200, 100);
    EXPECT_TRUE(selection().points().empty());
    drag(80, 80, 320, 120);
    EXPECT_TRUE(selection().points().empty());
}

TEST_F(DirectSelectTest, badgesSayWhatAPressDoes) {
    hover(200, 100);
    EXPECT_EQ(tool().badge(), "move point");
    hover(200, 100, newui::kmAlt);
    EXPECT_EQ(tool().badge(), "move point") << "it has handles";
    hover(200, 200, newui::kmAlt);
    EXPECT_EQ(tool().badge(), "pull handles");
    hover(150, 200);
    EXPECT_EQ(tool().badge(), "bend");
    click(200, 100);
    hover(240, 100);
    EXPECT_EQ(tool().badge(), "handle");
    hover(240, 100, newui::kmAlt);
    EXPECT_EQ(tool().badge(), "break handle");
    hover(500, 600);
    EXPECT_EQ(tool().badge(), "");
}

TEST_F(DirectSelectTest, theHandlesOfTheNeighboursShowAndAllOfThemWithTheViewOption) {
    curvy::PathPicker picker(document(), selection());
    click(100, 100);
    const auto shown = picker.shape(wave_);
    EXPECT_EQ(picker.handles(*shown, false).size(), 2u) << "its own and the next anchor's near one";
    EXPECT_EQ(picker.handles(*shown, true).size(), 4u);
    EXPECT_EQ(tool().hitAt(at(240, 100)).kind, curvy::PathHit::Kind::None);
    window().runCommand("view.allHandles");
    EXPECT_EQ(tool().hitAt(at(240, 100)).kind, curvy::PathHit::Kind::Handle);
    window().runCommand("view.allHandles");
}

TEST_F(DirectSelectTest, theCardShowsAndSetsPlaceTypeAndLengths) {
    EXPECT_FALSE(option("pointX").enabled());
    EXPECT_EQ(tool().optionsNote(), "No point selected");
    click(200, 100);
    EXPECT_EQ(tool().optionsNote(), "1 point selected");
    EXPECT_EQ(option("pointType").get(), 1.0) << "smooth";
    EXPECT_TRUE(option("pointX").setText("220"));
    expectAt(anchor(wave_, 1), 220, 100, 1e-3);
    EXPECT_TRUE(option("handleOut").setText("80"));
    expectAt(shape(wave_).points.anchor({0, 1}).out, 300, 100, 1e-3);
    option("pointType").set(2.0);
    EXPECT_EQ(shape(wave_).points.anchor({0, 1}).type, PointType::Symmetric);
    EXPECT_FALSE(option("pointY").setText("far"));

    const std::size_t steps = undo().depth();
    double value = 0.0;
    ASSERT_TRUE(option("pointY").scrubBegin(value));
    EXPECT_NEAR(value, 100.0, 1e-3);
    option("pointY").scrubChange(value + 5.0);
    option("pointY").scrubChange(value + 12.0);
    option("pointY").scrubEnd(true);
    expectAt(anchor(wave_, 1), 220, 112, 1e-3);
    EXPECT_EQ(undo().depth(), steps + 1);

    drag(80, 80, 320, 140);
    EXPECT_EQ(selected(), 3u);
    EXPECT_EQ(option("pointType").get(), 3.0) << "of several types";
    EXPECT_FALSE(option("handleIn").enabled());
    EXPECT_TRUE(option("pointX").setText("50"));
    expectAt(anchor(wave_, 0), 50, 100, 1e-3);
    expectAt(anchor(wave_, 2), 250, 100, 1e-3);
}

TEST_F(DirectSelectTest, theKeyChoosesItAndTheSelectToolHasTheShapes) {
    window().runCommand("tool.select");
    auto& input = newui::UIInputManager::instance();
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), 0, newui::vkLetterA));
    EXPECT_EQ(window().tools().current()->id(), "directSelect");
    drag(190, 80, 320, 220);
    window().runCommand("tool.select");
    EXPECT_EQ(selection().items().size(), 2u);
    EXPECT_EQ(selected(), 3u);
    window().runCommand("tool.directSelect");
    EXPECT_EQ(selected(), 3u) << "still there on coming back";
    window().runCommand("tool.select");
    selection().clear();
    window().runCommand("tool.directSelect");
    EXPECT_TRUE(selection().points().empty()) << "what was deselected meanwhile is let go";
}

TEST_F(DirectSelectTest, thePointSelectionIsSavedWithTheView) {
    click(200, 100);
    click(200, 200, newui::kmShift);
    const std::filesystem::path file = curvytest::tempFile("curvyPoints.curvy");
    std::filesystem::remove(file);
    runUntilIdle([&]() { window().saveFile(file.u8string()); });
    ASSERT_TRUE(std::filesystem::exists(file));
    window().newDocument("Other", 612.0f, 792.0f);
    EXPECT_TRUE(selection().points().empty());
    runUntilIdle([&]() { window().openFile(file.u8string()); });
    ASSERT_EQ(selection().points().size(), 2u);
    for (const PointSelection& part : selection().points()) {
        EXPECT_EQ(part.anchors, (std::set<std::size_t>{1}));
        EXPECT_TRUE(curvy::storedPathOf(document(), part.node).valid());
    }
    std::filesystem::remove(file);
}
