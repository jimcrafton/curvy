#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/document/timelinerows.h"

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
    timeline().copySelectedKeys();
    timeline().rows().setPinned(true);
    document().markUnmodified();
    window().newDocument("Other", 612.0f, 792.0f);
    EXPECT_TRUE(timeline().selectedKeys().empty());
    EXPECT_TRUE(timeline().copiedKeys().empty()) << "they named the other document's nodes";
    EXPECT_FALSE(timeline().rows().isPinned());
}

TEST_F(TimelineKeysTest, copiedKeysPasteAtThePlayheadAsOneStepKeepingTheirSpacingAndEase) {
    timeline().pickKeys(rowOf("Move X"), 0.0, false);
    timeline().pickKeys(rowOf("Move X"), 10.0, true);
    timeline().setSelectedInterp(KeyInterp::constant);
    timeline().copySelectedKeys();
    ASSERT_EQ(timeline().copiedKeys().size(), 2u);
    EXPECT_DOUBLE_EQ(timeline().copiedKeys()[1].offset * 24.0, 10.0) << "timed from the earliest";
    EXPECT_EQ(window().workspace().hintKeys(), "Copied 2 keys");

    timeline().setFrame(30);
    const std::size_t depth = document().undoStack().depth();
    timeline().pasteKeys();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0, 30.0, 40.0}));
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    const std::vector<Keyframe>& tx = document().node(xform_).keyframes("tx");
    EXPECT_FLOAT_EQ(tx[3].value, 100.0f);
    EXPECT_EQ(tx[2].interp, KeyInterp::constant);
    ASSERT_EQ(timeline().selectedKeys().size(), 2u) << "the pasted keys are selected";
    EXPECT_DOUBLE_EQ(timeline().selectedKeys()[0].time * 24.0, 30.0);
    EXPECT_EQ(window().workspace().hintKeys(), "Pasted 2 keys at frame 30");

    timeline().pasteKeys(10);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0, 20.0, 30.0, 40.0}));
    EXPECT_FLOAT_EQ(document().node(xform_).keyframes("tx")[1].value, 0.0f) << "the key at 10 took the pasted value";

    window().undo();
    window().undo();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));

    ASSERT_EQ(document().setGraphExpression(xform_, "tx", "2"), "");
    timeline().pasteKeys(50);
    EXPECT_EQ(window().workspace().hintKeys(), "Nothing to paste: the copied keys' parameters are gone or driven by expressions");
}

TEST_F(TimelineKeysTest, theRingCommandsWorkOnTheSelectedKeysAndWaitForThem) {
    for (const char* command : {"timeline.easeSmooth", "timeline.copyKeys", "timeline.deleteKeys", "timeline.scaleKeys200"}) {
        EXPECT_FALSE(window().commands().enabled(command)) << command << " with no key selected";
    }
    EXPECT_FALSE(window().commands().enabled("timeline.pasteKeys")) << "nothing copied";
    for (const char* built : {"timeline.curves", "timeline.fullView", "timeline.normalise"}) {
        EXPECT_FALSE(window().commands().find(built)->planned) << built;
        EXPECT_TRUE(window().commands().enabled(built)) << built << " needs only an open document";
    }
    EXPECT_FALSE(window().commands().enabled("timeline.fit")) << "Fit is Curves mode's";

    timeline().pickKeys(rowOf("Move X"), 10.0, false);
    window().runCommand("timeline.easeSmooth");
    EXPECT_EQ(document().node(xform_).keyframes("tx")[1].interp, KeyInterp::smooth);
    EXPECT_EQ(window().workspace().hintKeys(), "Smooth: 1 key");
    window().runCommand("timeline.easeStep");
    EXPECT_EQ(document().node(xform_).keyframes("tx")[1].interp, KeyInterp::constant);
    window().runCommand("timeline.easeLinear");
    EXPECT_EQ(document().node(xform_).keyframes("tx")[1].interp, KeyInterp::linear);

    timeline().setFrame(0);
    window().runCommand("timeline.scaleKeys200");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 20.0}));
    window().runCommand("timeline.scaleKeys50");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));
    window().runCommand("timeline.scaleKeys125");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 13.0})) << "12.5 to the nearest whole frame";
    window().runCommand("timeline.scaleKeys80");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));

    window().runCommand("timeline.copyKeys");
    EXPECT_TRUE(window().commands().enabled("timeline.pasteKeys"));
    window().runCommand("timeline.deleteKeys");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0}));
}

TEST_F(TimelineKeysTest, theEaseRingHasBezierPresetsAndAutomaticTangents) {
    timeline().setFrame(20);
    document().setGraphKey(xform_, "tx", 0.0f);   // Move X: 0, 100, 0 at frames 0, 10, 20
    const auto valueAt = [this](double frame) { return jitnodes::evaluateKeyframes(document().node(xform_).keyframes("tx"), frame / 24.0); };
    const auto tx = [this]() -> const std::vector<Keyframe>& { return document().node(xform_).keyframes("tx"); };

    timeline().pickKeys(rowOf("Move X"), 10.0, false);
    for (const char* command : {"timeline.easeBezier", "timeline.easeIn", "timeline.easeOut", "timeline.easeInOut", "timeline.autoTangents"}) {
        EXPECT_TRUE(window().commands().enabled(command)) << command;
    }
    const std::size_t depth = document().undoStack().depth();
    window().runCommand("timeline.easeInOut");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(window().workspace().hintKeys(), "Ease in-out: 1 key");
    ASSERT_EQ(tx().size(), 3u);
    EXPECT_EQ(tx()[0].interp, KeyInterp::bezier);
    EXPECT_EQ(tx()[1].interp, KeyInterp::bezier);
    EXPECT_EQ(tx()[1].inSlope, 0.0f);
    EXPECT_EQ(tx()[1].outSlope, 0.0f);
    EXPECT_EQ(tx()[1].inInfluence, curvy::TimelineController::kEaseInfluence);
    EXPECT_GT(valueAt(9.0), 90.0f) << "eased: slower than linear into the key";
    EXPECT_FLOAT_EQ(valueAt(10.0), 100.0f);
    window().undo();
    EXPECT_EQ(tx()[0].interp, KeyInterp::linear);
    EXPECT_EQ(tx()[1].interp, KeyInterp::linear);

    window().runCommand("timeline.easeBezier");
    EXPECT_EQ(tx()[1].interp, KeyInterp::bezier);
    EXPECT_NEAR(valueAt(15.0), 50.0f, 1e-3f) << "bezier keeps the linear shape";
    window().runCommand("timeline.autoTangents");
    EXPECT_EQ(tx()[1].tangent, jitnodes::KeyTangent::automatic);
    EXPECT_EQ(tx()[0].interp, KeyInterp::bezier);
    EXPECT_FLOAT_EQ(jitnodes::keySlopes(tx(), 1).outSlope, 0.0f) << "a peak is flat";

    window().runCommand("timeline.easeOut");
    window().runCommand("timeline.copyKeys");
    timeline().pasteKeys(30);
    ASSERT_EQ(tx().size(), 4u);
    EXPECT_EQ(tx()[3].tangent, jitnodes::KeyTangent::free);
    EXPECT_EQ(tx()[3].outInfluence, curvy::TimelineController::kEaseInfluence) << "the handles are pasted too";

    timeline().clearSelectedKeys();
    timeline().pickKeys(rowOf("Move X"), 0.0, false);
    const float slope = tx()[0].outSlope;
    timeline().setFrame(0);
    window().runCommand("timeline.scaleKeys200");
    EXPECT_FLOAT_EQ(tx()[0].outSlope, slope) << "the key on the playhead stays, and so does its segment";
    for (double frame : {10.0, 20.0, 30.0}) {
        timeline().pickKeys(rowOf("Move X"), frame, true);
    }
    const float quarter = valueAt(2.5);
    const float middle = valueAt(15.0);
    window().runCommand("timeline.scaleKeys200");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 20.0, 40.0, 60.0}));
    EXPECT_FLOAT_EQ(tx()[0].outSlope, slope / 2.0f) << "slopes are per second: a segment twice as long halves them";
    EXPECT_NEAR(valueAt(5.0), quarter, 1e-3f) << "the stretched segments keep their shape";
    EXPECT_NEAR(valueAt(30.0), middle, 1e-3f);
}

TEST_F(TimelineKeysTest, aRightPressOrATapOnSelectedKeysOpensTheTimelineRing) {
    curvy::TimelineLanes& lanes = timeline().view().lanes();
    const std::size_t row = rowOf("Move X");
    lanes.onMouseDown(lanes, at(row, 10.0), newui::mbmLeftButton, 0);
    lanes.onMouseUp(lanes, at(row, 10.0), 0, 0);
    EXPECT_FALSE(window().menu().isOpen()) << "the first tap only picks the key";
    ASSERT_EQ(timeline().selectedKeys().size(), 1u);

    lanes.onMouseDown(lanes, at(row, 10.0), newui::mbmLeftButton, 0);
    lanes.onMouseUp(lanes, at(row, 10.0), 0, 0);
    ASSERT_TRUE(window().menu().isOpen()) << "a tap on a selected key";
    const curvy::RadialRing& ring = window().menu().ring();
    EXPECT_EQ(ring.title, "1 key");
    EXPECT_EQ(ring.hubCommand, "ring.timelineRows");
    std::vector<std::string> commands;
    for (const curvy::RadialSlot& slot : ring.slots) {
        commands.push_back(slot.command);
    }
    EXPECT_EQ(commands, (std::vector<std::string>{"ring.timelineEase", "timeline.copyKeys", "timeline.pasteKeys", "ring.timelineScale",
                                                  "timeline.deleteKeys", "timeline.key", "timeline.curves", "timeline.fullView"}));
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0})) << "a tap moves nothing";

    window().menu().handleKey("E");
    ASSERT_TRUE(window().menu().isOpen());
    EXPECT_EQ(window().menu().ring().title, "Ease");
    std::vector<std::string> ease;
    for (const curvy::RadialSlot& slot : window().menu().ring().slots) {
        ease.push_back(slot.command);
    }
    EXPECT_EQ(ease, (std::vector<std::string>{"timeline.easeLinear", "timeline.easeSmooth", "timeline.easeStep", "timeline.easeBezier",
                                              "timeline.easeIn", "timeline.easeOut", "timeline.easeInOut", "timeline.autoTangents"}));
    window().menu().handleKey("S");
    EXPECT_FALSE(window().menu().isOpen());
    EXPECT_EQ(document().node(xform_).keyframes("tx")[1].interp, KeyInterp::smooth);

    timeline().clearSelectedKeys();
    lanes.onMouseDown(lanes, at(row, 30.0), newui::mbmRightButton, 0);
    ASSERT_TRUE(window().menu().isOpen()) << "a right press, or the pen's barrel";
    EXPECT_EQ(window().menu().ring().title, "Timeline");
    EXPECT_FALSE(window().menu().commandEnabled("timeline.deleteKeys"));
    window().menu().handleEscape();
}

TEST_F(TimelineKeysTest, theCurvesSlotSaysKeysInCurvesMode) {
    const auto curvesLabel = [this]() {
        curvy::TimelineLanes& lanes = timeline().view().lanes();
        lanes.onMouseDown(lanes, at(rowOf("Move X"), 30.0), newui::mbmRightButton, 0);
        EXPECT_TRUE(window().menu().isOpen());
        std::string label;
        for (const curvy::RadialSlot& slot : window().menu().ring().slots) {
            if (slot.command == "timeline.curves") {
                label = slot.label;
            }
        }
        window().menu().handleEscape();
        return label;
    };
    EXPECT_EQ(curvesLabel(), "Curves");
    window().runCommand("timeline.curves");
    ASSERT_TRUE(timeline().isCurves());
    EXPECT_EQ(curvesLabel(), "Keys");
}

TEST_F(TimelineKeysTest, pinnedRowsKeepTheirObjectsWhileTheSelectionMoves) {
    const curvy::NodeRef other = document().addLayer("Other");
    const curvy::NodeRef otherXform = window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, other);
    document().setGraphKey(otherXform, "rot", 0.0f);
    curvy::SelectionModel& selection = window().graph().selectionModel();
    const auto labels = [this]() {
        std::vector<std::string> out;
        for (const curvy::TimelineRow& row : timeline().rows().rows()) {
            if (row.kind == curvy::TimelineRowKind::Layer) {
                out.push_back(row.label);
            }
        }
        return out;
    };
    selection.set(layer_);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Layer"}));
    window().runCommand("timeline.pin");
    EXPECT_TRUE(timeline().rows().isPinned());
    selection.set(other);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Layer"})) << "pinned: the selection moved, the rows did not";

    window().runCommand("timeline.scope");
    EXPECT_EQ(labels(), (std::vector<std::string>{"Other", "Layer"})) << "All: every layer, front first";
    window().runCommand("timeline.scope");
    EXPECT_EQ(labels(), (std::vector<std::string>{"Layer"}));

    window().runCommand("timeline.pin");
    EXPECT_EQ(labels(), (std::vector<std::string>{"Other"})) << "unpinned: follows the selection again";
}

TEST_F(TimelineKeysTest, scriptsCopyPasteAndPin) {
    curvy::ScriptConsole& console = curvytest::sharedConsole();
    auto result = console.run("t = curvy.timeline\n"
                              "x = [r for r in t.rows() if r.label == 'Move X'][0]\n"
                              "t.select_keys([(x.node, 'tx', 10)])\n"
                              "print(t.copy_keys())\n"
                              "print([k[1:] for k in t.paste_keys(20)])\n"
                              "print(t.pinned())\n"
                              "t.set_pinned(True)\n"
                              "print(t.pinned())",
                              &document());
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "1\n[('tx', 20.0)]\nFalse\nTrue\n");
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0, 20.0}));
}
