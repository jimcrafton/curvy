#include "curvy/document/selectionmodel.h"
#include "curvy/ui/tools/boxhandles.h"
#include "curvy/ui/tools/selecttool.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

    // ED-06: the Select tool moves, nudges, scales and rotates the selection. Two circles of radius 30, at (100, 100) and (300, 100).
    class SelectTransformTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Transform", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = window().document().addLayer();
            first_ = window().document().addCircle(layer_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            second_ = window().document().addCircle(layer_, 300.0f, 100.0f, 30.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::SelectTool& tool() { return static_cast<curvy::SelectTool&>(*window().tools().find("select")); }
        newui::UndoStack& undo() { return document().undoStack(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        bool press(double x, double y, std::uint32_t keys = 0) { return window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void drag(std::vector<std::pair<double, double>> path, std::uint32_t keys = 0) {
            press(path.front().first, path.front().second, keys);
            for (std::size_t i = 1; i < path.size(); ++i) {
                moveTo(path[i].first, path[i].second, keys);
            }
            release(path.back().first, path.back().second, keys);
        }
        std::array<double, 4> box(const curvy::NodeRef& item) {
            std::array<double, 4> b{};
            EXPECT_TRUE(document().itemsBox({item}, b[0], b[1], b[2], b[3]));
            return b;
        }
        void expectBox(const std::array<double, 4>& got, const std::array<double, 4>& wanted) {
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_NEAR(got[i], wanted[i], 0.6) << "side " << i;
            }
        }

        newui::PenState pen_;
        curvy::NodeRef layer_, first_, second_;
    };

}

TEST_F(SelectTransformTest, aDragOnAShapeSelectsAndMovesItAsOneUndoStep) {
    const std::size_t steps = undo().depth();
    drag({{100.0, 100.0}, {120.0, 105.0}, {150.0, 120.0}});
    EXPECT_FALSE(selection().empty()) << "the press selected it first";
    expectBox(box(first_), {120.0, 90.0, 180.0, 150.0});
    expectBox(box(second_), {270.0, 70.0, 330.0, 130.0});
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Move");
    undo().undo();
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
}

TEST_F(SelectTransformTest, aDragOnOneOfSeveralSelectedMovesThemAllAndAClickSelectsItAlone) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    press(300.0, 100.0, newui::kmShift);
    release(300.0, 100.0, newui::kmShift);
    ASSERT_EQ(selection().items().size(), 2u);
    drag({{115.0, 100.0}, {115.0, 140.0}});   // off the circle's pivot mark at its centre (ED-07), which a press there would move
    expectBox(box(first_), {70.0, 110.0, 130.0, 170.0});
    expectBox(box(second_), {270.0, 110.0, 330.0, 170.0});
    EXPECT_EQ(undo().undoDescription(), "Move 2 shapes");
    EXPECT_EQ(selection().items().size(), 2u);

    press(115.0, 140.0);
    release(115.0, 140.0);
    EXPECT_EQ(selection().items().size(), 1u) << "a click without a drag selects that one alone";
}

TEST_F(SelectTransformTest, inObjectModeADragMovesTheShapeObjectAndInLocalModeTheLocalTransform) {
    window().runCommand("select.objectMode");
    ASSERT_EQ(selection().transformMode(), curvy::TransformMode::Object);
    const curvy::NodeRef object = document().itemOf(first_);
    drag({{115.0, 100.0}, {125.0, 105.0}, {135.0, 110.0}});   // off the pivot mark at the centre
    expectBox(box(first_), {90.0, 80.0, 150.0, 140.0});
    EXPECT_NEAR(document().node(object).getFloat("tx"), 20.0f, 0.6f);
    EXPECT_NEAR(document().node(object).getFloat("ty"), 10.0f, 0.6f);
    EXPECT_FALSE(document().localTransformOf(first_).valid()) << "nothing is added inside the shape object";
    const std::vector<curvy::DimensionEditor::PivotMark> marks = tool().pivotMarks();
    ASSERT_EQ(marks.size(), 1u);
    EXPECT_EQ(marks.front().owner, object) << "the object's own pivot";

    window().runCommand("select.transformMode");
    ASSERT_EQ(selection().transformMode(), curvy::TransformMode::Local);
    drag({{135.0, 110.0}, {145.0, 110.0}});
    EXPECT_NEAR(document().node(object).getFloat("tx"), 20.0f, 0.6f) << "Local mode leaves the object transform";
    const curvy::NodeRef local = document().localTransformOf(first_);
    ASSERT_TRUE(local.valid());
    EXPECT_NEAR(document().node(local).getFloat("tx"), 10.0f, 0.6f);
}

TEST_F(SelectTransformTest, shiftKeepsTheMoveToFortyFiveDegreeSteps) {
    drag({{100.0, 100.0}, {150.0, 110.0}}, newui::kmShift);
    expectBox(box(first_), {120.0, 70.0, 180.0, 130.0});
}

TEST_F(SelectTransformTest, escapeCancelsADragAndPutsEverythingBack) {
    const std::string graph = document().graphToText();
    press(100.0, 100.0);
    const std::size_t steps = undo().depth();
    moveTo(150.0, 150.0);
    ASSERT_TRUE(tool().dragging());
    expectBox(box(first_), {120.0, 120.0, 180.0, 180.0});
    EXPECT_FALSE(tool().readout().empty()) << "the label beside the pointer";
    EXPECT_TRUE(canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(tool().dragging());
    release(150.0, 150.0);
    EXPECT_EQ(document().graphToText(), graph);
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(SelectTransformTest, altDragMovesACopyAsOneDuplicateStepAndCtrlDRepeatsIt) {
    newui::UIInputManager& input = newui::UIInputManager::instance();
    press(100.0, 100.0);
    release(100.0, 100.0);
    const std::size_t steps = undo().depth();
    drag({{115.0, 100.0}, {135.0, 100.0}, {155.0, 100.0}}, newui::kmAlt);   // off the pivot mark at the centre (ED-07)
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Duplicate");
    ASSERT_EQ(document().itemsOf(layer_).size(), 3u);
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
    const curvy::NodeRef copy = selection().primary();
    expectBox(box(copy), {110.0, 70.0, 170.0, 130.0});
    press(155.0, 100.0);   // a click on the copy picks the node inside its shape object: the same item, still repeated
    release(155.0, 100.0);
    EXPECT_EQ(document().itemOf(selection().primary()), document().itemOf(copy));

    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(input.routeHotkeyDown(&frame_.rootView(), newui::kmCtrl, newui::vkLetterD));
    ASSERT_EQ(document().itemsOf(layer_).size(), 4u);
    expectBox(box(selection().primary()), {150.0, 70.0, 210.0, 130.0});

    undo().undo();
    undo().undo();
    EXPECT_EQ(document().itemsOf(layer_).size(), 2u) << "the Alt-drag undoes as one step";
}

TEST_F(SelectTransformTest, arrowKeysNudgeAndNudgesInARowAreOneStep) {
    window().settings().nudgeDistance = 1.0;
    press(100.0, 100.0);
    release(100.0, 100.0);
    const std::size_t steps = undo().depth();
    EXPECT_TRUE(canvas().filterKey(0, newui::vkRightArrow));
    EXPECT_TRUE(canvas().filterKey(0, newui::vkRightArrow));
    EXPECT_TRUE(canvas().filterKey(newui::kmShift, newui::vkDownArrow));
    expectBox(box(first_), {72.0, 80.0, 132.0, 140.0});
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Nudge");

    document().setObjectTransform(layer_, {{"tx", 0.0f}, {"skew", 0.0f}, {"px", 1.0f}});   // another step breaks the run
    EXPECT_TRUE(canvas().filterKey(0, newui::vkLeftArrow));
    EXPECT_EQ(undo().depth(), steps + 3);
    undo().undo();
    expectBox(box(first_), {72.0, 80.0, 132.0, 140.0});
}

TEST_F(SelectTransformTest, aCornerWithShiftScalesInProportionAboutTheOppositeCorner) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    ASSERT_TRUE(tool().handleBox().has_value());
    EXPECT_TRUE(tool().handleAt(BLPoint(130.0, 130.0)).valid);
    drag({{130.0, 130.0}, {150.0, 140.0}, {160.0, 165.0}}, newui::kmShift);
    const auto b = box(first_);
    EXPECT_NEAR(b[0], 70.0, 0.6);
    EXPECT_NEAR(b[1], 70.0, 0.6);
    EXPECT_NEAR(b[2] - b[0], b[3] - b[1], 0.6) << "in proportion";
    EXPECT_GT(b[2], 150.0);
    EXPECT_EQ(undo().undoDescription(), "Scale");
}

TEST_F(SelectTransformTest, anEdgeDraggedPastTheOppositeSideFlips) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    drag({{130.0, 100.0}, {100.0, 100.0}, {40.0, 100.0}});
    expectBox(box(first_), {40.0, 70.0, 70.0, 130.0});
    EXPECT_LT(document().shapeTransform(first_)["sx"] * std::cos(document().shapeTransform(first_)["rot"] * 3.14159265 / 180.0), 0.0)
        << "flipped, not squashed";
}

TEST_F(SelectTransformTest, theKnobRotatesAboutTheCentreInFifteenDegreeStepsWithShift) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    const double knobY = 70.0 - curvy::boxhandles::kRotateOffset / double(canvas().zoom());
    ASSERT_TRUE(tool().handleAt(BLPoint(100.0, knobY)).rotate);
    drag({{100.0, knobY}, {150.0, 60.0}, {196.0, 104.0}}, newui::kmShift);
    EXPECT_NEAR(document().shapeTransform(first_)["rot"], 90.0, 1e-3);
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
    EXPECT_EQ(undo().undoDescription(), "Rotate");
}

namespace {

    using Level = curvy::DimensionEditor::PivotMark::Level;

    // The mark of `owner` (a layer or group), or with kNoNode the first mark of `level`; the copy is kept so it outlives the list.
    std::optional<curvy::DimensionEditor::PivotMark> findMark(const std::vector<curvy::DimensionEditor::PivotMark>& marks, Level level,
                                                             const curvy::NodeRef& owner = curvy::kNoNode) {
        for (const curvy::DimensionEditor::PivotMark& mark : marks) {
            if (mark.level == level && (!owner.valid() || mark.owner == owner)) {
                return mark;
            }
        }
        return std::nullopt;
    }

}

TEST_F(SelectTransformTest, aSelectedShapeShowsOnlyItsOwnPivot) {
    EXPECT_TRUE(tool().pivotMarks().empty()) << "nothing selected";
    press(100.0, 100.0);
    release(100.0, 100.0);
    const std::vector<curvy::DimensionEditor::PivotMark> marks = tool().pivotMarks();
    ASSERT_EQ(marks.size(), 1u) << "not its layer's";
    EXPECT_EQ(marks.front().level, Level::Shape);
    EXPECT_NEAR(marks.front().at.x, 100.0, 0.01) << "a shape with no transform yet shows its centre";
    EXPECT_NEAR(marks.front().at.y, 100.0, 0.01);
}

TEST_F(SelectTransformTest, aSelectionOfSeveralShapesShowsNoPivots) {
    selection().set(first_);
    selection().add(second_);
    ASSERT_TRUE(tool().handleBox().has_value()) << "the box of both";
    EXPECT_TRUE(tool().pivotMarks().empty()) << "each shape's pivot would crowd the box; the knob turns them about its centre";
    selection().set(second_);
    EXPECT_EQ(tool().pivotMarks().size(), 1u) << "one shape again: its pivot";
}

TEST_F(SelectTransformTest, aSelectedLayerShowsOnlyItsObjectPivot) {
    selection().set(layer_);
    const std::vector<curvy::DimensionEditor::PivotMark> marks = tool().pivotMarks();
    ASSERT_EQ(marks.size(), 1u);
    EXPECT_EQ(marks.front().level, Level::Object);
    EXPECT_NEAR(marks.front().at.x, 200.0, 0.05) << "the layer's centre";
    EXPECT_NEAR(marks.front().at.y, 100.0, 0.05);
}

TEST_F(SelectTransformTest, theObjectTransformNodePickedInTheGraphGetsTheBoxAndItsDragsChangeTheLayersTransform) {
    const curvy::NodeRef xform = selection().find(curvy::SelectionModel::Role::ObjectXform, layer_);
    ASSERT_TRUE(xform.valid());
    ASSERT_TRUE(selection().set(xform));
    EXPECT_EQ(document().transformItemOf(xform), layer_);
    const std::optional<BLBox> handles = tool().handleBox();
    ASSERT_TRUE(handles.has_value()) << "the layer's box";
    EXPECT_NEAR(handles->x0, 70.0, 0.6);
    EXPECT_NEAR(handles->x1, 330.0, 0.6);
    const std::vector<curvy::DimensionEditor::PivotMark> marks = tool().pivotMarks();
    ASSERT_EQ(marks.size(), 1u);
    EXPECT_EQ(marks.front().level, Level::Object);

    drag({{300.0, 100.0}, {310.0, 110.0}, {320.0, 140.0}});
    expectBox(box(first_), {90.0, 110.0, 150.0, 170.0});
    expectBox(box(second_), {290.0, 110.0, 350.0, 170.0});
    EXPECT_TRUE(selection().contains(xform)) << "the press on a circle inside it kept the selection";
    EXPECT_FALSE(document().localTransformOf(first_).valid()) << "the layer's transform moved, not the circles'";
    EXPECT_NEAR(document().node(xform).getFloat("tx"), 20.0, 0.6);

    const double knobY = 110.0 - curvy::boxhandles::kRotateOffset / double(canvas().zoom());
    drag({{220.0, knobY}, {260.0, knobY}, {360.0, 140.0}}, newui::kmShift);
    EXPECT_NEAR(document().node(xform).getFloat("rot"), 90.0, 1e-3) << "the knob turns the layer about its pivot";
    expectBox(box(first_), {190.0, 10.0, 250.0, 70.0});
}

TEST_F(SelectTransformTest, aClickOnAShapeInsideASelectedLayerSelectsTheShapeAndADragMovesTheLayer) {
    selection().set(layer_);
    press(115.0, 100.0);   // beside the shape's pivot mark, which only shows once it is selected
    release(115.0, 100.0);
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(document().transformItemOf(selection().primary()), document().transformItemOf(first_));

    selection().set(layer_);
    drag({{100.0, 100.0}, {110.0, 100.0}, {130.0, 100.0}});
    EXPECT_EQ(selection().items(), std::vector<curvy::NodeRef>{layer_});
    expectBox(box(first_), {100.0, 70.0, 160.0, 130.0});
    expectBox(box(second_), {300.0, 70.0, 360.0, 130.0});
}

TEST_F(SelectTransformTest, draggingAPivotMovesItAloneAsOneUndoStepAndTheKnobTurnsAboutIt) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    const std::size_t steps = undo().depth();
    drag({{100.0, 100.0}, {120.0, 120.0}, {131.0, 129.0}});
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Move Pivot");
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
    const auto moved = findMark(tool().pivotMarks(), Level::Shape);
    ASSERT_TRUE(moved.has_value());
    EXPECT_NEAR(moved->at.x, 130.0, 0.01) << "snapped to the box's corner";
    EXPECT_NEAR(moved->at.y, 130.0, 0.01);

    const double knobY = 70.0 - curvy::boxhandles::kRotateOffset / double(canvas().zoom());
    drag({{100.0, knobY}, {150.0, 60.0}, {196.0, 104.0}}, newui::kmShift);
    expectBox(box(first_), {130.0, 70.0, 190.0, 130.0});   // turned 90 degrees about (130, 130)
    const auto after = findMark(tool().pivotMarks(), Level::Shape);
    ASSERT_TRUE(after.has_value());
    EXPECT_NEAR(after->at.x, 130.0, 0.05) << "the pivot stays where it was";
    EXPECT_NEAR(after->at.y, 130.0, 0.05);

    undo().undo();
    undo().undo();
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
    const auto back = findMark(tool().pivotMarks(), Level::Shape);
    ASSERT_TRUE(back.has_value());
    EXPECT_NEAR(back->at.x, 100.0, 0.05);
}

TEST_F(SelectTransformTest, altTurnsTheKnobAboutTheBoxCentreEvenWithAPivotElsewhere) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    drag({{100.0, 100.0}, {131.0, 129.0}});
    const double knobY = 70.0 - curvy::boxhandles::kRotateOffset / double(canvas().zoom());
    drag({{100.0, knobY}, {150.0, 60.0}, {196.0, 104.0}}, newui::kmShift | newui::kmAlt);
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
    EXPECT_NEAR(document().shapeTransform(first_)["rot"], 90.0, 1e-3);
}

TEST_F(SelectTransformTest, escapeCancelsAPivotDragAndADoubleClickCentresThePivot) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    const std::string graph = document().graphToText();
    press(100.0, 100.0);
    moveTo(140.0, 112.0, newui::kmCtrl);
    ASSERT_TRUE(tool().dragging());
    EXPECT_TRUE(tool().keyDown(curvy::ToolKeyEvent{newui::vkEscape, 0}));
    release(140.0, 112.0);
    EXPECT_EQ(document().graphToText(), graph);

    drag({{100.0, 100.0}, {120.0, 110.0}, {140.0, 112.0}}, newui::kmCtrl);
    const auto moved = findMark(tool().pivotMarks(), Level::Shape);
    ASSERT_TRUE(moved.has_value());
    EXPECT_NEAR(moved->at.x, 140.0, 0.6) << "Ctrl: no snapping";
    curvy::ToolEvent click;
    click.view = at(moved->at.x, moved->at.y);
    click.document = moved->at;
    EXPECT_TRUE(tool().inputDoubleClick(click));
    const auto centred = findMark(tool().pivotMarks(), Level::Shape);
    ASSERT_TRUE(centred.has_value());
    EXPECT_NEAR(centred->at.x, 100.0, 0.05);
    EXPECT_NEAR(centred->at.y, 100.0, 0.05);
    EXPECT_EQ(undo().undoDescription(), "Move Pivot");
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
}

TEST_F(SelectTransformTest, aGroupsPivotIsTheObjectLevelMarkAndMovesItsTransformsPivot) {
    const curvy::NodeRef group = document().groupItems({first_, second_});
    selection().selectNodes({group}, curvy::SelectionModel::Combine::Replace);
    const auto mark = findMark(tool().pivotMarks(), Level::Object, group);
    ASSERT_TRUE(mark.has_value());
    EXPECT_NEAR(mark->at.x, 200.0, 0.05) << "the centre of both circles";
    drag({{mark->at.x, mark->at.y}, {250.0, 90.0}, {270.0, 70.0}});
    const auto moved = findMark(tool().pivotMarks(), Level::Object, group);
    ASSERT_TRUE(moved.has_value());
    EXPECT_NEAR(moved->at.x, 270.0, 0.6);
    EXPECT_NEAR(moved->at.y, 70.0, 0.6);
    expectBox(box(group), {70.0, 70.0, 330.0, 130.0});
}

TEST_F(SelectTransformTest, aDoubleClickOnAPivotAlreadyAtTheCentreDoesWhatADoubleClickThereWouldDo) {
    const curvy::NodeRef group = document().groupItems({first_});
    selection().selectNodes({group}, curvy::SelectionModel::Combine::Replace);
    const auto mark = findMark(tool().pivotMarks(), Level::Object, group);
    ASSERT_TRUE(mark.has_value());
    const std::size_t steps = undo().depth();
    curvy::ToolEvent click;
    click.view = at(mark->at.x, mark->at.y);
    click.document = mark->at;
    EXPECT_TRUE(tool().inputDoubleClick(click));
    EXPECT_EQ(selection().isolation(), group) << "entered the group, as a double-click on it does";
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(SelectTransformTest, noHandlesForALockedSelection) {
    press(100.0, 100.0);
    release(100.0, 100.0);
    ASSERT_TRUE(tool().handleBox().has_value());
    document().setObjectLocked(layer_, true);
    EXPECT_FALSE(tool().handleBox().has_value());
    EXPECT_FALSE(canvas().filterKey(0, newui::vkRightArrow) && undo().undoDescription() == "Nudge");
    expectBox(box(first_), {70.0, 70.0, 130.0, 130.0});
}
