#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/document/timelinecurves.h"
#include "curvy/document/timelinerows.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <string>
#include <vector>

namespace {

    using curvy::CurveId;
    using curvy::KeyRef;
    namespace timelinecurves = curvy::timelinecurves;
    using jitnodes::KeyInterp;
    using jitnodes::KeyTangent;
    using jitnodes::Keyframe;

    Keyframe key(double time, float value, KeyInterp interp) {
        Keyframe made;
        made.time = time;
        made.value = value;
        made.interp = interp;
        return made;
    }

    // Three keys a second apart; the middle one has free handles (slope 6 per second, half of each segment).
    std::vector<Keyframe> threeKeys() {
        std::vector<Keyframe> keys{key(0.0, 0.0f, KeyInterp::bezier), key(1.0, 10.0f, KeyInterp::bezier), key(2.0, 0.0f, KeyInterp::linear)};
        keys[1].tangent = KeyTangent::free;
        keys[1].inSlope = 6.0f;
        keys[1].outSlope = 6.0f;
        keys[1].inInfluence = 0.5f;
        keys[1].outInfluence = 0.5f;
        return keys;
    }

    class TimelineCurvesTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Curves", 612.0f, 792.0f);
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
        curvy::TimelineLanes& lanes() { return timeline().view().lanes(); }
        const curvy::TimelineRowsShown& shown() { return timeline().view().rowsShown(); }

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
            for (const Keyframe& at : document().node(xform_).keyframes(param)) {
                out.push_back(at.time * 24.0);
            }
            return out;
        }

        bool visible(const char* name) {
            newui::View* found = timeline().view().findView(name);
            return found != nullptr && found->isVisible();
        }

        void drag(const newui::Point& from, const newui::Point& to, std::uint32_t keys = 0) {
            lanes().onMouseDown(lanes(), from, newui::mbmLeftButton, keys);
            lanes().onMouseMove(lanes(), to, newui::mbmLeftButton, keys);
            lanes().onMouseUp(lanes(), to, 0, keys);
        }

        // The pixels one value step spans on a curve (normalised: its own range over the lanes' height between the pads).
        double valuePerPixel(const CurveId& curve) {
            const curvy::TimelineValueRange range = *lanes().rangeOf(curve);
            return (range.high - range.low) / (double(lanes().getClientBounds().height()) - 2.0 * curvy::TimelineLanes::kCurvePad);
        }

        curvy::NodeRef layer_;
        curvy::NodeRef xform_;
    };

}

TEST(TimelineCurvesMath, handlesSitAlongTheSlopeAtTheirInfluence) {
    const std::vector<Keyframe> keys = threeKeys();
    const curvy::TimelineKeyHandles handles = timelinecurves::handlesOf(keys, 1, 24.0);
    ASSERT_TRUE(handles.in && handles.out);
    EXPECT_DOUBLE_EQ(handles.out->frame, 36.0);
    EXPECT_DOUBLE_EQ(handles.out->value, 13.0);
    EXPECT_DOUBLE_EQ(handles.in->frame, 12.0);
    EXPECT_DOUBLE_EQ(handles.in->value, 7.0);
    EXPECT_FALSE(timelinecurves::handlesOf(keys, 2, 24.0).out) << "the last key has no segment after it";
    EXPECT_TRUE(timelinecurves::handlesOf(keys, 2, 24.0).in) << "the segment before it is bezier, so it has an in handle";
    EXPECT_FALSE(timelinecurves::handlesOf(keys, 0, 24.0).in) << "the first key has no segment before it";
}

TEST(TimelineCurvesMath, aHandleDragTurnsBothHandlesUnlessBroken) {
    std::vector<Keyframe> keys = threeKeys();
    timelinecurves::setHandle(keys, 1, true, curvy::TimelineCurvePoint{30.0, 12.0}, 24.0, false);
    EXPECT_FLOAT_EQ(keys[1].outInfluence, 0.25f);
    EXPECT_FLOAT_EQ(keys[1].outSlope, 8.0f);
    EXPECT_FLOAT_EQ(keys[1].inSlope, 8.0f) << "the in handle turns with it";
    EXPECT_FLOAT_EQ(keys[1].inInfluence, 0.5f) << "and keeps its length";

    timelinecurves::setHandle(keys, 1, false, curvy::TimelineCurvePoint{18.0, 10.0}, 24.0, true);
    EXPECT_FLOAT_EQ(keys[1].inInfluence, 0.25f);
    EXPECT_FLOAT_EQ(keys[1].inSlope, 0.0f);
    EXPECT_FLOAT_EQ(keys[1].outSlope, 8.0f) << "broken (Alt): the out handle stays";

    timelinecurves::setHandle(keys, 1, true, curvy::TimelineCurvePoint{500.0, 10.0}, 24.0, true);
    EXPECT_FLOAT_EQ(keys[1].outInfluence, 1.0f) << "a handle reaches the next key at most";

    std::vector<Keyframe> automatic{key(0.0, 0.0f, KeyInterp::bezier), key(1.0, 10.0f, KeyInterp::bezier), key(2.0, 0.0f, KeyInterp::bezier)};
    timelinecurves::setHandle(automatic, 1, true, curvy::TimelineCurvePoint{30.0, 10.0}, 24.0, false);
    EXPECT_EQ(automatic[1].tangent, KeyTangent::free);
    EXPECT_FLOAT_EQ(automatic[1].outSlope, 0.0f);
    EXPECT_FLOAT_EQ(automatic[1].inSlope, 0.0f);
    EXPECT_NEAR(jitnodes::evaluateKeyframes(automatic, 1.0), 10.0f, 1e-5f);
}

TEST(TimelineCurvesMath, theExtentCoversTheCurveAndAFlatOneGetsRoom) {
    curvy::TimelineRow row;
    row.kind = curvy::TimelineRowKind::Param;
    row.keyframes = {key(0.0, 0.0f, KeyInterp::linear), key(1.0, 10.0f, KeyInterp::linear), key(2.0, -4.0f, KeyInterp::linear)};
    const std::optional<curvy::TimelineValueRange> range = timelinecurves::extent(row, curvy::FrameRange{0, 48}, 24.0);
    ASSERT_TRUE(range);
    EXPECT_DOUBLE_EQ(range->low, -4.0);
    EXPECT_DOUBLE_EQ(range->high, 10.0);

    row.keyframes = {key(0.0, 3.0f, KeyInterp::linear)};
    const std::optional<curvy::TimelineValueRange> flat = timelinecurves::extent(row, curvy::FrameRange{0, 48}, 24.0);
    ASSERT_TRUE(flat);
    EXPECT_LT(flat->low, 3.0);
    EXPECT_GT(flat->high, 3.0);

    row.keyframes.clear();
    row.expression = "frame";
    row.samples = {{0.0, 0.0f}, {10.0, 20.0f}};
    EXPECT_DOUBLE_EQ(timelinecurves::valueAt(row, 5.0, 24.0), 10.0) << "an expression's samples are joined by lines";
    EXPECT_DOUBLE_EQ(timelinecurves::valueAt(row, 40.0, 24.0), 20.0);

    row.stepped = false;
    row.expression.clear();
    row.samples.clear();
    row.keyframes = {key(0.0, 3.0f, KeyInterp::constant), key(1.0, 4.0f, KeyInterp::constant)};
    row.stepped = true;
    EXPECT_FALSE(timelinecurves::isCurve(row)) << "a held (drawing or switch) row has no curve";
}

TEST_F(TimelineCurvesTest, anExpressionRowIsSampledOverTheFrames) {
    ASSERT_EQ(document().setGraphExpression(xform_, "rot", "frame * 2"), "");
    const curvy::TimelineRow& row = timeline().rows().rows()[rowOf("Rotate")];
    ASSERT_FALSE(row.samples.empty());
    EXPECT_DOUBLE_EQ(row.samples.front().first, double(document().frameRange().first));
    EXPECT_FLOAT_EQ(row.samples[5].second, float(row.samples[5].first * 2.0));
    EXPECT_DOUBLE_EQ(row.samples.back().first, double(document().frameRange().last));
    EXPECT_EQ(timeline().frame(), 0) << "sampling leaves the time where it was";
    EXPECT_TRUE(timelinecurves::isCurve(row));
}

TEST_F(TimelineCurvesTest, curvesModeShowsItsBarPartsAndFramesTheCurves) {
    EXPECT_FALSE(visible("timelineNormalise"));
    window().runCommand("timeline.curves");
    ASSERT_TRUE(timeline().isCurves());
    EXPECT_TRUE(shown().curves);
    EXPECT_TRUE(visible("timelineNormalise") && visible("timelineFit") && visible("timelineReadout"));
    EXPECT_FALSE(visible("timelineCrumb")) << "the crumb is the full view's";

    const CurveId moveX(xform_, "tx"), moveY(xform_, "ty");
    ASSERT_EQ(shown().ranges.count(moveX), 1u);
    EXPECT_DOUBLE_EQ(shown().ranges.at(moveX).low, 0.0);
    EXPECT_DOUBLE_EQ(shown().ranges.at(moveX).high, 100.0);
    EXPECT_DOUBLE_EQ(shown().ranges.at(moveY).low, 5.0);
    EXPECT_DOUBLE_EQ(shown().ranges.at(moveY).high, 20.0);
    ASSERT_TRUE(shown().shared);
    EXPECT_DOUBLE_EQ(shown().shared->low, 0.0);
    EXPECT_DOUBLE_EQ(shown().shared->high, 100.0);
    EXPECT_FLOAT_EQ(lanes().keyPoint(rowOf("Move X"), 1).y, lanes().keyPoint(rowOf("Move Y"), 1).y) << "normalised, both tops line up";

    window().runCommand("timeline.normalise");
    EXPECT_FALSE(timeline().isNormalised());
    EXPECT_LT(lanes().keyPoint(rowOf("Move X"), 1).y, lanes().keyPoint(rowOf("Move Y"), 1).y) << "one scale: 100 is above 20";

    EXPECT_EQ(lanes().readoutAt(lanes().keyPoint(rowOf("Move X"), 1)), "Move X, frame 10: 100.0");

    window().runCommand("timeline.curves");
    EXPECT_FALSE(timeline().isCurves());
    EXPECT_FALSE(visible("timelineNormalise") || visible("timelineFit") || visible("timelineReadout"));
}

TEST_F(TimelineCurvesTest, draggingAKeyMovesItInTimeAndValueAsOneStep) {
    timeline().setCurves(true);
    const std::size_t row = rowOf("Move X");
    const CurveId moveX(xform_, "tx");
    const newui::Point start = lanes().keyPoint(row, 1);
    const float pixelsPerFrame = lanes().scale().pixelsPerFrame;
    const double perPixel = valuePerPixel(moveX);
    const std::size_t depth = document().undoStack().depth();

    lanes().onMouseDown(lanes(), start, newui::mbmLeftButton, 0);
    ASSERT_EQ(timeline().selectedKeys().size(), 1u);
    const newui::Point to(start.x + 2.0f * pixelsPerFrame, start.y - 40.0f);
    lanes().onMouseMove(lanes(), to, newui::mbmLeftButton, 0);
    EXPECT_TRUE(timeline().isDraggingKeys());
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 12.0}));
    EXPECT_NEAR(document().node(xform_).keyframes("tx")[1].value, 100.0 + 40.0 * perPixel, 1e-3);
    lanes().onMouseUp(lanes(), to, 0, 0);
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Move Keys");
    EXPECT_DOUBLE_EQ(lanes().rangeOf(moveX)->high, 100.0) << "the framing stays until Fit";

    window().undo();
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 10.0}));
    EXPECT_FLOAT_EQ(document().node(xform_).keyframes("tx")[1].value, 100.0f);

    const newui::Point back = lanes().keyPoint(row, 1);
    drag(back, newui::Point(back.x + 3.0f * pixelsPerFrame, back.y - 10.0f), newui::kmShift);
    EXPECT_EQ(frames("tx"), (std::vector<double>{0.0, 13.0}));
    EXPECT_FLOAT_EQ(document().node(xform_).keyframes("tx")[1].value, 100.0f) << "Shift keeps to the axis moved most";
}

TEST_F(TimelineCurvesTest, draggingAHandleShapesTheEaseAsOneStep) {
    ASSERT_EQ(document().setGraphKeyInterp({KeyRef{xform_, "tx", 0.0}, KeyRef{xform_, "tx", 10.0 / 24.0}}, KeyInterp::bezier, "Bezier"), 2u);
    timeline().setCurves(true);
    const std::size_t row = rowOf("Move X");
    const CurveId moveX(xform_, "tx");
    timeline().setSelectedKeys({KeyRef{xform_, "tx", 0.0}});
    const curvy::TimelineValueRange range = *lanes().rangeOf(moveX);
    const curvy::TimelineKeyHandles handles = timelinecurves::handlesOf(document().node(xform_).keyframes("tx"), 0, 24.0);
    ASSERT_TRUE(handles.out);
    const newui::Point handle(lanes().scale().x(handles.out->frame), lanes().yOf(range, handles.out->value));
    const std::optional<curvy::TimelineCurveHit> hit = lanes().curveHitAt(handle);
    ASSERT_TRUE(hit && hit->handle && hit->out && hit->row == row);

    const std::size_t depth = document().undoStack().depth();
    const newui::Point to(lanes().scale().x(5.0), lanes().yOf(range, 0.0));
    drag(handle, to);
    const Keyframe shaped = document().node(xform_).keyframes("tx")[0];
    EXPECT_EQ(shaped.tangent, KeyTangent::free);
    EXPECT_NEAR(shaped.outInfluence, 0.5f, 1e-4f);
    EXPECT_NEAR(shaped.outSlope, 0.0f, 1e-3f) << "a flat handle eases out";
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    EXPECT_EQ(document().undoStack().undoDescription(), "Shape Key Handle");
    EXPECT_EQ(timeline().selectedKeys().size(), 1u) << "a handle press keeps the selection";

    timeline().setSelectedKeys({KeyRef{xform_, "tx", 10.0 / 24.0}});
    const curvy::TimelineKeyHandles inHandles = timelinecurves::handlesOf(document().node(xform_).keyframes("tx"), 1, 24.0);
    ASSERT_TRUE(inHandles.in);
    const newui::Point in(lanes().scale().x(inHandles.in->frame), lanes().yOf(range, inHandles.in->value));
    drag(in, newui::Point(lanes().scale().x(8.0), lanes().yOf(range, 60.0)), newui::kmAlt);
    const Keyframe broken = document().node(xform_).keyframes("tx")[1];
    EXPECT_NE(broken.inSlope, broken.outSlope) << "Alt moves that handle alone";
}

TEST_F(TimelineCurvesTest, aBoxSelectsTheKeysInsideAndAClickOnNothingClears) {
    timeline().setCurves(true);
    const newui::Point x10 = lanes().keyPoint(rowOf("Move X"), 1);
    const newui::Point y10 = lanes().keyPoint(rowOf("Move Y"), 1);
    const float pixelsPerFrame = lanes().scale().pixelsPerFrame;
    drag(newui::Point(x10.x - 2.0f * pixelsPerFrame, x10.y - 10.0f), newui::Point(y10.x + 2.0f * pixelsPerFrame, y10.y + 10.0f));
    EXPECT_EQ(timeline().selectedKeys().size(), 2u) << "both keys on frame 10 (normalised, both at the top)";
    EXPECT_EQ(lanes().box().width(), 0.0f);

    const newui::Point empty(lanes().scale().x(5.0), lanes().getClientBounds().bottom() - 4.0f);
    lanes().onMouseDown(lanes(), empty, newui::mbmLeftButton, 0);
    lanes().onMouseUp(lanes(), empty, 0, 0);
    EXPECT_TRUE(timeline().selectedKeys().empty());
}

TEST_F(TimelineCurvesTest, aChipHidesACurveAndADoublePressEditsOnlyOne) {
    timeline().setCurves(true);
    curvy::TimelineHeaders& headers = timeline().view().headers();
    const std::size_t moveX = rowOf("Move X"), moveY = rowOf("Move Y");
    const float rowY = headers.getClientBounds().top() + (float(moveX) + 0.5f) * curvy::TimelineRowsBase::kRowHeight;
    const float chipX = headers.getClientBounds().left() + 4.0f + 2.0f * curvy::TimelineHeaders::kIndent + 6.0f;
    ASSERT_TRUE(headers.onChip(moveX, chipX));
    headers.onMouseDown(headers, newui::Point(chipX, rowY), newui::mbmLeftButton, 0);
    EXPECT_FALSE(timeline().view().isCurveShown(CurveId(xform_, "tx")));
    EXPECT_FALSE(lanes().editable(moveX));
    headers.onMouseDown(headers, newui::Point(chipX, rowY), newui::mbmLeftButton, 0);
    EXPECT_TRUE(lanes().editable(moveX));

    const float nameX = chipX + 40.0f;
    const float yRowY = headers.getClientBounds().top() + (float(moveY) + 0.5f) * curvy::TimelineRowsBase::kRowHeight;
    headers.onMouseDown(headers, newui::Point(nameX, yRowY), newui::mbmLeftButton, 0);
    EXPECT_FALSE(timeline().view().editedCurve()) << "one press is not a double press";
    headers.onMouseDown(headers, newui::Point(nameX, yRowY), newui::mbmLeftButton, 0);
    ASSERT_TRUE(timeline().view().editedCurve());
    EXPECT_EQ(*timeline().view().editedCurve(), CurveId(xform_, "ty"));
    EXPECT_FALSE(lanes().editable(moveX)) << "the others are guides";
    EXPECT_TRUE(lanes().editable(moveY));
    EXPECT_FALSE(lanes().curveHitAt(lanes().keyPoint(moveX, 0)) && lanes().curveHitAt(lanes().keyPoint(moveX, 0))->row == moveX);

    ASSERT_EQ(document().setGraphExpression(xform_, "rot", "frame"), "");
    EXPECT_FALSE(lanes().editable(rowOf("Rotate"))) << "an expression is drawn, not edited";
}

TEST_F(TimelineCurvesTest, theFullViewTakesTheCanvasAreaUntilEscOrTheCrumb) {
    const bool collapsedBefore = window().panels().dockCollapsed(curvy::DockSide::Bottom);
    window().runCommand("timeline.fullView");
    ASSERT_TRUE(timeline().isFullView());
    EXPECT_EQ(timeline().view().parent(), &window().canvas());
    EXPECT_TRUE(visible("timelineCrumb"));
    EXPECT_TRUE(window().panels().dockCollapsed(curvy::DockSide::Bottom));
    EXPECT_TRUE(timeline().isShown());
    EXPECT_FLOAT_EQ(timeline().view().bounds().width(), window().canvas().getClientBounds().width());
    const newui::gfx::Fill& fill = timeline().view().style().backgroundFill();
    EXPECT_EQ(fill.kind(), newui::gfx::PaintKind::Color) << "over the canvas the timeline hides the page and rulers under it";
    EXPECT_FLOAT_EQ(fill.color().a, 1.0f);

    EXPECT_TRUE(window().canvas().filterKey(0, newui::vkEscape));
    EXPECT_FALSE(timeline().isFullView());
    ASSERT_NE(timeline().view().parent(), nullptr);
    EXPECT_EQ(timeline().view().parent()->name(), "bottomAreaBody") << "back in the bottom dock";
    EXPECT_FALSE(visible("timelineCrumb"));
    EXPECT_EQ(timeline().view().style().backgroundFill().kind(), newui::gfx::PaintKind::None) << "docked, the dock shows behind it";
    EXPECT_EQ(window().panels().dockCollapsed(curvy::DockSide::Bottom), collapsedBefore);

    window().runCommand("timeline.fullView");
    newui::View* crumb = timeline().view().findView("timelineCrumbCanvas");
    ASSERT_NE(crumb, nullptr);
    crumb->onMouseDown(*crumb, newui::Point(2.0f, 2.0f), newui::mbmLeftButton, 0);
    EXPECT_FALSE(timeline().isFullView());

    window().runCommand("timeline.fullView");
    window().showGraph(true);
    EXPECT_TRUE(window().graphShown());
    EXPECT_FALSE(timeline().isFullView()) << "the graph and the full view take turns";
    window().runCommand("timeline.fullView");
    EXPECT_FALSE(window().graphShown());
    window().runCommand("view.timeline");
    EXPECT_FALSE(timeline().isFullView()) << "hiding the timeline leaves the full view";
}

TEST_F(TimelineCurvesTest, theWindowClosesWithTheTimelineInTheFullView) {
    window().runCommand("timeline.fullView");
    ASSERT_TRUE(timeline().isFullView());
    EXPECT_EQ(timeline().view().parent(), &window().canvas());
    // The fixture closes the window here: the canvas frees the timeline with its other children, once.
}

TEST_F(TimelineCurvesTest, scriptsSwitchModesAndPickCurves) {
    curvy::ScriptConsole& console = curvytest::sharedConsole();
    auto result = console.run("t = curvy.timeline\n"
                              "x = [r for r in t.rows() if r.label == 'Move X'][0]\n"
                              "print(t.mode(), t.normalised(), t.full_view(), t.edited_curve())\n"
                              "t.set_mode('curves')\n"
                              "t.set_normalised(False)\n"
                              "t.set_curve_shown(x.node, 'tx', False)\n"
                              "print(t.mode(), t.normalised(), t.curve_shown(x.node, 'tx'))\n"
                              "t.set_edited_curve(x.node, 'ty')\n"
                              "print(t.edited_curve()[1])\n"
                              "t.set_edited_curve(None)\n"
                              "t.fit_curves()\n"
                              "t.set_full_view(True)\n"
                              "print(t.full_view(), t.edited_curve())",
                              &document());
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "keys True False None\ncurves False False\nty\nTrue None\n");
    EXPECT_TRUE(timeline().isFullView());
    EXPECT_FALSE(console.run("curvy.timeline.set_mode('graph')", &document()).ok);
}
