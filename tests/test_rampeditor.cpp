#include "testsupport.h"

#include "curvy/nodepanel.h"
#include "curvy/rampeditorcard.h"

#include <newui/controls.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/undostack.h>

#include <gtest/gtest.h>

namespace {

    class RampEditorTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Ramp", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            remap_ = window().document().addGraphNode("remap", "shape");
            panel().show(remap_);
            row_ = rowOf("ramp");
        }

        curvy::NodePanel& panel() { return window().nodePanel(); }
        std::size_t rowOf(const std::string& caption) {
            for (std::size_t i = 0; i < panel().paramCount(); ++i) {
                if (panel().paramCaption(i) == caption) {
                    return i;
                }
            }
            return ~std::size_t(0);
        }
        std::string stored() { return window().document().node(remap_).getString("ramp"); }

        bool drag(curvy::RampCurveView& curve, const newui::Point& from, const newui::Point& to, std::uint32_t keys = 0) {
            curve.onMouseDown(curve, from, newui::mbmLeftButton, keys);
            const bool down = curve.isDragging();
            curve.onMouseMove(curve, to, newui::mbmLeftButton, keys);
            curve.onMouseUp(curve, to, newui::mbmLeftButton, keys);
            return down;
        }

        curvy::NodeRef remap_;
        std::size_t row_ = 0;
    };

}

TEST_F(RampEditorTest, aRampParameterIsARowWithItsTextAndANumberRowsStayNumbers) {
    ASSERT_NE(~std::size_t(0), row_);
    EXPECT_TRUE(panel().paramIsRamp(row_));
    EXPECT_FALSE(panel().paramIsRamp(rowOf("inMax")));
    EXPECT_NE(std::string::npos, panel().paramValue(row_).find("linear"));
}

TEST_F(RampEditorTest, aTypedRampIsOneUndoStepAndABadOneIsRefusedWithTheParsersMessage) {
    std::string refused;
    panel().onRefused = [&](const std::string& message) { refused = message; };
    const std::size_t depth = window().document().undoStack().depth();
    panel().setParam(row_, "0 0 smooth, 0.5 0.9 monotone, 1 1");
    EXPECT_EQ("0 0 smooth, 0.5 0.9 monotone, 1 1", stored()) << "kept as typed";
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());
    EXPECT_EQ("", refused);

    const std::string before = stored();
    panel().setParam(row_, "0 0, 0.5 oops");
    EXPECT_NE("", refused);
    EXPECT_EQ(before, stored());
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());
    window().document().undoStack().undo();
    EXPECT_EQ("0 0 linear, 1 1 linear", stored());
}

TEST_F(RampEditorTest, theCardOpensOnTheRowsRampAndEditsTheParameterOneUndoStepPerChange) {
    panel().toggleRampEditor(row_);
    ASSERT_TRUE(panel().rampEditorOpen());
    curvy::RampEditorCard& card = *panel().rampEditor();
    EXPECT_EQ(stored(), card.text());
    EXPECT_EQ("Point 1 of 2", card.pointLabel());

    const std::size_t depth = window().document().undoStack().depth();
    card.addPoint();
    EXPECT_EQ(3u, card.model().size());
    EXPECT_EQ(card.text(), stored()) << "the node follows the card";
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());

    EXPECT_TRUE(card.setValueText("0.8"));
    EXPECT_FLOAT_EQ(0.8f, card.model().points()[card.model().selected()].value);
    EXPECT_EQ(card.text(), stored());
    EXPECT_EQ(depth + 2, window().document().undoStack().depth());
    EXPECT_FALSE(card.setValueText("abc"));

    card.chooseInterpolation(4);
    EXPECT_NE(std::string::npos, stored().find("monotone"));
    EXPECT_TRUE(card.choosePreset("Step"));
    EXPECT_EQ(3u, card.model().size());
    EXPECT_FLOAT_EQ(1.0f, card.model().eval(0.8f));

    card.reset();
    EXPECT_EQ("0 0 linear, 1 1 linear", stored());
    card.deleteSelected();
    EXPECT_EQ(2u, card.model().size()) << "the last two points stay";

    EXPECT_FALSE(card.setRampText("1 2 nonsense"));
    EXPECT_NE("", card.errorText());
    EXPECT_TRUE(card.setRampText("0 0, 0.25 0.75, 1 1"));
    EXPECT_EQ(3u, card.model().size());

    panel().toggleRampEditor(row_);
    EXPECT_FALSE(panel().rampEditorOpen());
}

TEST_F(RampEditorTest, draggingAPointOnTheCurveMovesItAndIsOneUndoStep) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    ASSERT_NE(nullptr, card.curve());
    curvy::RampCurveView& curve = *card.curve();
    card.setRampText("0 0, 0.5 0.5, 1 1");
    const std::size_t depth = window().document().undoStack().depth();

    const newui::Point from = curve.pointPosition(1);
    EXPECT_EQ(1u, curve.pointAt(from).value());
    const newui::Point to(from.x, from.y - 30.0f);
    ASSERT_TRUE(drag(curve, from, to));
    EXPECT_GT(card.model().points()[1].value, 0.6f);
    EXPECT_EQ(card.text(), stored());
    EXPECT_EQ(depth + 1, window().document().undoStack().depth());

    const newui::Point beyond(curve.pointPosition(2).x + 40.0f, curve.pointPosition(1).y);
    drag(curve, curve.pointPosition(1), beyond);
    EXPECT_LT(card.model().points()[1].pos, card.model().points()[2].pos) << "a point cannot pass its neighbour";
    const std::size_t shift = depth + 2;
    const newui::Point again = curve.pointPosition(1);
    drag(curve, again, newui::Point(curve.pointPosition(2).x + 40.0f, again.y), newui::kmShift);
    EXPECT_FLOAT_EQ(card.model().points()[1].pos, card.model().points()[2].pos) << "Shift lets it sit on the next one";
    EXPECT_EQ(shift + 1, window().document().undoStack().depth());
}

TEST_F(RampEditorTest, aPressOnEmptyCurveAddsAPointAndARightClickRemovesOne) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    curvy::RampCurveView& curve = *card.curve();
    const newui::Point a = curve.pointPosition(0), b = curve.pointPosition(1);
    const newui::Point middle((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    EXPECT_FALSE(curve.pointAt(middle).has_value());
    ASSERT_TRUE(drag(curve, middle, middle));
    EXPECT_EQ(3u, card.model().size());
    EXPECT_EQ(1u, card.model().selected());

    const newui::Point away(middle.x, middle.y - 80.0f);
    curve.onMouseDown(curve, away, newui::mbmLeftButton, 0);
    EXPECT_FALSE(curve.isDragging()) << "empty space away from the curve does nothing";
    EXPECT_EQ(3u, card.model().size());

    curve.onMouseDown(curve, curve.pointPosition(1), newui::mbmRightButton, 0);
    EXPECT_EQ(2u, card.model().size());
    EXPECT_EQ(card.text(), stored());
}

TEST_F(RampEditorTest, theThumbnailOpensTheCardAndAnotherNodeClosesIt) {
    ASSERT_NE(nullptr, panel().findView("nodeRampThumb" + std::to_string(row_)));
    auto* thumb = dynamic_cast<curvy::RampThumbView*>(panel().findView("nodeRampThumb" + std::to_string(row_)));
    ASSERT_NE(nullptr, thumb);
    thumb->onClicked(*thumb);
    EXPECT_TRUE(panel().rampEditorOpen());
    panel().show(curvy::NodeRef());
    EXPECT_FALSE(panel().rampEditorOpen());
}

TEST_F(RampEditorTest, theDeleteKeyRemovesTheSelectedPointButNeverTheLastTwo) {
    panel().toggleRampEditor(row_);
    curvy::RampEditorCard& card = *panel().rampEditor();
    curvy::RampCurveView& curve = *card.curve();
    const newui::Point a = curve.pointPosition(0), b = curve.pointPosition(1);
    const newui::Point middle((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    ASSERT_TRUE(drag(curve, middle, middle));
    ASSERT_EQ(3u, card.model().size());

    curve.onKeyDown(curve, 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(2u, card.model().size());
    EXPECT_EQ(card.text(), stored());

    curve.onKeyDown(curve, 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(2u, card.model().size());
}

TEST_F(RampEditorTest, theRampRowShowsItsPointCountAndAnEditButtonOpensTheCard) {
    auto* count = dynamic_cast<newui::Label*>(panel().findView("nodeRampCount" + std::to_string(row_)));
    auto* edit = dynamic_cast<newui::Button*>(panel().findView("nodeRampEdit" + std::to_string(row_)));
    ASSERT_NE(nullptr, count);
    ASSERT_NE(nullptr, edit);
    EXPECT_TRUE(edit->isVisible());
    EXPECT_EQ(std::to_string(curvy::RampModel::fromText(stored()).size()) + " pts", count->text());
    edit->onClick(*edit);
    EXPECT_TRUE(panel().rampEditorOpen());
}
