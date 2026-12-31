// Symbols in the editor: the commands, the Symbols panel, the editing bar, the Node panel's section and the Select tool (DG-55).
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/canvas/symbolbar.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/outlinetree.h"
#include "curvy/ui/panels/symbolspanel.h"
#include "curvy/ui/workspace/symbolscontroller.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <string>
#include <vector>

namespace {

    using curvy::NodeRef;

    class SymbolsPanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Symbols", 300.0f, 300.0f);
            layer_ = document().addLayer();
            a_ = document().addCircle(layer_, 100, 100, 20, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            b_ = document().addCircle(layer_, 160, 100, 20, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
            window().showDockPanel(&panel());
            panel().setCollapsed(false);
        }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::SymbolsPanel& panel() { return window().symbolsPanel(); }
        newui::Point at(double x, double y) {
            const BLPoint view = window().canvas().toView(BLPoint(x, y));
            return newui::Point(float(view.x), float(view.y));
        }
        void click(double x, double y) {
            window().pressed(pen_, at(x, y), newui::mbmLeftButton, 0);
            window().canvas().onMouseUp(window().canvas(), at(x, y), 0, 0);
        }
        void make() {
            selection().selectNodes({document().itemOf(a_), document().itemOf(b_)}, curvy::SelectionModel::Combine::Replace);
            window().runCommand("symbol.make");
            ASSERT_EQ(document().symbols().size(), 1u);
            symbol_ = document().symbols()[0];
        }

        NodeRef layer_, a_, b_, symbol_;
        newui::PenState pen_;
    };

}

TEST_F(SymbolsPanelTest, makeListsTheSymbolAndSelectsTheInstance) {
    EXPECT_NE(panel().note(), "");
    make();
    EXPECT_EQ(panel().note(), "");
    ASSERT_EQ(panel().count(), 1u);
    EXPECT_EQ(panel().row(0).name().text(), "Symbol 1");
    EXPECT_EQ(panel().row(0).count().text(), "1 instance");
    EXPECT_EQ(document().definitionOf(selection().primary()), symbol_);
    BLImageData pixels;
    BLImage preview = panel().row(0).preview();
    ASSERT_EQ(preview.get_data(&pixels), BL_SUCCESS);
    bool drawn = false;
    for (int y = 0; y < pixels.size.h; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(pixels.pixel_data) + y * pixels.stride);
        for (int x = 0; x < pixels.size.w; ++x) {
            drawn = drawn || row[x] == 0xFFFF0000u;
        }
    }
    EXPECT_TRUE(drawn);
    ASSERT_TRUE(panel().rename(symbol_, "Dots"));
    EXPECT_EQ(panel().row(0).name().text(), "Dots");
}

TEST_F(SymbolsPanelTest, aRowDroppedOnTheCanvasIsAnInstanceThere) {
    make();
    curvy::SymbolRow& row = panel().row(0);
    const newui::Point drop = row.screenToLocal(window().canvas().localToScreen(at(130, 200)));
    row.onMouseDown(row, newui::Point(10.0f, 10.0f), newui::mbmLeftButton, 0);
    row.onMouseMove(row, drop, newui::mbmLeftButton, 0);
    row.onMouseUp(row, drop, 0, 0);
    ASSERT_EQ(document().instancesOf(symbol_).size(), 2u);
    const NodeRef made = document().itemsOf(layer_).back();
    EXPECT_NEAR(document().node(made).getFloat("tx"), 130.0f, 1.0f);
    EXPECT_NEAR(document().node(made).getFloat("ty"), 200.0f, 1.0f);
    EXPECT_EQ(panel().row(0).count().text(), "2 instances");
    row.onMouseDown(row, newui::Point(10.0f, 10.0f), newui::mbmLeftButton, 0);
    row.onMouseUp(row, newui::Point(10.0f, 10.0f), 0, 0);
    EXPECT_EQ(document().instancesOf(symbol_).size(), 2u) << "a click adds none";
}

TEST_F(SymbolsPanelTest, aDoubleClickEditsAndEscDoneOrAClickBesideItLeaves) {
    make();
    curvy::SymbolBar& bar = window().symbolBar();
    EXPECT_EQ(bar.text(), "");
    ASSERT_TRUE(window().doubleClicked(pen_, at(100, 100), newui::mbmLeftButton, 0));
    EXPECT_EQ(selection().editedSymbol(), symbol_);
    EXPECT_EQ(bar.text(), "Editing symbol Symbol 1");
    click(160, 100);
    EXPECT_EQ(document().itemOf(selection().primary()), document().itemsOf(symbol_)[1]);
    bar.done().onClick(bar.done());
    EXPECT_FALSE(selection().editedSymbol().valid());
    EXPECT_EQ(bar.text(), "");

    window().runCommand("symbol.edit");
    ASSERT_EQ(selection().editedSymbol(), symbol_);
    click(250, 250);
    EXPECT_FALSE(selection().editedSymbol().valid());
    panel().onEditRequested(panel(), symbol_);
    ASSERT_EQ(selection().editedSymbol(), symbol_);
    window().runCommand("symbol.done");
    EXPECT_FALSE(selection().editedSymbol().valid());
}

TEST_F(SymbolsPanelTest, detachAndDeleteLeavePlainObjects) {
    make();
    std::string asked;
    bool answer = false;
    window().onConfirm.add([&](curvy::WorkspaceController&, const std::string&, const std::string& question, bool& yes) {
        asked = question;
        yes = answer;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    panel().onDeleteRequested(panel(), symbol_);
    EXPECT_NE(asked.find("1 instance"), std::string::npos);
    EXPECT_EQ(document().symbols().size(), 1u);
    answer = true;
    panel().onDeleteRequested(panel(), symbol_);
    EXPECT_TRUE(document().symbols().empty());
    EXPECT_EQ(document().itemsOf(layer_).size(), 2u);
    document().undoStack().undo();
    selection().selectNodes({document().itemsOf(layer_)[0]}, curvy::SelectionModel::Combine::Replace);
    window().runCommand("symbol.detach");
    EXPECT_EQ(document().itemsOf(layer_).size(), 2u);
    EXPECT_EQ(selection().items().size(), 2u);
    EXPECT_EQ(document().symbols().size(), 1u);
    asked.clear();
    panel().onDeleteRequested(panel(), symbol_);
    EXPECT_EQ(asked, "") << "not used: no question";
    EXPECT_TRUE(document().symbols().empty());
}

TEST_F(SymbolsPanelTest, theNodePanelExposesAndTheInstanceSetsAndResets) {
    make();
    curvy::SymbolSection& section = window().nodePanel().symbolSection();
    EXPECT_EQ(section.titleText(), "Instance of Symbol 1");
    EXPECT_EQ(section.count(), 0u);
    window().runCommand("symbol.edit");
    click(100, 100);
    ASSERT_TRUE(section.isVisible());
    std::size_t fill = section.count(), radius = section.count();
    for (std::size_t i = 0; i < section.count(); ++i) {
        fill = section.captionOf(i) == "Fill colour" ? i : fill;
        radius = section.captionOf(i) == "Radius" ? i : radius;
    }
    ASSERT_LT(fill, section.count());
    ASSERT_LT(radius, section.count());
    section.setExposed(fill, true);
    EXPECT_TRUE(section.exposed(fill));
    window().runCommand("symbol.done");
    ASSERT_EQ(section.count(), 1u);
    EXPECT_FALSE(section.canReset(0));
    section.setValue(0, "#0000FF");
    EXPECT_TRUE(section.canReset(0));
    EXPECT_EQ(section.valueOf(0).substr(0, 7), "#0000FF");
    section.reset(0);
    EXPECT_FALSE(section.canReset(0));
    EXPECT_EQ(section.valueOf(0).substr(0, 7), "#FF0000");
}

TEST_F(SymbolsPanelTest, anExposedValueIsShownOnceAndTheTagsFieldHidesTheProgramsOwn) {
    make();
    const NodeRef instance = document().itemsOf(layer_)[0];
    const NodeRef inner = document().instanceNodeOf(instance);
    const NodeRef circle = curvy::shapeOf(document(), document().itemsOf(symbol_)[0]);
    document().setExposed(circle, "radius", true, "Size");
    document().setExposed(curvy::findInShape(document(), curvy::SelectionModel::Role::Fill, document().itemsOf(symbol_)[0]), "r", true, "Dot");
    curvy::NodePanel& node = window().nodePanel();
    node.show(inner);
    ASSERT_TRUE(node.symbolSection().isVisible());
    EXPECT_EQ(node.symbolSection().count(), 2u);
    for (std::size_t row = 0; row < node.paramCount(); ++row) {
        const std::string name = node.paramCaption(row);
        EXPECT_TRUE(name != "Size" && name.compare(0, 3, "Dot") != 0 && name.compare(0, 4, "time") != 0) << name << " is in the symbol section";
    }
    const std::vector<std::string> kept = document().node(inner).userParamTags("Dot_a");
    ASSERT_FALSE(kept.empty());
    EXPECT_EQ(node.tagsText(), "");
    node.retag("mine timeOffset.scrub:O");
    EXPECT_EQ(node.tagsText(), "mine timeOffset.scrub:O");
    EXPECT_EQ(document().node(inner).userParamTags("Dot_a"), kept);
    node.retag("yours");
    EXPECT_EQ(document().node(inner).tags(), std::vector<std::string>{"yours"});
    EXPECT_EQ(document().node(inner).userParamTags("Dot_a"), kept) << "what is not shown stays";
    EXPECT_EQ(node.tagsText(), "yours");
    std::string refused;
    node.onRefused.add([&refused](curvy::NodePanel&, const std::string& why) {
        refused = why;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    node.retag("yours Dot_a.kind:other");
    EXPECT_NE(refused.find("Dot_a.kind:other"), std::string::npos) << refused;
    EXPECT_EQ(document().node(inner).userParamTags("Dot_a"), kept);
}

TEST_F(SymbolsPanelTest, theSectionSetsAnInstancesTime) {
    using Time = curvy::SymbolSection::Time;
    make();
    const NodeRef instance = document().itemsOf(layer_)[0];
    const NodeRef inner = document().instanceNodeOf(instance);
    const NodeRef dot = document().itemsOf(symbol_)[0];
    document().node(dot).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
    document().networkOf(dot.scope).markDirty(dot.id);
    curvy::SymbolSection& section = window().nodePanel().symbolSection();
    window().nodePanel().show(inner);
    EXPECT_EQ(section.mode(), jitnodes::InstanceTime::loop);
    EXPECT_TRUE(section.timeShown(Time::Offset));
    EXPECT_TRUE(section.timeShown(Time::Speed));
    EXPECT_FALSE(section.timeShown(Time::Frame));
    EXPECT_EQ(section.timeText(Time::Length), "24");
    section.setTime(Time::Offset, "-6");
    EXPECT_FLOAT_EQ(document().node(inner).getFloat("timeOffset"), -6.0f);
    section.setTime(Time::Speed, "0.5");
    EXPECT_FLOAT_EQ(document().node(inner).getFloat("timeSpeed"), 0.5f);
    section.toggleTimeKey(Time::Speed);
    EXPECT_EQ(document().node(inner).keyframes("timeSpeed").size(), 1u);
    EXPECT_EQ(section.timeKey(Time::Speed)->state(), curvy::KeyState::OnKey);
    section.setTime(Time::Length, "12");
    EXPECT_DOUBLE_EQ(document().symbolLength(symbol_), 12.0);
    section.setTime(Time::Length, "0");
    EXPECT_EQ(section.timeText(Time::Length), "24");
    section.setMode(jitnodes::InstanceTime::frame);
    EXPECT_FALSE(section.timeShown(Time::Speed));
    ASSERT_TRUE(section.timeShown(Time::Frame));
    section.setTime(Time::Frame, "-3");
    EXPECT_FLOAT_EQ(document().node(inner).getFloat("timeFrame"), 0.0f);
    section.setTime(Time::Frame, "7");
    EXPECT_EQ(section.timeText(Time::Frame), "7");
    window().undo();
    EXPECT_FLOAT_EQ(document().node(inner).getFloat("timeFrame"), 0.0f);
}

TEST_F(SymbolsPanelTest, selectingAMovingInstanceWithTheTimelineShown) {
    // Not through the command: the section has never been shown when the first instance is selected.
    symbol_ = document().definitionOf(document().makeSymbol({document().itemOf(a_), document().itemOf(b_)}));
    const NodeRef dot = document().itemsOf(symbol_)[0];
    ASSERT_FALSE(window().nodePanel().symbolSection().isVisible());
    document().setExposed(curvy::findInShape(document(), curvy::SelectionModel::Role::Fill, dot), "r", true, "Dot");
    document().node(dot).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
    document().networkOf(dot.scope).markDirty(dot.id);
    const NodeRef second = document().addInstance(symbol_, layer_, 100, 200);
    const NodeRef third = document().addInstance(symbol_, layer_, 100, 300);
    document().setGraphParam(document().instanceNodeOf(second), "timeOffset", 12.0f);
    document().setGraphParam(document().instanceNodeOf(third), "timeMode", 1.0f);
    window().runCommand("view.timeline");
    frame_.rootView().updateLayout();
    curvy::SelectionModel& selection = window().graph().selectionModel();
    for (const NodeRef& one : {second, third, document().itemsOf(layer_)[0], second}) {
        selection.selectNodes({one}, curvy::SelectionModel::Combine::Replace);
        frame_.rootView().updateLayout();
        window().timeline().setFrame(5);
        EXPECT_EQ(window().nodePanel().symbolSection().count(), 1u);
    }
}

TEST_F(SymbolsPanelTest, theSwatchOfAnExposedColourOpensTheColourCard) {
    make();
    const NodeRef instance = document().itemsOf(layer_)[0];
    const NodeRef inner = document().instanceNodeOf(instance);
    document().setExposed(curvy::findInShape(document(), curvy::SelectionModel::Role::Fill, document().itemsOf(symbol_)[0]), "r", true, "Dot");
    curvy::NodePanel& node = window().nodePanel();
    node.show(inner);
    node.symbolSection().onColourRequested(node.symbolSection(), document().instanceParams(instance).at(0));
    ASSERT_TRUE(node.colorPickerOpen());
    node.colorPicker()->applyColor(0.0, 0.0, 1.0, 1.0);
    EXPECT_FLOAT_EQ(document().node(inner).getFloat("Dot_b"), 1.0f);
    EXPECT_EQ(node.symbolSection().valueOf(0).substr(0, 7), "#0000FF");
    EXPECT_TRUE(document().instanceParams(instance).at(0).own);
}

TEST_F(SymbolsPanelTest, theOutlineMarksAnInstanceAndTheGraphEntersItsSymbol) {
    make();
    const NodeRef instance = document().itemsOf(layer_)[0];
    const std::vector<curvy::OutlineRow> rows = curvy::outlineItemRows(document(), selection(), instance, 0);
    EXPECT_EQ(rows[0].icon, "icons/node-symbol.svg");
    EXPECT_EQ(rows[0].text, "Symbol 1");
    ASSERT_TRUE(window().graph().enter(document().instanceNodeOf(instance)));
    EXPECT_EQ(window().graph().scope(), document().scopeOfSubnet(symbol_));
}
