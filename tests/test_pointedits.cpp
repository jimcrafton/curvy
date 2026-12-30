#include "curvy/document/pathediting.h"
#include "curvy/document/pathoperations.h"
#include "curvy/document/inputattributes.h"
#include "curvy/document/timelinecurves.h"
#include "curvy/document/timelinerows.h"
#include "curvy/ui/tools/directselecttool.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/graph/editNode.h>

#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Point edits of live shapes and poses (docs/pen-plan.md, PI-27).
namespace {

    using curvy::NodeRef;
    using curvy::PointSelection;
    using jitnodes::EditNode;

    // A rectangle from (100, 100) to (200, 160), and an open path through (100, 400), (200, 400), (300, 400) with straight handles.
    class PointEditsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Edits", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            window().settings().snap.enabled = false;   // the points go where they are dragged
            layer_ = document().addLayer();
            rect_ = add("rect", {{"x", 100.0f}, {"y", 100.0f}, {"width", 100.0f}, {"height", 60.0f}});
            curvy::SketchDocument::PathLook line;
            line.hasFill = false;
            line.hasStroke = true;
            const std::vector<curvy::SketchDocument::PathPoint> at = {{100, 400}, {130, 390}, {170, 390}, {200, 400}, {230, 410}, {270, 410}, {300, 400}};
            path_ = curvy::storedPathOf(document(), document().addPath(layer_, at, false, true, line));
            window().onConfirm.add([this](curvy::WorkspaceController&, const std::string&, const std::string& question, bool& yes) {
                questions_.push_back(question);
                yes = answer_;
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            window().runCommand("tool.directSelect");
        }

        // The generator of a new shape.
        NodeRef add(const std::string& type, const std::map<std::string, float>& values) {
            return shape(document().addShape(layer_, type, values, curvy::SketchDocument::PathLook())).node;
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
        void drag(const BLPoint& from, double dx, double dy) {
            window().pressed(pen_, at(from.x, from.y), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at(from.x + dx / 2.0, from.y + dy / 2.0), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at(from.x + dx, from.y + dy), newui::mbmLeftButton, 0);
            canvas().onMouseUp(canvas(), at(from.x + dx, from.y + dy), newui::mbmLeftButton, 0);
        }
        curvy::PathShape shape(const NodeRef& node) { return curvy::pathShapeOf(document(), node).value(); }
        BLPoint anchor(const NodeRef& node, std::size_t number) {
            const curvy::PathShape found = shape(node);
            return found.shown(found.points.anchor(*found.points.find(number)).at);
        }
        std::size_t anchorAt(const NodeRef& node, double x, double y) {
            const std::size_t count = shape(node).points.anchorCount();
            for (std::size_t i = 0; i < count; ++i) {
                const BLPoint p = anchor(node, i);
                if (std::hypot(p.x - x, p.y - y) < 0.01) {
                    return i;
                }
            }
            ADD_FAILURE() << "no anchor at " << x << ", " << y;
            return 0;
        }
        void expectAt(const BLPoint& got, double x, double y, double within = 0.6) {
            EXPECT_NEAR(got.x, x, within);
            EXPECT_NEAR(got.y, y, within);
        }
        EditNode& edit(const NodeRef& node) { return dynamic_cast<EditNode&>(document().node(curvy::editNodeOf(document(), node))); }
        std::size_t editNodes(const NodeRef& node) {
            const std::vector<NodeRef> chain = curvy::shapeChainOf(document(), document().itemOf(node));
            return std::size_t(std::count_if(chain.begin(), chain.end(), [this](const NodeRef& link) { return document().node(link).typeName() == "edit"; }));
        }
        void frame(double number) { document().setTime(number / document().network().fps()); }
        curvy::KeyRef key(const NodeRef& node, double number) {
            return curvy::KeyRef{curvy::editNodeOf(document(), node), EditNode::poseParam, number / document().network().fps(), 0};
        }

        newui::PenState pen_;
        NodeRef layer_, rect_, path_;
        std::vector<std::string> questions_;
        bool answer_ = false;
    };

}

TEST_F(PointEditsTest, aDragOnALiveShapeMakesOneEditNodeAndTheShapeStaysLive) {
    const std::size_t corner = anchorAt(rect_, 200, 160), other = anchorAt(rect_, 100, 100), steps = undo().depth();
    drag(anchor(rect_, corner), 30, 20);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Move Points");
    EXPECT_EQ(document().node(rect_).typeName(), "rect");
    EXPECT_EQ(editNodes(rect_), 1u);
    expectAt(anchor(rect_, corner), 230, 180);
    expectAt(anchor(rect_, other), 100, 100, 1e-3);
    drag(anchor(rect_, other), -10, -5);
    EXPECT_EQ(editNodes(rect_), 1u) << "the same node takes the next edit";
    EXPECT_EQ(undo().depth(), steps + 2);
    expectAt(anchor(rect_, corner), 230, 180);
    expectAt(anchor(rect_, other), 90, 95);

    document().setGraphParam(rect_, "width", 150.0f);
    expectAt(anchor(rect_, corner), 280, 180);
    undo().undo();
    undo().undo();
    expectAt(anchor(rect_, other), 100, 100, 1e-3);
    undo().undo();
    EXPECT_EQ(editNodes(rect_), 0u);
    expectAt(anchor(rect_, corner), 200, 160, 1e-3);
}

TEST_F(PointEditsTest, aStarAndATextTakeEditsToo) {
    const NodeRef star = add("star", {{"cx", 400.0f}, {"cy", 200.0f}, {"outer", 60.0f}, {"inner", 25.0f}});
    const NodeRef text = shape(document().addText(layer_, "H", 100.0f, 600.0f, "", 96.0f, curvy::SketchDocument::PathLook())).node;
    for (const NodeRef& node : {star, text}) {
        const BLPoint was = anchor(node, 0), next = anchor(node, 1);
        drag(was, 12, -9);
        EXPECT_EQ(editNodes(node), 1u);
        expectAt(anchor(node, 0), was.x + 12, was.y - 9);
        expectAt(anchor(node, 1), next.x, next.y, 1e-3);
    }
    const BLPoint moved = anchor(star, 0);
    document().setGraphParam(star, "cx", 450.0f);
    expectAt(anchor(star, 0), moved.x + 50, moved.y, 1e-2);
}

TEST_F(PointEditsTest, theWeightScalesTheOffsetsAndZeroRefusesEdits) {
    const std::size_t corner = anchorAt(rect_, 200, 160);
    ASSERT_TRUE(curvy::offsetPathPoints(document(), rect_, {corner}, 40, 0));
    const NodeRef node = curvy::editNodeOf(document(), rect_);
    document().setGraphParam(node, "weight", 0.5f);
    expectAt(anchor(rect_, corner), 220, 160, 1e-3);
    drag(anchor(rect_, corner), 10, 0);
    expectAt(anchor(rect_, corner), 230, 160);
    document().setGraphParam(node, "weight", 0.0f);
    const std::size_t steps = undo().depth();
    drag(anchor(rect_, corner), 10, 0);
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_NE(window().workspace().hintKeys().find("weight"), std::string::npos) << window().workspace().hintKeys();
}

TEST_F(PointEditsTest, aStoredPathIsEditedItselfWhileDrawingAndPosedWhileAnimating) {
    drag(anchor(path_, 1), 0, 30);
    EXPECT_EQ(editNodes(path_), 0u);
    expectAt(curvy::restShapeOf(document(), path_)->points.anchor(*shape(path_).points.find(1)).at, 200, 430);

    document().setAutoKey(true);
    const jitnodes::GeometryHandle own = document().node(path_).geometryParam("geometry");
    drag(anchor(path_, 1), 40, 0);
    EXPECT_EQ(editNodes(path_), 1u);
    EXPECT_EQ(document().node(path_).geometryParam("geometry"), own) << "its own geometry is the rest pose";
    ASSERT_EQ(edit(path_).poses().size(), 1u);
    EXPECT_TRUE(edit(path_).isAnimated(EditNode::poseParam));
    frame(24);
    drag(anchor(path_, 1), 0, -50);
    ASSERT_EQ(edit(path_).poses().size(), 2u);
    frame(12);
    expectAt(anchor(path_, 1), 240, 405);
    frame(0);
    expectAt(anchor(path_, 1), 240, 430);
    frame(60);
    expectAt(anchor(path_, 1), 240, 380);
}

TEST_F(PointEditsTest, theAnimateWorkspacePosesWithoutAutoKey) {
    settings_.workspaceKind = curvy::Settings::WorkspaceKind::Animate;
    drag(anchor(path_, 1), 0, 30);
    EXPECT_EQ(editNodes(path_), 1u);
    EXPECT_TRUE(edit(path_).isAnimated(EditNode::poseParam));
}

TEST_F(PointEditsTest, aPointFirstEditedAtALaterKeyRestsInTheEarlierOnes) {
    const std::size_t a = anchorAt(rect_, 100, 100), b = anchorAt(rect_, 200, 160);
    document().setAutoKey(true);
    curvy::offsetPathPoints(document(), rect_, {a}, -10, 0);
    frame(24);
    curvy::offsetPathPoints(document(), rect_, {b}, 40, 0);
    frame(0);
    expectAt(anchor(rect_, b), 200, 160, 1e-3);
    frame(12);
    expectAt(anchor(rect_, b), 220, 160, 1e-3);
    expectAt(anchor(rect_, a), 90, 100, 1e-3);
}

TEST_F(PointEditsTest, poseKeysMoveCopyEaseAndGoLikeOtherKeys) {
    const std::size_t corner = anchorAt(rect_, 200, 160);
    document().setAutoKey(true);
    curvy::offsetPathPoints(document(), rect_, {corner}, 0, 0.001);
    frame(24);
    curvy::offsetPathPoints(document(), rect_, {corner}, 40, 0);
    document().setAutoKey(false);

    EXPECT_EQ(document().setGraphKeyInterp({key(rect_, 0)}, jitnodes::KeyInterp::constant, "Hold"), 1u);
    frame(12);
    expectAt(anchor(rect_, corner), 200, 160, 0.01);
    document().setGraphKeyInterp({key(rect_, 0)}, jitnodes::KeyInterp::smooth, "Smooth");
    frame(6);
    expectAt(anchor(rect_, corner), 200 + 40 * 0.15625, 160, 0.02);
    document().setGraphKeyInterp({key(rect_, 0)}, jitnodes::KeyInterp::linear, "Linear");
    EXPECT_GE(document().easeGraphKeys({key(rect_, 0), key(rect_, 24)}, true, true, 0.5f, "Ease"), 1u);
    frame(12);
    expectAt(anchor(rect_, corner), 220, 160, 0.05);
    frame(3);
    EXPECT_LT(anchor(rect_, corner).x, 203.0) << "it starts slowly";

    const auto copies = document().copyGraphKeys({key(rect_, 24)});
    ASSERT_EQ(copies.size(), 1u);
    document().pasteGraphKeys(copies, 48.0 / document().network().fps(), "Paste");
    document().retimeGraphKeys({key(rect_, 24)}, 12.0 / document().network().fps(), 1.0, 0.0, "Move");
    ASSERT_EQ(edit(rect_).poses().size(), 3u);
    frame(42);
    expectAt(anchor(rect_, corner), 240, 160, 0.01);
    EXPECT_EQ(document().deleteGraphKeys({key(rect_, 36), key(rect_, 48)}, "Delete"), 2u);
    frame(42);
    expectAt(anchor(rect_, corner), 200, 160, 0.01);
    undo().undo();
    expectAt(anchor(rect_, corner), 240, 160, 0.01);
}

TEST_F(PointEditsTest, theTimelineShowsThePosesAsARowWithoutACurve) {
    document().setAutoKey(true);
    curvy::offsetPathPoints(document(), rect_, {0}, 5, 0);
    frame(24);
    curvy::offsetPathPoints(document(), rect_, {0}, 5, 0);
    TestOwner owner;
    auto& rows = *owner.make<curvy::TimelineRowModel>(document(), selection());
    rows.rebuild();
    const auto row = std::find_if(rows.rows().begin(), rows.rows().end(), [](const curvy::TimelineRow& one) { return one.poses; });
    ASSERT_NE(row, rows.rows().end());
    EXPECT_EQ(row->param, EditNode::poseParam);
    EXPECT_EQ(row->keyFrames, (std::vector<double>{0.0, 24.0}));
    EXPECT_EQ(rows.values()[std::size_t(row - rows.rows().begin())].text, "2 poses");
    EXPECT_FALSE(curvy::timelinecurves::isCurve(*row));
}

TEST_F(PointEditsTest, anotherPointCountWarnsAppliesWhatFitsAndClearRemoves) {
    const NodeRef star = add("star", {{"cx", 400.0f}, {"cy", 200.0f}, {"outer", 60.0f}, {"inner", 25.0f}, {"points", 7.0f}});
    curvy::offsetPathPoints(document(), star, {0, 13}, 0, -20);
    EXPECT_EQ(curvy::pointEditHint(document(), star), "");
    const BLPoint moved = anchor(star, 0);
    document().setGraphParam(star, "points", 5.0f);
    const std::string hint = curvy::pointEditHint(document(), star);
    EXPECT_NE(hint.find("were made on 84 points, it has 60 now"), std::string::npos) << hint;
    EXPECT_EQ(document().missingHint(document().itemOf(star)), hint) << "the hint bar and the Outline's mark";
    expectAt(anchor(star, 0), moved.x, moved.y, 0.01);

    curvy::PointsSection& section = window().nodePanel().pointsSection();
    selection().set(document().itemOf(star));
    EXPECT_TRUE(section.isVisible());
    EXPECT_EQ(section.editsText(), "1 point") << "the other one is gone with the count";
    EXPECT_EQ(section.warningText(), hint);
    section.clearButton().onClick(section.clearButton());
    EXPECT_EQ(undo().undoDescription(), "Clear Point Edits");
    EXPECT_EQ(curvy::pointEditHint(document(), star), "");
    EXPECT_EQ(section.warningText(), "");
    expectAt(anchor(star, 0), moved.x, moved.y + 20, 0.01);
}

TEST_F(PointEditsTest, deletingPointsOfALiveShapeAsksToMakeAPath) {
    selection().setPoints({{rect_, {0}}});
    const std::size_t steps = undo().depth();
    EXPECT_FALSE(tool().deletePoints());
    ASSERT_EQ(questions_.size(), 1u);
    EXPECT_NE(questions_[0].find("Make it a path to delete points?"), std::string::npos) << questions_[0];
    EXPECT_EQ(undo().depth(), steps);
    answer_ = true;
    EXPECT_TRUE(tool().deletePoints());
    EXPECT_EQ(undo().depth(), steps + 1);
    const NodeRef item = document().itemOf(document().itemsOf(layer_).front());
    EXPECT_EQ(shape(item).points.anchorCount(), 3u);
    EXPECT_TRUE(shape(item).stored);
    undo().undo();
    EXPECT_EQ(document().node(rect_).typeName(), "rect");
}

TEST_F(PointEditsTest, convertAsksAndAlignDoesNot) {
    selection().setPoints({{rect_, {0, 1, 2, 3}}});
    window().runCommand("path.alignV");
    EXPECT_TRUE(questions_.empty()) << "it only moves points";
    EXPECT_EQ(editNodes(rect_), 1u);
    undo().undo();
    selection().setPoints({{rect_, {0}}});
    answer_ = true;
    const std::size_t steps = undo().depth();
    window().runCommand("path.smooth");
    EXPECT_EQ(questions_.size(), 1u);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Smooth Points");
}

TEST_F(PointEditsTest, makePathBakesARectAnEditedStarAndAText) {
    const NodeRef star = add("star", {{"cx", 400.0f}, {"cy", 200.0f}, {"outer", 60.0f}, {"inner", 25.0f}});
    curvy::offsetPathPoints(document(), star, {0}, 15, 5);
    const NodeRef text = shape(document().addText(layer_, "H", 100.0f, 600.0f, "", 96.0f, curvy::SketchDocument::PathLook())).node;
    for (const NodeRef& node : {rect_, star, text}) {
        const NodeRef item = document().itemOf(node);
        const std::size_t count = shape(node).points.anchorCount(), steps = undo().depth();
        const BLPoint first = anchor(node, 0);
        selection().set(item);
        EXPECT_TRUE(window().nodePanel().pointsSection().offersPath());
        window().runCommand("path.makePath");
        EXPECT_EQ(undo().depth(), steps + 1);
        const curvy::PathShape made = shape(item);
        EXPECT_TRUE(made.stored);
        EXPECT_EQ(made.points.anchorCount(), count);
        EXPECT_EQ(editNodes(item), 0u);
        expectAt(anchor(item, 0), first.x, first.y, 1e-3);
        EXPECT_TRUE(document().cook(made.node)->hasAttrib(jitnodes::AttribClass::point, curvy::pointTypeAttrib));
        EXPECT_FALSE(window().nodePanel().pointsSection().offersPath());
        undo().undo();
        EXPECT_FALSE(shape(item).stored);
        undo().redo();
        EXPECT_TRUE(shape(item).stored);
    }
}

TEST_F(PointEditsTest, directSelectMakesAPathOfAFreshStroke) {
    curvy::SketchDocument::PathLook look;
    look.hasFill = false;
    look.hasStroke = true;
    look.inputAsset = "inputSpeedToWidth";
    curvy::StrokeData stroke;
    stroke.samples.resize(12);
    for (std::size_t i = 0; i < stroke.samples.size(); ++i) {
        stroke.samples[i].x = 100.0 + 15.0 * double(i);
        stroke.samples[i].y = 300.0 + 20.0 * std::sin(0.5 * double(i));
        stroke.samples[i].time = 0.01 * double(i);
        stroke.samples[i].pressure = 0.5f;
    }
    const NodeRef item = document().itemOf(document().addStroke(layer_, curvy::InputAttributePipeline::standard().build(stroke), look));
    ASSERT_TRUE(curvy::isFreshStroke(document(), item));
    const std::size_t steps = undo().depth();
    const BLPoint first = anchor(item, 0);
    drag(first, 0, 45);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_NE(window().workspace().hintKeys().find("the stroke is a path now"), std::string::npos) << window().workspace().hintKeys();
    const curvy::PathShape made = shape(item);
    EXPECT_TRUE(made.stored);
    expectAt(anchor(item, 0), first.x, first.y + 45);
    EXPECT_EQ(selection().points(), (std::vector<PointSelection>{{made.node, {0}}}));
    EXPECT_FALSE(document().cook(made.node)->hasAttrib(jitnodes::AttribClass::point, curvy::pointTypeAttrib)) << "straight lines have no types";
    undo().undo();
    EXPECT_TRUE(curvy::isFreshStroke(document(), item));
}

TEST_F(PointEditsTest, posesAreSavedAndLoadedAndSnapshotsShareThem) {
    document().setAutoKey(true);
    curvy::offsetPathPoints(document(), rect_, {0}, 5, 0);
    frame(24);
    curvy::offsetPathPoints(document(), rect_, {0, 2}, 7, 3);
    const jitnodes::GraphSnapshot before = document().snapshotGraph();
    const jitnodes::GeometryHandle first = edit(rect_).poses().front().offsets;
    curvy::offsetPathPoints(document(), rect_, {1}, 1, 1);
    EXPECT_EQ(edit(rect_).poses().front().offsets, first) << "an unchanged pose is shared";
    undo().undo();
    EXPECT_EQ(edit(rect_).poses().front().offsets, first);

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyPointEdits.curvy";
    ASSERT_TRUE(document().save(file.u8string()));
    TestOwner owner;
    auto& read = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(read.load(file.u8string()));
    std::filesystem::remove(file);
    read.setTime(1.0);
    const NodeRef node = curvy::editNodeOf(read, rect_);
    ASSERT_TRUE(node.valid());
    const auto& loaded = dynamic_cast<const EditNode&>(read.node(node));
    ASSERT_EQ(loaded.poses().size(), 2u);
    EXPECT_EQ(loaded.offsetsAt(1.0).size(), edit(rect_).offsetsAt(1.0).size());
    EXPECT_EQ(loaded.editedPointCount(), edit(rect_).editedPointCount());
}

TEST(PointEditsPython, editPointsMakePathAndPoses) {
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Edits", 400.0f, 400.0f);
    const auto run = [&document](const std::string& code) { return curvytest::sharedConsole().run(code, &document); };
    auto result = run("layer = doc.add_layer()\n"
                      "layer.add_rect(10, 20, 100, 50)\n"
                      "r = layer.items[-1]\n"
                      "print(type(r).__name__, r.edit_points([0], 5, -5), r.edit_points([0], 0, 0))\n"
                      "print([(f, o[0]) for f, o in doc.poses(r)])\n"
                      "p = r.make_path()\n"
                      "print(type(p).__name__, len(p.points), doc.poses(p))\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "Object True False\n[(None, (5.0, -5.0))]\nPath 4 []\n");
    document.setAutoKey(true);
    result = run("layer.add_star(200, 200, 50, 20)\n"
                 "s = layer.items[-1]\n"
                 "s.edit_points([0, 1], 1, 2)\n"
                 "print([(f, len(o) > 1) for f, o in doc.poses(s)])\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "[(0.0, True)]\n");
    EXPECT_FALSE(run("s.edit_points([99], 1, 1)").ok);
    EXPECT_FALSE(run("layer.make_path()").ok);
    EXPECT_FALSE(run("p.make_path()").ok) << "a path already";
}
