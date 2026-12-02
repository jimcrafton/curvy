#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/sketchdocument.h"
#include "curvy/timelinerows.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <string>
#include <vector>

namespace {

    using curvy::KeyRef;
    using jitnodes::KeyInterp;
    using jitnodes::Keyframe;

    std::vector<double> timesOf(const std::vector<Keyframe>& keys) {
        std::vector<double> times;
        for (const Keyframe& key : keys) {
            times.push_back(key.time);
        }
        return times;
    }

    class TimelineKeysTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Keys", 612.0f, 792.0f);
            layer_ = document().addLayer("Layer");
            xform_ = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, layer_);
            // Move X 0 -> 100 over frames 0..10, Move Y 5 -> 20 over the same frames.
            timeline().setFrame(0);
            document().setGraphKey(xform_, "tx", 0.0f);
            document().setGraphKey(xform_, "ty", 5.0f);
            timeline().setFrame(10);
            document().setGraphKey(xform_, "tx", 100.0f);
            document().setGraphKey(xform_, "ty", 20.0f);
            timeline().setFrame(0);
            window().runCommand("view.timeline");
            frame_.rootView().updateLayout();
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::TimelineController& timeline() { return window().timeline(); }

        std::size_t rowOf(const std::string& label) {
            const auto& rows = timeline().rows().rows();
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].label == label) {
                    return i;
                }
            }
            ADD_FAILURE() << "no row " << label;
            return rows.size();
        }

        std::vector<double> frames(const char* param) {
            std::vector<double> out;
            for (const Keyframe& key : document().node(xform_).keyframes(param)) {
                out.push_back(key.time * 24.0);
            }
            return out;
        }

        // The middle of a row at a frame, in the lanes' coordinates.
        newui::Point at(std::size_t row, double frame) {
            curvy::TimelineLanes& lanes = timeline().view().lanes();
            return newui::Point(lanes.scale().x(frame), lanes.getClientBounds().top() + (float(row) + 0.5f) * curvy::TimelineRowsBase::kRowHeight);
        }

        curvy::NodeRef layer_;
        curvy::NodeRef xform_;
    };

}

TEST(RetimeKeyframesTest, movesScalesAndResolvesCollisions) {
    const std::vector<Keyframe> keys{{0.0, 1.0f, KeyInterp::linear}, {0.5, 2.0f, KeyInterp::smooth}, {1.0, 3.0f, KeyInterp::linear}};
    std::vector<double> moved;
    std::vector<Keyframe> result = curvy::GraphDocument::retimeKeyframes(keys, {0.5}, 0.5, 1.0, 0.0, 24.0, &moved);
    EXPECT_EQ(timesOf(result), (std::vector<double>{0.0, 1.0})) << "the moved key replaces the one it lands on";
    EXPECT_FLOAT_EQ(result[1].value, 2.0f);
    EXPECT_EQ(result[1].interp, KeyInterp::smooth);
    EXPECT_EQ(moved, (std::vector<double>{1.0}));

    result = curvy::GraphDocument::retimeKeyframes(keys, {0.0, 0.5, 1.0}, 0.0, 2.0, 0.0, 24.0);
    EXPECT_EQ(timesOf(result), (std::vector<double>{0.0, 1.0, 2.0}));

    result = curvy::GraphDocument::retimeKeyframes(keys, {0.5}, 0.3 / 24.0, 1.0, 0.0, 24.0, &moved);
    EXPECT_DOUBLE_EQ(moved[0], 0.5) << "times land on whole frames";

    result = curvy::GraphDocument::retimeKeyframes(keys, {0.5, 1.0}, 0.0, 0.0, 0.0, 24.0);
    EXPECT_EQ(timesOf(result), (std::vector<double>{0.0})) << "three keys on one frame: the latest moved one wins";
    EXPECT_FLOAT_EQ(result[0].value, 3.0f);
}

TEST_F(TimelineKeysTest, retimeDeleteAndInterpolationAreOneUndoStepEach) {
    const std::size_t depth = document().undoStack().depth();
    const std::vector<KeyRef> moved = document().retimeGraphKeys({KeyRef{xform_, "tx", 10.0 / 24.0}}, 5.0 / 24.0, 1.0, 0.0, "Move Keys");
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_DOUBLE_EQ(moved[0].time * 24.0, 15.0);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 15.0}));
    EXPECT_EQ(document().undoStack().depth(), depth + 1);

    EXPECT_EQ(document().setGraphKeyInterp({moved[0], KeyRef{xform_, "tx", 0.0}}, KeyInterp::constant, "Hold"), 2u);
    EXPECT_EQ(document().node(xform_).keyframes("tx")[0].interp, KeyInterp::constant);
    EXPECT_EQ(document().undoStack().depth(), depth + 2);

    EXPECT_EQ(document().deleteGraphKeys({KeyRef{xform_, "tx", 0.0}, moved[0]}, "Delete Keys"), 2u);
    EXPECT_FALSE(document().node(xform_).isAnimated("tx")) << "the last key leaves a plain number";
    EXPECT_EQ(document().undoStack().depth(), depth + 3);

    window().undo();
    window().undo();
    window().undo();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));
    EXPECT_EQ(document().node(xform_).keyframes("tx")[0].interp, KeyInterp::linear);
}

TEST_F(TimelineKeysTest, aPressPicksAKeyOrEveryKeyOnASummaryFrame) {
    timeline().pickKeys(rowOf("Move X"), 10.0, false);
    ASSERT_EQ(timeline().selectedKeys().size(), 1u);
    EXPECT_EQ(timeline().selectedKeys()[0].param, "tx");

    timeline().pickKeys(rowOf("Layer"), 10.0, false);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "the summary mark stands for tx and ty at frame 10";
    timeline().pickKeys(rowOf("Move X"), 10.0, false);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "pressing a key already selected keeps the selection, for a drag";

    timeline().pickKeys(rowOf("Move Y"), 10.0, true);
    EXPECT_EQ(timeline().selectedKeys().size(), 1u) << "Shift removes a selected key";
    timeline().pickKeys(rowOf("Move Y"), 0.0, true);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "Shift adds one";
    EXPECT_EQ(timeline().view().rowsShown().selected.size(), 2u) << "the lanes show it";

    timeline().boxKeys(rowOf("Move X"), rowOf("Move Y"), -1.0, 4.0, false);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u);
    for (const KeyRef& key : timeline().selectedKeys()) {
        EXPECT_DOUBLE_EQ(key.time, 0.0);
    }
}

TEST_F(TimelineKeysTest, movingTheSelectionFollowsItAndUndoDropsWhatIsGone) {
    timeline().pickKeys(rowOf("Layer"), 10.0, false);
    timeline().moveSelectedKeys(6);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 16.0}));
    EXPECT_EQ(frames("ty"), (std::vector<double>{0.0, 16.0}));
    ASSERT_EQ(timeline().selectedKeys().size(), 2u);
    EXPECT_DOUBLE_EQ(timeline().selectedKeys()[0].time * 24.0, 16.0) << "the selection followed the keys";
    EXPECT_EQ(window().workspace().hintKeys(), "Moved 2 keys 6 frames");

    window().undo();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));
    EXPECT_TRUE(timeline().selectedKeys().empty()) << "no key at frame 16 any more";

    timeline().setFrame(0);
    timeline().pickKeys(rowOf("Move X"), 10.0, false);
    timeline().scaleSelectedKeys(2.0);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 20.0})) << "about the playhead at 0";
    timeline().deleteSelectedKeys();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0}));
    EXPECT_TRUE(timeline().selectedKeys().empty());
}

TEST_F(TimelineKeysTest, draggingAKeyRetimesTheSelectionLiveAsOneStep) {
    curvy::TimelineLanes& lanes = timeline().view().lanes();
    const std::size_t row = rowOf("Move X");
    const std::size_t depth = document().undoStack().depth();
    lanes.onMouseDown(lanes, at(row, 10.0), newui::mbmLeftButton, 0);
    ASSERT_EQ(timeline().selectedKeys().size(), 1u);
    lanes.onMouseMove(lanes, at(row, 12.2), newui::mbmLeftButton, 0);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 12.0})) << "live, on whole frames";
    EXPECT_TRUE(timeline().isDraggingKeys());
    lanes.onMouseMove(lanes, at(row, 14.0), newui::mbmLeftButton, 0);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 14.0}));
    lanes.onMouseUp(lanes, at(row, 14.0), 0, 0);
    EXPECT_FALSE(timeline().isDraggingKeys());
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    ASSERT_EQ(timeline().selectedKeys().size(), 1u);
    EXPECT_DOUBLE_EQ(timeline().selectedKeys()[0].time * 24.0, 14.0);
    window().undo();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));

    timeline().setFrame(0);
    lanes.onMouseDown(lanes, at(row, 10.0), newui::mbmLeftButton, 0);
    lanes.onMouseMove(lanes, at(row, 5.0), newui::mbmLeftButton, newui::kmCtrl);
    lanes.onMouseUp(lanes, at(row, 5.0), 0, 0);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 5.0})) << "Ctrl scales about the playhead: 10 -> 5 is half";
}

TEST_F(TimelineKeysTest, aBoxOnTheLanesSelectsAndAClickOnNothingClears) {
    curvy::TimelineLanes& lanes = timeline().view().lanes();
    const std::size_t moveX = rowOf("Move X"), moveY = rowOf("Move Y");
    const newui::Point start = at(moveX, 7.0);
    lanes.onMouseDown(lanes, newui::Point(start.x, start.y - 8.0f), newui::mbmLeftButton, 0);
    lanes.onMouseMove(lanes, at(moveY, 13.0), newui::mbmLeftButton, 0);
    EXPECT_GT(lanes.box().width(), 0.0f) << "the box is drawn while it is dragged";
    lanes.onMouseUp(lanes, at(moveY, 13.0), 0, 0);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "tx and ty at frame 10";
    EXPECT_EQ(lanes.box().width(), 0.0f);

    lanes.onMouseDown(lanes, at(moveX, 30.0), newui::mbmLeftButton, newui::kmShift);
    lanes.onMouseUp(lanes, at(moveX, 30.0), 0, newui::kmShift);
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "a Shift click on nothing keeps the selection";
    lanes.onMouseDown(lanes, at(moveX, 30.0), newui::mbmLeftButton, 0);
    lanes.onMouseUp(lanes, at(moveX, 30.0), 0, 0);
    EXPECT_TRUE(timeline().selectedKeys().empty());
}

TEST_F(TimelineKeysTest, scriptsReadTheRowsAndPickKeys) {
    curvy::ScriptConsole& console = curvytest::sharedConsole();
    auto result = console.run("rows = curvy.timeline.rows()\n"
                              "print([(r.kind, r.label, r.depth) for r in rows])\n"
                              "x = [r for r in rows if r.label == 'Move X'][0]\n"
                              "print(x.param, x.frames, x.node.name(), rows[1].object.name(), curvy.timeline.scope())\n"
                              "curvy.timeline.select_keys([(x.node, 'tx', 10), (x.node, 'tx', 33)])\n"
                              "print(curvy.timeline.selected_keys()[0][1:])\n"
                              "curvy.timeline.set_open(rows[1].object, False)\n"
                              "print(len(curvy.timeline.rows()))\n"
                              "curvy.timeline.set_scope('all')\n"
                              "print(curvy.timeline.scope())",
                              &document());
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "[('document', 'Document', 0), ('layer', 'Layer', 1), ('param', 'Move X', 2), ('param', 'Move Y', 2)]\n"
              "tx [0.0, 10.0] objectXform Layer selected\n"
              "('tx', 10.0)\n"
              "2\n"
              "all\n");
    ASSERT_EQ(timeline().selectedKeys().size(), 1u) << "the key at 33 does not exist and was left out";
    EXPECT_FALSE(console.run("curvy.timeline.set_scope('some')", &document()).ok);
}

TEST_F(TimelineKeysTest, aNewDocumentClearsTheSelectedKeys) {
    timeline().pickKeys(rowOf("Move X"), 0.0, false);
    document().markUnmodified();
    window().newDocument("Other", 612.0f, 792.0f);
    EXPECT_TRUE(timeline().selectedKeys().empty());
}
