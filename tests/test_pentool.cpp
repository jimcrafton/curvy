#include "curvy/document/pathediting.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/ui/tools/pentool.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

    using curvy::NodeRef;
    using curvy::PathAnchor;
    using curvy::PointType;

    BLPoint on(const curvy::PathContour& contour, std::size_t segment, double t) {
        BLPoint p[4];
        contour.curve(segment, p);
        const double u = 1.0 - t;
        const double a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
        return BLPoint(a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y);
    }

    class PenToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Pen", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            layer_ = document().addLayer();
            window().runCommand("tool.pen");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::PenTool& tool() { return static_cast<curvy::PenTool&>(*window().tools().find("pen")); }
        newui::UndoStack& undo() { return document().undoStack(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        // Ctrl: nothing snaps, so the numbers are the pointer's.
        void press(double x, double y, std::uint32_t keys = newui::kmCtrl) { window().pressed(pen_, at(x, y), newui::mbmLeftButton, keys); }
        void moveTo(double x, double y, std::uint32_t keys = newui::kmCtrl) { canvas().onMouseMove(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void release(double x, double y, std::uint32_t keys = newui::kmCtrl) { canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, keys); }
        void hover(double x, double y, std::uint32_t keys = newui::kmCtrl) { canvas().onMouseMove(canvas(), at(x, y), 0, keys); }
        void click(double x, double y, std::uint32_t keys = newui::kmCtrl) {
            hover(x, y, keys);
            press(x, y, keys);
            release(x, y, keys);
        }
        void drag(double x0, double y0, double x1, double y1, std::uint32_t keys = newui::kmCtrl) {
            press(x0, y0, keys);
            moveTo((x0 + x1) / 2.0, (y0 + y1) / 2.0, keys);
            moveTo(x1, y1, keys);
            release(x1, y1, keys);
        }
        bool key(std::uint32_t vk, std::uint32_t mask = 0) { return canvas().filterKey(mask, vk); }

        std::vector<NodeRef> items() { return document().itemsOf(layer_); }
        curvy::PathShape shape(const NodeRef& item) { return curvy::pathShapeOf(document(), item).value(); }
        curvy::PathShape only() {
            EXPECT_EQ(items().size(), 1u);
            return shape(items().front());
        }
        const PathAnchor& anchor(const curvy::PathShape& found, std::size_t i) { return found.points.contours().front().anchors[i]; }
        void expectAt(const BLPoint& got, double x, double y, double within = 0.6) {
            EXPECT_NEAR(got.x, x, within);
            EXPECT_NEAR(got.y, y, within);
        }
        // An open path of corners through (100, y), (200, y) and (300, y), not selected.
        NodeRef line(float y) {
            const NodeRef made = document().addPath(layer_, {{100, y}, {200, y}, {300, y}}, false, false, stroked());
            return document().itemOf(made);
        }
        static curvy::SketchDocument::PathLook stroked() {
            curvy::SketchDocument::PathLook look;
            look.hasFill = false;
            look.hasStroke = true;
            return look;
        }

        newui::PenState pen_;
        NodeRef layer_;
    };

}

TEST_F(PenToolTest, clicksAndEnterMakeAnOpenPolylineAsOneStep) {
    window().settings().nextFill = std::nullopt;
    window().settings().nextStroke = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
    const std::size_t steps = undo().depth();
    click(100, 100);
    click(200, 120);
    click(250, 200);
    EXPECT_TRUE(items().empty()) << "nothing is in the document while it is drawn";
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_TRUE(key(newui::vkReturn));
    const curvy::PathShape made = only();
    ASSERT_EQ(made.points.anchorCount(), 3u);
    EXPECT_FALSE(made.points.contours().front().closed);
    EXPECT_FALSE(made.points.contours().front().cubic);
    expectAt(anchor(made, 1).at, 200, 120);
    EXPECT_EQ(anchor(made, 1).type, PointType::Corner);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Add Path");
    ASSERT_EQ(selection().items().size(), 1u);
    EXPECT_EQ(document().itemOf(selection().primary()), made.item);
    hover(150, 110);
    EXPECT_EQ(tool().badge(), "add point") << "it can be worked on at once";
    EXPECT_EQ(document().itemLabel(made.item), "Path 1");
    const auto stroke = document().shapeColor(made.node, curvy::SketchDocument::LookKind::Stroke);
    ASSERT_TRUE(stroke.has_value()) << "the current stroke";
    EXPECT_FLOAT_EQ(stroke->r, 1.0f);
    EXPECT_FALSE(document().shapeColor(made.node, curvy::SketchDocument::LookKind::Fill).has_value()) << "and no fill, as none is current";
    undo().undo();
    EXPECT_TRUE(items().empty());
}

TEST_F(PenToolTest, aDragMakesASymmetricAnchorAndShiftKeeps45Degrees) {
    drag(100, 100, 130, 80);
    drag(200, 100, 230, 104, newui::kmCtrl | newui::kmShift);
    click(300, 109, newui::kmCtrl | newui::kmShift);
    key(newui::vkReturn);
    const curvy::PathShape made = only();
    expectAt(anchor(made, 0).out, 130, 80);
    EXPECT_EQ(anchor(made, 1).type, PointType::Symmetric);
    expectAt(anchor(made, 1).out, 230, 100);
    expectAt(anchor(made, 1).in, 170, 100);
    expectAt(anchor(made, 2).at, 300, 100, 0.6);
}

TEST_F(PenToolTest, altBreaksTheHandleAndSpaceMovesTheAnchor) {
    click(100, 100);
    press(200, 100);
    moveTo(230, 100);
    moveTo(200, 150, newui::kmCtrl | newui::kmAlt);
    release(200, 150, newui::kmCtrl | newui::kmAlt);
    expectAt(tool().drawn().back().in, 170, 100);
    expectAt(tool().drawn().back().out, 200, 150);
    EXPECT_EQ(tool().drawn().back().type, PointType::Corner);

    press(300, 100);
    moveTo(320, 100);
    EXPECT_TRUE(key(newui::vkSpaceBar));
    moveTo(330, 140);
    expectAt(tool().drawn().back().at, 310, 140);
    expectAt(tool().drawn().back().out, 330, 140);
    canvas().onKeyUp(canvas(), 0, 0, 0, newui::vkSpaceBar);
    moveTo(310, 180);
    release(310, 180);
    EXPECT_FALSE(window().menu().isOpen()) << "that Space was not a tap for the ring";
    expectAt(tool().drawn().back().at, 310, 140);
    expectAt(tool().drawn().back().out, 310, 180);
}

TEST_F(PenToolTest, aClickOnTheFirstAnchorClosesAndADragThereSetsItsInHandle) {
    click(100, 100);
    click(200, 100);
    click(150, 200);
    hover(101, 101);
    EXPECT_EQ(tool().badge(), "close");
    click(101, 101);
    const curvy::PathShape made = only();
    EXPECT_TRUE(made.points.contours().front().closed);
    EXPECT_EQ(made.points.anchorCount(), 3u);
    EXPECT_FALSE(tool().drawing());
    hover(101, 101);
    EXPECT_EQ(window().workspace().hintKeys(), "Add Path") << "a resting pointer leaves the message";
    hover(200, 100);
    EXPECT_NE(window().workspace().hintKeys(), "Add Path");
    undo().undo();

    click(100, 100);
    click(200, 100);
    click(150, 200);
    drag(100, 100, 130, 70);
    const curvy::PathShape dragged = only();
    EXPECT_TRUE(dragged.points.contours().front().closed);
    expectAt(anchor(dragged, 0).in, 70, 130);
    EXPECT_FALSE(anchor(dragged, 0).hasOut());
}

TEST_F(PenToolTest, backspaceAndUndoTakeBackTheLastAnchor) {
    const std::size_t steps = undo().depth();
    click(100, 100);
    click(200, 100);
    click(300, 100);
    EXPECT_TRUE(key(newui::vkBackSpace));
    EXPECT_EQ(tool().drawn().size(), 2u);
    window().runCommand("edit.undo");
    EXPECT_EQ(tool().drawn().size(), 1u);
    window().runCommand("edit.redo");
    EXPECT_EQ(tool().drawn().size(), 1u);
    EXPECT_TRUE(key(newui::vkBackSpace));
    EXPECT_FALSE(tool().drawing()) << "with none left it is cancelled";
    EXPECT_EQ(undo().depth(), steps) << "the document's own steps were not touched";
    EXPECT_TRUE(items().empty());
}

TEST_F(PenToolTest, escapeAnotherToolADoubleClickAndACommandKeepAnOpenPathAndOneAnchorIsDropped) {
    click(100, 100);
    click(200, 100);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_EQ(items().size(), 1u);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_TRUE(selection().empty()) << "a second Escape clears the selection";
    click(100, 200);
    click(200, 200);
    window().runCommand("tool.select");
    EXPECT_EQ(items().size(), 2u);
    window().runCommand("tool.pen");
    selection().clear();
    click(100, 300);
    click(200, 300);
    window().canvas().onMouseDblClick(canvas(), at(200, 300), newui::mbmLeftButton, newui::kmCtrl);
    EXPECT_EQ(items().size(), 3u);
    selection().clear();
    click(100, 400);
    click(200, 400);
    window().runCommand("edit.selectAll");
    EXPECT_EQ(items().size(), 4u);
    selection().clear();
    const std::size_t steps = undo().depth();
    click(100, 500);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_EQ(items().size(), 4u);
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(PenToolTest, aPathIsDrawnOnFromEitherEnd) {
    const NodeRef path = line(100);
    const std::size_t steps = undo().depth();
    hover(300, 100);
    EXPECT_EQ(tool().badge(), "continue") << "it need not be selected";
    drag(300, 100, 320, 100);
    click(400, 200);
    key(newui::vkReturn);
    curvy::PathShape made = shape(path);
    ASSERT_EQ(made.points.anchorCount(), 4u);
    expectAt(anchor(made, 2).out, 320, 100);
    expectAt(anchor(made, 3).at, 400, 200);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Continue Path");
    EXPECT_EQ(items().size(), 1u);

    click(100, 100);
    drag(50, 200, 50, 230);
    key(newui::vkReturn);
    made = shape(path);
    ASSERT_EQ(made.points.anchorCount(), 5u);
    expectAt(anchor(made, 0).at, 50, 200);
    expectAt(anchor(made, 0).out, 50, 170);
    expectAt(anchor(made, 1).at, 100, 100);
    expectAt(anchor(made, 4).at, 400, 200);

    const std::size_t before = undo().depth();
    click(400, 200);
    key(newui::vkReturn);
    EXPECT_EQ(undo().depth(), before) << "nothing was added";
}

TEST_F(PenToolTest, drawingOnToTheOtherEndClosesThePath) {
    const NodeRef path = line(100);
    click(300, 100);
    click(200, 200);
    hover(100, 100);
    EXPECT_EQ(tool().badge(), "close");
    click(100, 100);
    const curvy::PathShape made = shape(path);
    EXPECT_TRUE(made.points.contours().front().closed);
    EXPECT_EQ(made.points.anchorCount(), 4u);
    EXPECT_EQ(undo().undoDescription(), "Close Path");
}

TEST_F(PenToolTest, twoOpenPathsBecomeOne) {
    // The second one is moved, so its points are in another space than the first's.
    const NodeRef first = line(100), second = line(200);
    ASSERT_EQ(document().transformItems({second}, jitnodes::Matrix2D::translation(0, 100), "Move", curvy::TransformMode::Object).changed, 1);
    const std::size_t steps = undo().depth();
    click(300, 100);
    click(350, 200);
    hover(300, 300);
    EXPECT_EQ(tool().badge(), "join");
    drag(300, 300, 280, 320);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Join Paths");
    ASSERT_EQ(items(), std::vector<NodeRef>{first});
    const curvy::PathShape made = shape(first);
    ASSERT_EQ(made.points.contours().size(), 1u);
    ASSERT_EQ(made.points.anchorCount(), 7u);
    expectAt(anchor(made, 0).at, 100, 100);
    expectAt(anchor(made, 3).at, 350, 200);
    expectAt(anchor(made, 4).at, 300, 300);
    expectAt(anchor(made, 4).in, 320, 280);
    expectAt(anchor(made, 6).at, 100, 300);
    undo().undo();
    EXPECT_EQ(items().size(), 2u);
}

TEST_F(PenToolTest, aNewPathThatEndsAtAStoredOneBecomesPartOfIt) {
    const NodeRef path = line(100);
    click(50, 300);
    click(60, 200);
    click(100, 100);
    ASSERT_EQ(items().size(), 1u);
    const curvy::PathShape made = shape(path);
    ASSERT_EQ(made.points.anchorCount(), 5u);
    expectAt(anchor(made, 0).at, 50, 300);
    expectAt(anchor(made, 1).at, 60, 200);
    expectAt(anchor(made, 2).at, 100, 100);
}

TEST_F(PenToolTest, aPointIsAddedWithoutChangingTheCurveAndDeleted) {
    const NodeRef made = document().addPath(layer_, {{100, 100}, {150, 40}, {250, 160}, {300, 100}}, false, true, stroked());
    const NodeRef path = document().itemOf(made);
    hover(200, 100);
    EXPECT_EQ(tool().badge(), "") << "only on a selected path";
    selection().set(path);
    const curvy::PathContour before = shape(path).points.contours().front();
    hover(200, 100);
    EXPECT_EQ(tool().badge(), "add point");
    click(200, 100);
    EXPECT_EQ(undo().undoDescription(), "Add Point");
    const curvy::PathContour after = shape(path).points.contours().front();
    ASSERT_EQ(after.anchors.size(), 3u);
    EXPECT_EQ(after.anchors[1].type, PointType::Smooth);
    for (int i = 0; i <= 10; ++i) {
        const double t = i / 10.0;
        expectAt(on(after, 0, t), on(before, 0, t * 0.5).x, on(before, 0, t * 0.5).y, 0.5);
        expectAt(on(after, 1, t), on(before, 0, 0.5 + t * 0.5).x, on(before, 0, 0.5 + t * 0.5).y, 0.5);
    }
    hover(200, 100);
    EXPECT_EQ(tool().badge(), "delete point");
    click(200, 100);
    EXPECT_EQ(shape(path).points.anchorCount(), 2u);
    EXPECT_FALSE(shape(path).points.contours().front().closed);
}

TEST_F(PenToolTest, altConvertsBothWaysAndPullsHandlesOut) {
    const NodeRef path = document().itemOf(document().addPath(layer_, {{100, 200}, {200, 100}, {300, 200}}, false, false, stroked()));
    hover(200, 100, newui::kmAlt);
    EXPECT_EQ(tool().badge(), "convert");
    click(200, 100, newui::kmAlt);
    curvy::PathShape made = shape(path);
    EXPECT_EQ(anchor(made, 1).type, PointType::Smooth);
    EXPECT_NEAR(anchor(made, 1).out.y, 100, 1e-3) << "along the line between its neighbours";
    EXPECT_GT(anchor(made, 1).out.x, 210);
    EXPECT_EQ(undo().undoDescription(), "Convert Point");
    click(200, 100, newui::kmAlt);
    made = shape(path);
    EXPECT_EQ(anchor(made, 1).type, PointType::Corner);
    EXPECT_FALSE(anchor(made, 1).hasIn() || anchor(made, 1).hasOut());
    const std::size_t steps = undo().depth();
    drag(200, 100, 230, 80, newui::kmAlt);
    made = shape(path);
    expectAt(anchor(made, 1).out, 230, 80);
    expectAt(anchor(made, 1).in, 170, 120);
    EXPECT_EQ(undo().depth(), steps + 1);
}

TEST_F(PenToolTest, aClickOnALiveShapeAsksToMakeItAPathFirst) {
    curvy::SketchDocument::PathLook look;
    const NodeRef rect = document().itemOf(document().addShape(layer_, "rect", {{"x", 100.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 60.0f}}, look));
    selection().set(rect);
    std::vector<std::string> questions;
    bool answer = false;
    window().onConfirm.add([&](curvy::WorkspaceController&, const std::string&, const std::string& question, bool& yes) {
        questions.push_back(question);
        yes = answer;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    const std::size_t steps = undo().depth();
    hover(100, 130);
    EXPECT_EQ(tool().badge(), "make path");
    click(100, 130);
    ASSERT_EQ(questions.size(), 1u);
    EXPECT_NE(questions[0].find("is a live shape. Make it a path to add a point?"), std::string::npos) << questions[0];
    EXPECT_EQ(undo().depth(), steps) << "no is no";
    EXPECT_FALSE(curvy::storedPathOf(document(), rect).valid());
    answer = true;
    click(100, 130);
    EXPECT_EQ(undo().depth(), steps + 1) << "the path and the point are one step";
    EXPECT_EQ(undo().undoDescription(), "Add Point");
    EXPECT_TRUE(curvy::storedPathOf(document(), rect).valid());
    EXPECT_EQ(shape(rect).points.anchorCount(), 5u);
    undo().undo();
    EXPECT_FALSE(curvy::storedPathOf(document(), rect).valid());
    selection().set(rect);
    click(100, 100);
    EXPECT_NE(questions.back().find("to delete the point?"), std::string::npos) << questions.back();
    EXPECT_EQ(shape(rect).points.anchorCount(), 3u);
    undo().undo();
    selection().set(rect);
    click(200, 100, newui::kmAlt);
    EXPECT_NE(questions.back().find("to convert the point?"), std::string::npos) << questions.back();
    EXPECT_EQ(undo().undoDescription(), "Convert Point");
    EXPECT_FALSE(tool().drawing());
}

TEST_F(PenToolTest, inATurnedGroupThePathLandsWhereThePointerWas) {
    const NodeRef inner = line(100);
    const NodeRef group = document().groupItems({inner});
    ASSERT_EQ(document().transformItems({group}, jitnodes::Matrix2D::rotation(0.5), "Turn", curvy::TransformMode::Object).changed, 1);
    selection().enterGroup(group);
    click(300, 300);
    drag(400, 300, 430, 320);
    click(400, 400);
    key(newui::vkReturn);
    const std::vector<NodeRef> inside = document().itemsOf(group);
    ASSERT_EQ(inside.size(), 2u) << "it goes into the group being edited";
    const curvy::PathShape made = shape(inside.back());
    expectAt(made.shown(anchor(made, 0).at), 300, 300);
    expectAt(made.shown(anchor(made, 1).out), 430, 320);
    expectAt(made.shown(anchor(made, 2).at), 400, 400);
    EXPECT_EQ(anchor(made, 1).type, PointType::Symmetric);
}

TEST_F(PenToolTest, placingSnapsToGuidesUnlessCtrlIsHeldAndALockedLayerRefuses) {
    document().addGuide(true, 250.0);
    document().setGuidesVisible(true);   // hidden guides do not snap
    click(257, 300, 0);   // near enough to snap, too far to grab the guide itself
    ASSERT_TRUE(tool().drawing());
    EXPECT_NEAR(tool().drawn().back().at.x, 250.0, 1e-6);
    click(257, 400);
    EXPECT_NEAR(tool().drawn().back().at.x, 257.0, 0.6);
    key(newui::vkEscape);
    selection().clear();
    document().setObjectLocked(layer_, true);
    click(100, 500);
    EXPECT_FALSE(tool().drawing());
    EXPECT_NE(window().workspace().hintKeys().find("is locked"), std::string::npos);
}

TEST_F(PenToolTest, theKeyChoosesItAndOneClosedDoubleClickDoesNotDeleteThePoint) {
    window().runCommand("tool.select");
    frame_.rootView().setFocusedSubView(&canvas());
    EXPECT_TRUE(newui::UIInputManager::instance().routeHotkeyDown(&frame_.rootView(), 0, newui::vkLetterP));
    EXPECT_EQ(window().tools().current()->id(), "pen");
    click(100, 100);
    click(200, 100);
    click(150, 200);
    click(100, 100);
    canvas().onMouseDblClick(canvas(), at(100, 100), newui::mbmLeftButton, newui::kmCtrl);
    EXPECT_EQ(only().points.anchorCount(), 3u);
}

TEST(PenJoin, widthsStayWithTheirPointsWhenOnlyOnePathHasThem) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Join", 612.0f, 792.0f);
    const NodeRef layer = document.addLayer();
    curvy::SketchDocument::PathLook look;
    const NodeRef plain = curvy::storedPathOf(document, document.addPath(layer, {{0, 0}, {10, 0}}, false, false, look));
    const NodeRef wide = curvy::storedPathOf(document, document.addPath(layer, {{20, 0, 3.0f}, {30, 0, 4.0f}}, false, false, look));
    curvy::PathExtension extension;
    extension.from = {plain, 0, true};
    extension.to = curvy::PathEnd{wide, 0, false};
    ASSERT_TRUE(curvy::extendPath(document, extension, "Join Paths"));
    const jitnodes::GeometryHandle geometry = document.node(plain).geometryParam("geometry");
    ASSERT_EQ(geometry->pointCount(), 4u);
    const auto* w = geometry->findPointAttrib("w");
    ASSERT_NE(w, nullptr);
    EXPECT_EQ(std::vector<float>(w->begin(), w->begin() + 4), (std::vector<float>{1.0f, 1.0f, 3.0f, 4.0f}));
    EXPECT_EQ(geometry->shapes().size(), 1u) << "one shape key";
    EXPECT_FALSE(document.hasNode(wide));
}

TEST(PenPython, addsPathsFromAnchorsAndEditsThem) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Script", 612.0f, 792.0f);
    const auto result = curvytest::sharedConsole().run(
        "layer = doc.add_layer('a')\n"
        "P = curvy.PathPoint\n"
        "p = layer.add_path([P(0, 0), P(100, 0, in_=(70, 0), out=(130, 0)), P(200, 50)])\n"
        "print(type(p).__name__, [q.type for q in p.points], p.points[0].closed)\n"
        "print(p.append_point(300, 0, in_=(280, 40)), p.points[3].in_)\n"
        "print(p.insert_point(0), len(p.points), p.insert_point(-1, 0.25))\n"
        "p.close()\n"
        "print(p.points[0].closed, p.insert_point(5), len(p.points))\n"
        "copy = layer.add_path(p.points)\n"
        "print([(q.x, q.y, q.in_, q.out, q.type) for q in copy.points] == [(q.x, q.y, q.in_, q.out, q.type) for q in p.points], copy.points[0].closed)\n"
        "for bad in (lambda: p.append_point(1, 1), lambda: p.insert_point(99), lambda: p.insert_point(0, 1.0), lambda: P(0, 0, type='round')):\n"
        "    try:\n"
        "        bad()\n"
        "    except (ValueError, IndexError) as e:\n"
        "        print('refused')\n"
        "print(type(layer.add_path([(0, 0), (1, 1)])).__name__ != 'Path')\n",
        &document);
    EXPECT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Path ['corner', 'symmetric', 'corner'] False\n3 (280.0, 40.0)\n1 5 4\nTrue 6 7\nTrue True\n"
                             "refused\nrefused\nrefused\nrefused\nTrue\n");
}
