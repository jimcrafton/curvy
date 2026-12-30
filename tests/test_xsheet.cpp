#include "pythonconsole.h"
#include "testsupport.h"

#include "curvy/ui/workspace/docklayout.h"
#include "curvy/document/graphdocument.h"
#include "curvy/ui/panels/previewpanel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/timeline/xsheetpanel.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <stdexcept>
#include <string>
#include <vector>

// Timeline stage 6: the exposure edit, the Xsheet panel and the Preview panel (docs/timeline-research.md).
namespace {

    using jitnodes::KeyInterp;
    using jitnodes::Keyframe;

    Keyframe key(double frame, float value, KeyInterp interp) {
        Keyframe k;
        k.time = frame / 24.0;
        k.value = value;
        k.interp = interp;
        return k;
    }

    std::vector<std::string> describe(const std::vector<Keyframe>& keys) {
        std::vector<std::string> out;
        for (const Keyframe& k : keys) {
            out.push_back(std::to_string(long(std::lround(k.time * 24.0))) + "=" + std::to_string(long(std::lround(k.value))) +
                          (k.interp == KeyInterp::constant ? " hold" : ""));
        }
        return out;
    }

    class XsheetTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Xsheet", 612.0f, 792.0f);
            layer_ = document().addLayer("Layer");
            xform_ = selection().find(curvy::SelectionModel::Role::ObjectXform, layer_);
            circle_ = document().addCircle(layer_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            timeline().setFrame(0);
            document().setGraphKey(xform_, "tx", 0.0f);
            timeline().setFrame(10);
            document().setGraphKey(xform_, "tx", 100.0f);
            timeline().setFrame(0);
            window().runCommand("view.timeline");
            window().showDockPanel(&window().xsheetPanel());
            frame_.rootView().updateLayout();
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::TimelineController& timeline() { return window().timeline(); }
        curvy::XsheetView& sheet() { return window().xsheetPanel().view(); }

        std::size_t columnOf(const std::string& param) {
            const auto& columns = sheet().columns();
            for (std::size_t i = 0; i < columns.size(); ++i) {
                if (columns[i].param == param) {
                    return i;
                }
            }
            ADD_FAILURE() << "no column " << param;
            return columns.size();
        }

        newui::Point cell(std::size_t column, int frame) {
            return newui::Point(sheet().columnLeft(column) + 10.0f, sheet().rowTop(frame) + curvy::XsheetView::kRowHeight * 0.5f);
        }

        void type(std::initializer_list<std::uint32_t> keys) {
            for (std::uint32_t vk : keys) {
                sheet().onKeyDown(sheet(), 0, 0, 0, vk);
            }
        }

        curvy::NodeRef layer_;
        curvy::NodeRef xform_;
        curvy::NodeRef circle_;
    };

}

TEST(ExposeKeyframes, aHeldRunHoldsAndGivesBackWhatFollowed) {
    const std::vector<Keyframe> keys{key(0, 1.0f, KeyInterp::constant), key(12, 2.0f, KeyInterp::constant)};
    const std::vector<std::string> expected{"0=1 hold", "4=5 hold", "8=1 hold", "12=2 hold"};
    EXPECT_EQ(describe(curvy::GraphDocument::exposeKeyframes(keys, 24.0, 4, 7, 5.0f, true, 0.0f)), expected);

    const std::vector<std::string> overKey{"0=1 hold", "10=7 hold", "14=2 hold"};
    EXPECT_EQ(describe(curvy::GraphDocument::exposeKeyframes(keys, 24.0, 10, 13, 7.0f, true, 0.0f)), overKey)
        << "the key inside goes, and the restore key carries its value";

    const std::vector<std::string> same{"0=1 hold", "4=1 hold", "12=2 hold"};
    EXPECT_EQ(describe(curvy::GraphDocument::exposeKeyframes(keys, 24.0, 4, 7, 1.0f, true, 0.0f)), same)
        << "no restore key when the value after is the one typed";

    const std::vector<std::string> plain{"2=3 hold", "4=9 hold"};
    EXPECT_EQ(describe(curvy::GraphDocument::exposeKeyframes({}, 24.0, 2, 3, 3.0f, true, 9.0f)), plain)
        << "without keys the run gives back the plain value";
    EXPECT_THROW(curvy::GraphDocument::exposeKeyframes(keys, 24.0, 5, 4, 1.0f, true, 0.0f), std::invalid_argument);
}

TEST(ExposeKeyframes, anUnheldRunKeysEveryFrameWithTheEaseInEffect) {
    const std::vector<Keyframe> keys{key(0, 0.0f, KeyInterp::smooth), key(3, 30.0f, KeyInterp::linear)};
    const std::vector<Keyframe> result = curvy::GraphDocument::exposeKeyframes(keys, 24.0, 2, 4, 8.0f, false, 0.0f);
    const std::vector<std::string> expected{"0=0", "2=8", "3=8", "4=8"};
    EXPECT_EQ(describe(result), expected);
    EXPECT_EQ(result[1].interp, KeyInterp::smooth) << "a new key takes the ease of the key before it";
    EXPECT_EQ(result[2].interp, KeyInterp::linear) << "a key already there keeps its own";
}

TEST_F(XsheetTest, theColumnsAreTheKeyedParametersOfTheRows) {
    selection().selectNodes({layer_}, curvy::SelectionModel::Combine::Replace);
    const std::size_t moveX = columnOf("tx");
    ASSERT_LT(moveX, sheet().columns().size());
    EXPECT_EQ(sheet().columns()[moveX].node, xform_);
    EXPECT_FALSE(sheet().columns()[moveX].held);
    EXPECT_NE(sheet().columns()[moveX].title.find("Layer"), std::string::npos) << sheet().columns()[moveX].title;
    for (const curvy::XsheetColumn& column : sheet().columns()) {
        EXPECT_FALSE(column.keyframes.empty()) << column.param << ": a parameter without keys has no column";
    }
    EXPECT_EQ(sheet().cellText(moveX, 0), "0");
    EXPECT_EQ(sheet().cellText(moveX, 10), "100");
    EXPECT_EQ(sheet().cellText(moveX, 5), "") << "a keyed column writes only its keys";
}

TEST_F(XsheetTest, aHeldColumnWritesChangesAndBarsWhileItHolds) {
    timeline().setFrame(0);
    document().setGraphKey(xform_, "rot", 0.0f);
    timeline().setFrame(6);
    document().setGraphKey(xform_, "rot", 45.0f);
    document().setGraphKeyInterp({curvy::KeyRef{xform_, "rot", 0.0}, curvy::KeyRef{xform_, "rot", 6.0 / 24.0}}, KeyInterp::constant, "Hold");
    selection().selectNodes({layer_}, curvy::SelectionModel::Combine::Replace);
    const std::size_t rotate = columnOf("rot");
    ASSERT_LT(rotate, sheet().columns().size());
    ASSERT_TRUE(sheet().columns()[rotate].held);
    EXPECT_EQ(sheet().cellText(rotate, 0), "0");
    EXPECT_TRUE(sheet().cellHolds(rotate, 3));
    EXPECT_EQ(sheet().cellText(rotate, 6), "45");
    EXPECT_TRUE(sheet().cellHolds(rotate, 7));
}

TEST_F(XsheetTest, typingOverSelectedCellsExposesTheValueAsOneUndoStep) {
    selection().selectNodes({layer_}, curvy::SelectionModel::Combine::Replace);
    const std::size_t moveX = columnOf("tx");
    ASSERT_LT(moveX, sheet().columns().size());
    sheet().onMouseDown(sheet(), cell(moveX, 2), newui::mbmLeftButton, 0);
    sheet().onMouseUp(sheet(), cell(moveX, 2), 0, 0);
    sheet().onMouseDown(sheet(), cell(moveX, 4), newui::mbmLeftButton, newui::kmShift);
    sheet().onMouseUp(sheet(), cell(moveX, 4), 0, newui::kmShift);
    ASSERT_TRUE(sheet().selection());
    EXPECT_EQ(sheet().selection()->first, 2);
    EXPECT_EQ(sheet().selection()->last, 4);

    const std::size_t depth = document().undoStack().depth();
    type({newui::vkHyphen, newui::vkNumber4, newui::vkPeriod, newui::vkNumber5});
    EXPECT_EQ(sheet().typed(), "-4.5");
    type({newui::vkReturn});
    EXPECT_EQ(sheet().typed(), "");
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    const std::vector<std::string> expected{"0=0", "2=-5", "3=-5", "4=-5", "10=100"};
    EXPECT_EQ(describe(document().node(xform_).keyframes("tx")), expected);
    EXPECT_FLOAT_EQ(document().node(xform_).keyframes("tx")[1].value, -4.5f);
    EXPECT_EQ(sheet().cellText(columnOf("tx"), 3), "-4.5") << "the sheet shows the new keys";
}

TEST_F(XsheetTest, escapeDropsTheTypingThenHandsTheKeyboardBack) {
    selection().selectNodes({layer_}, curvy::SelectionModel::Combine::Replace);
    const std::size_t moveX = columnOf("tx");
    sheet().select(moveX, 1, 1);
    int handedBack = 0;
    timeline().onControlUsed += [&handedBack](curvy::TimelineController&) {
        ++handedBack;
        return newui::SyncReturn::Ignored;
    };
    type({newui::vkNumber7, newui::vkEscape});
    EXPECT_EQ(sheet().typed(), "");
    EXPECT_EQ(handedBack, 0);
    type({newui::vkEscape});
    EXPECT_EQ(handedBack, 1);
    EXPECT_EQ(document().node(xform_).keyframes("tx").size(), 2u) << "nothing was set";
    type({newui::vkDownArrow});
    EXPECT_EQ(sheet().selection()->first, 2);
}

TEST_F(XsheetTest, theFrameColumnMovesThePlayheadAndFollowKeepsItInView) {
    sheet().onMouseDown(sheet(), newui::Point(sheet().columnLeft(0) - 10.0f, cell(0, 7).y), newui::mbmLeftButton, 0);
    EXPECT_EQ(timeline().frame(), 7);

    ASSERT_TRUE(sheet().following());
    timeline().setFrame(document().frameRange().last);
    const float bottom = sheet().getClientBounds().bottom();
    EXPECT_LE(sheet().rowTop(document().frameRange().last) + curvy::XsheetView::kRowHeight, bottom + 0.5f);
    EXPECT_GT(sheet().scroll(), 0.0f);

    window().xsheetPanel().followToggle().setChecked(false);
    EXPECT_FALSE(sheet().following());
    timeline().setFrame(0);
    EXPECT_GT(sheet().scroll(), 0.0f) << "without Follow the sheet stays where it was";

    sheet().scrollTo(0.0f);
    sheet().onMouseWheel(sheet(), newui::Point(10.0f, 60.0f), -120.0f);
    EXPECT_FLOAT_EQ(sheet().scroll(), 3.0f * curvy::XsheetView::kRowHeight) << "one notch is three rows";
}

TEST_F(XsheetTest, thePreviewFollowsTheFrameAndPicksShapes) {
    window().showDockPanel(&window().previewPanel());
    frame_.rootView().updateLayout();
    curvy::PreviewPanel& panel = window().previewPanel();
    EXPECT_FALSE(panel.collapsed());
    timeline().setFrame(5);
    EXPECT_EQ(panel.frameText(), "frame 5");
    const BLPoint at5 = panel.view().origin();
    const double s5 = panel.view().scale();
    EXPECT_TRUE(panel.view().shapeKeyAt(newui::Point(float(at5.x + 150.0 * s5), float(at5.y + 100.0 * s5))).has_value())
        << "the picture is the frame's: the layer has moved 50 to the right by frame 5";
    timeline().setFrame(0);

    curvy::PreviewView& view = panel.view();
    ASSERT_GT(view.getClientBounds().width(), 10.0f);
    const BLPoint o = view.origin();
    const double s = view.scale();
    const newui::Point onCircle(float(o.x + 100.0 * s), float(o.y + 100.0 * s));
    ASSERT_TRUE(view.shapeKeyAt(onCircle).has_value());
    view.onMouseDown(view, onCircle, newui::mbmLeftButton, 0);
    view.onMouseUp(view, onCircle, 0, 0);
    EXPECT_FALSE(selection().empty());

    const newui::Point empty(float(o.x + 500.0 * s), float(o.y + 700.0 * s));
    view.onMouseDown(view, empty, newui::mbmLeftButton, 0);
    view.onMouseUp(view, empty, 0, 0);
    EXPECT_TRUE(selection().empty()) << "a click on nothing clears";

    view.setZoom(curvy::PreviewView::Zoom::Actual);
    EXPECT_DOUBLE_EQ(view.scale(), 1.0);
}

TEST_F(XsheetTest, theFullViewOpensThePreviewAndPutsItBack) {
    curvy::PreviewPanel& panel = window().previewPanel();
    ASSERT_TRUE(panel.collapsed());
    window().runCommand("timeline.fullView");
    ASSERT_TRUE(timeline().isFullView());
    EXPECT_FALSE(panel.collapsed());
    EXPECT_FALSE(window().panelLayout().find("preview")->userHidden);
    window().runCommand("timeline.fullView");
    ASSERT_FALSE(timeline().isFullView());
    EXPECT_TRUE(panel.collapsed()) << "back as it was";
}
