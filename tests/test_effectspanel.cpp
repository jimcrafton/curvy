#include "curvy/document/effectnodes.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/panels/effectspanel.h"
#include "testsupport.h"

#include <newui/mouse_constants.h>

#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    class EffectsPanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Effects", 200.0f, 100.0f);
            window().showDockPanel(&panel());
            panel().setCollapsed(false);
        }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::EffectsPanel& panel() { return window().effectsPanel(); }
    };

}

TEST_F(EffectsPanelTest, listsWhatTheGraphHoldsHoweverItWasMade) {
    EXPECT_EQ(panel().count(), 0u);
    EXPECT_NE(panel().note().find("No effects"), std::string::npos);
    ASSERT_TRUE(panel().addEffect(curvy::gradeNodeType));
    const NodeRef vignette = document().addImageEffect(curvy::vignetteNodeType);
    ASSERT_EQ(panel().count(), 2u);
    EXPECT_EQ(panel().row(0).name().text(), "Colour grade");
    EXPECT_EQ(panel().row(1).effect(), vignette);
    EXPECT_EQ(panel().note(), "");
    document().removeGraphNode(vignette);
    EXPECT_EQ(panel().count(), 1u);
    EXPECT_FALSE(panel().row(1).isVisible());
}

TEST_F(EffectsPanelTest, theTickIsTheNodesBypass) {
    panel().addEffect(curvy::gradeNodeType);
    const NodeRef grade = panel().row(0).effect();
    panel().row(0).tick().setChecked(false);
    EXPECT_TRUE(document().node(grade).bypassed());
    EXPECT_EQ(panel().row(0).summary().text(), "off");
    document().undoStack().undo();
    EXPECT_FALSE(document().node(grade).bypassed());
    EXPECT_TRUE(panel().row(0).tick().isChecked());
}

TEST_F(EffectsPanelTest, theGripReordersInOneUndoStep) {
    panel().addEffect(curvy::gradeNodeType);
    panel().addEffect(curvy::vignetteNodeType);
    const NodeRef grade = panel().row(0).effect(), vignette = panel().row(1).effect();
    newui::View& grip = panel().row(1).grip();
    grip.onMouseDown(grip, newui::Point(4.0f, 10.0f), newui::mbmLeftButton, 0);
    grip.onMouseMove(grip, newui::Point(4.0f, -35.0f), newui::mbmLeftButton, 0);
    grip.onMouseUp(grip, newui::Point(4.0f, -35.0f), 0, 0);
    EXPECT_EQ(document().imageEffects(), (std::vector<NodeRef>{vignette, grade}));
    EXPECT_EQ(panel().row(0).effect(), vignette);
    document().undoStack().undo();
    EXPECT_EQ(document().imageEffects(), (std::vector<NodeRef>{grade, vignette}));
}

TEST_F(EffectsPanelTest, aRowSelectsItsNodeAndTheCrossRemovesIt) {
    panel().addEffect(curvy::gradeNodeType);
    panel().addEffect(curvy::vignetteNodeType);
    const NodeRef grade = panel().row(0).effect();
    panel().row(0).onMouseDown(panel().row(0), newui::Point(60.0f, 10.0f), newui::mbmLeftButton, 0);
    EXPECT_EQ(window().graph().selectionModel().primary(), grade);
    panel().row(0).remove().onClick(panel().row(0).remove());
    ASSERT_EQ(panel().count(), 1u);
    EXPECT_EQ(panel().row(0).name().text(), "Vignette");
}

TEST_F(EffectsPanelTest, theCommandTurnsTheEffectsOffInCameraViewOnly) {
    EXPECT_TRUE(window().canvas().effectsShown());
    window().runCommand("camera.add");
    window().runCommand("view.cameraEffects");
    EXPECT_TRUE(window().canvas().effectsShown()) << "not in Camera view";
    window().runCommand("camera.view");
    window().runCommand("view.cameraEffects");
    EXPECT_FALSE(window().canvas().effectsShown());
    window().runCommand("view.cameraEffects");
    EXPECT_TRUE(window().canvas().effectsShown());
}
