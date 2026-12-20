#include "curvy/ui/timeline/animlayerscontroller.h"
#include "curvy/ui/timeline/animlayerspanel.h"
#include "curvy/ui/timeline/timelinecontroller.h"
#include "curvy/ui/workspace/activitycontroller.h"
#include "curvy/ui/workspace/popupmenu.h"
#include "curvy/ui/workspace/workspacemodel.h"
#include "testsupport.h"

#include <algorithm>
#include <string>

namespace {

    // AN-19: the animation layers in the editor (the commands, the chooser, the panel, the canvas cue, refusals, the timeline rows).
    class AnimLayersEditorTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Layers", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            layer_ = document().addLayer();
            look_ = document().addCircle(layer_, 100.0f, 100.0f, 30.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
            document().setShapeTransform(look_, {{"tx", 0.0f}});   // makes the transform node
            xform_ = document().itemTransform(look_);
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::AnimLayersController& layers() { return window().animLayers(); }
        curvy::WorkspaceModel& model() { return window().workspace(); }
        std::string chooserText() { return window().timeline().view().layerChooser().text(); }
        std::size_t warnings() {
            const auto& messages = window().activity().log().messages();
            return std::size_t(std::count_if(messages.begin(), messages.end(), [](const curvy::LogMessage& message) {
                return message.severity == curvy::Severity::warning;
            }));
        }
        void keyTx(double time, float value) {
            document().setTime(time);
            document().setGraphParam(xform_, "tx", value);
        }

        curvy::NodeRef layer_, look_, xform_;
    };

}

TEST_F(AnimLayersEditorTest, theCommandsAddStepAndRemoveLayersEachOneUndoStep) {
    const std::size_t depth = document().undoStack().depth();
    window().runCommand("layers.add");
    ASSERT_EQ(document().animLayers().size(), 1u);
    const std::uint32_t first = document().animLayers()[0].id;
    EXPECT_EQ(document().activeAnimLayer(), first);
    EXPECT_EQ(document().undoStack().depth(), depth + 1);
    window().runCommand("layers.add");
    ASSERT_EQ(document().animLayers().size(), 2u);
    const std::uint32_t second = document().activeAnimLayer();
    EXPECT_EQ(document().animLayers()[1].id, second) << "added above the active layer";

    window().runCommand("layers.previous");
    EXPECT_EQ(document().activeAnimLayer(), first);
    window().runCommand("layers.previous");
    EXPECT_EQ(document().activeAnimLayer(), 0u);
    const std::size_t atBase = document().undoStack().depth();
    window().runCommand("layers.previous");
    EXPECT_EQ(document().activeAnimLayer(), 0u) << "stops at the Base";
    EXPECT_EQ(document().undoStack().depth(), atBase);
    window().runCommand("layers.next");
    window().runCommand("layers.next");
    EXPECT_EQ(document().activeAnimLayer(), second);

    window().runCommand("layers.toggleMute");
    EXPECT_TRUE(document().findAnimLayer(second)->muted);
    window().runCommand("layers.toggleSolo");
    EXPECT_TRUE(document().findAnimLayer(second)->solo);
    window().runCommand("layers.toggleLock");
    EXPECT_TRUE(document().findAnimLayer(second)->locked);
    document().undoStack().undo();
    document().undoStack().undo();
    document().undoStack().undo();
    EXPECT_FALSE(document().findAnimLayer(second)->muted);

    window().runCommand("layers.remove");
    EXPECT_EQ(document().animLayers().size(), 1u);
    EXPECT_EQ(document().activeAnimLayer(), 0u);
    document().undoStack().undo();
    EXPECT_EQ(document().animLayers().size(), 2u);
}

TEST_F(AnimLayersEditorTest, commandsThatNeedALayerRefuseWithTheBaseActive) {
    window().runCommand("layers.remove");
    EXPECT_TRUE(model().hintRefused());
    EXPECT_NE(model().hintKeys().find("Base"), std::string::npos);
    window().runCommand("layers.mergeDown");
    window().runCommand("layers.bake");
    EXPECT_TRUE(document().animLayers().empty());
}

TEST_F(AnimLayersEditorTest, theChooserTheBadgeAndTheHintShowTheActiveLayer) {
    EXPECT_NE(chooserText().find("Base"), std::string::npos);
    EXPECT_EQ(layers().badgeText(), "");
    EXPECT_EQ(model().layerHint(), "");
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().renameAnimLayer(id, "Walk");
    document().setAnimLayerMode(id, jitnodes::AnimLayerMode::add);
    EXPECT_NE(chooserText().find("Walk"), std::string::npos);
    EXPECT_EQ(layers().badgeText(), "\xE2\x97\x8F Keying layer Walk (Add)");
    EXPECT_EQ(model().layerHint(), "Keying Walk");
    EXPECT_NE(model().hintInfo().find("Keying Walk"), std::string::npos);
    document().setAnimLayerLocked(id, true);
    EXPECT_NE(chooserText().find("locked"), std::string::npos);
    EXPECT_EQ(model().layerHint(), "Keying Walk (locked)");
    document().setActiveAnimLayer(0);
    EXPECT_EQ(layers().badgeText(), "");
    EXPECT_EQ(model().layerHint(), "");
}

TEST_F(AnimLayersEditorTest, theAnimateWorkspaceShowsThePanelAndDrawHidesIt) {
    const curvy::PanelInfo* info = window().panelLayout().find("animLayers");
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->title, "Anim Layers");
    window().setWorkspace(curvy::Settings::WorkspaceKind::Animate);
    EXPECT_TRUE(window().panels().panelShown("animLayers"));
    EXPECT_FALSE(window().animLayersPanel().collapsed());
    EXPECT_TRUE(window().animLayersPanel().list().isVisible()) << "a SubView made in code starts hidden";
    const newui::View* base = frame_.rootView().findView("animLayerRow_Base");
    ASSERT_NE(base, nullptr);
    EXPECT_TRUE(base->isVisible());
    window().setWorkspace(curvy::Settings::WorkspaceKind::Draw);
    EXPECT_FALSE(window().panels().panelShown("animLayers"));
    window().runCommand("panels.animLayers");
    EXPECT_TRUE(window().panels().panelShown("animLayers"));
}

TEST_F(AnimLayersEditorTest, theChooserOpensTheListAsAPopupAndChoosingCloses) {
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    curvy::AnimLayersCard& card = layers().card();
    EXPECT_FALSE(card.isOpen());
    layers().toggleCard();
    EXPECT_TRUE(card.isOpen());
    card.list().chooseLayer(0);
    EXPECT_FALSE(card.isOpen());
    EXPECT_EQ(document().activeAnimLayer(), 0u);
    layers().toggleCard();
    card.list().chooseLayer(id);
    EXPECT_EQ(document().activeAnimLayer(), id);
}

TEST_F(AnimLayersEditorTest, aLockedLayerRefusesWithTheHintInTheRefusalColourTheFlashAndOneLogLine) {
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().setAutoKey(true);
    window().runCommand("layers.toggleLock");
    ASSERT_TRUE(document().findAnimLayer(id)->locked);
    const std::size_t before = warnings();
    EXPECT_THROW(keyTx(0.0, 20.0f), std::runtime_error);
    EXPECT_TRUE(model().hintRefused());
    EXPECT_FALSE(layers().flashText().empty());
    EXPECT_THROW(keyTx(0.0, 21.0f), std::runtime_error);
    EXPECT_THROW(keyTx(0.0, 22.0f), std::runtime_error);
    EXPECT_EQ(warnings(), before + 1) << "a gesture refused again and again logs once";
    EXPECT_TRUE(document().node(xform_).layerKeyframes("tx", id).empty());
    window().runCommand("layers.toggleLock");
    keyTx(0.0, 23.0f);
    EXPECT_FALSE(model().hintRefused());
}

TEST_F(AnimLayersEditorTest, theMenuChangesTheColourDuplicatesAndSelectsTheLayersKeys) {
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().setAutoKey(true);
    keyTx(0.0, 10.0f);
    keyTx(1.0, 30.0f);
    ASSERT_EQ(document().node(xform_).layerKeyframes("tx", id).size(), 2u);

    std::vector<curvy::PanelMenuEntry> entries = layers().menuEntries();
    const auto find = [&entries](const std::string& text) {
        return std::find_if(entries.begin(), entries.end(), [&text](const curvy::PanelMenuEntry& entry) { return entry.text == text; });
    };
    for (const char* text : {"Merge down", "Bake into Base", "Rename...", "Duplicate layer", "Select keys on this layer"}) {
        EXPECT_NE(find(text), entries.end()) << text;
    }
    const auto purple = find("Colour: Purple");
    ASSERT_NE(purple, entries.end());
    EXPECT_FALSE(purple->checked);
    purple->run();
    EXPECT_EQ(document().animLayerColour(id), curvy::animLayerColourSet()[4]);
    entries = layers().menuEntries();
    EXPECT_TRUE(find("Colour: Purple")->checked);

    find("Select keys on this layer")->run();
    EXPECT_EQ(window().timeline().selectedKeys().size(), 2u);

    find("Duplicate layer")->run();
    ASSERT_EQ(document().animLayers().size(), 2u);
    EXPECT_NE(document().animLayers()[1].name.find("copy"), std::string::npos);
}

TEST_F(AnimLayersEditorTest, mergeDownAndBakeKeepWhatIsShown) {
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().setAutoKey(true);
    keyTx(0.0, 10.0f);
    keyTx(1.0, 30.0f);
    window().runCommand("layers.mergeDown");
    EXPECT_TRUE(document().animLayers().empty());
    EXPECT_FALSE(document().node(xform_).keyframes("tx").empty());
    document().undoStack().undo();
    EXPECT_EQ(document().activeAnimLayer(), id);
    window().runCommand("layers.bake");
    EXPECT_TRUE(document().animLayers().empty());
}

TEST_F(AnimLayersEditorTest, theTimelineRowsCarryTheLayerColourMutedAndTheWeights) {
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().setAutoKey(true);
    keyTx(0.0, 10.0f);
    keyTx(1.0, 30.0f);
    curvy::TimelineRowModel& rows = window().timeline().rows();
    rows.rebuild();
    const auto onLayer = [&rows, id]() -> const curvy::TimelineRow* {
        for (const curvy::TimelineRow& row : rows.rows()) {
            if (row.kind == curvy::TimelineRowKind::Param && row.layer == id) {
                return &row;
            }
        }
        return nullptr;
    };
    ASSERT_NE(onLayer(), nullptr);
    EXPECT_EQ(onLayer()->layerColour, document().animLayerColour(id));
    EXPECT_FALSE(onLayer()->muted);
    document().setAnimLayerMuted(id, true);
    rows.rebuild();
    EXPECT_TRUE(onLayer()->muted);

    EXPECT_TRUE(std::none_of(rows.rows().begin(), rows.rows().end(), [](const curvy::TimelineRow& row) {
        return row.kind == curvy::TimelineRowKind::Weights;
    })) << "no keyed weight, no group";
    document().setTime(0.0);
    document().keyAnimLayerWeight(id, 0.25f);
    document().setTime(1.0);
    document().keyAnimLayerWeight(id, 1.0f);
    rows.rebuild();
    const auto weights = std::find_if(rows.rows().begin(), rows.rows().end(), [](const curvy::TimelineRow& row) {
        return row.kind == curvy::TimelineRowKind::Weights;
    });
    ASSERT_NE(weights, rows.rows().end());
    EXPECT_EQ(weights->label, "Layer weights");
    const curvy::TimelineRow& weight = *(weights + 1);
    EXPECT_EQ(weight.kind, curvy::TimelineRowKind::Weight);
    EXPECT_EQ(weight.layer, id);
    EXPECT_EQ(weight.keys.size(), 2u);
    EXPECT_TRUE(rows.keysOf(weight).empty()) << "shown only";
    const std::vector<curvy::TimelineRowValue> values = rows.values();
    EXPECT_EQ(values[std::size_t(weights - rows.rows().begin()) + 1].text, "1.00");
}

TEST_F(AnimLayersEditorTest, theTransformPanelSaysWhereAnEditGoes) {
    const auto goes = [this]() { return dynamic_cast<newui::Label*>(frame_.rootView().findView("objectXformGoes_tx")); };
    window().graph().selectionModel().set(look_);
    window().runCommand("layers.add");
    const std::uint32_t id = document().activeAnimLayer();
    document().renameAnimLayer(id, "Walk");
    ASSERT_NE(goes(), nullptr);
    EXPECT_TRUE(goes()->isVisible());
    EXPECT_NE(goes()->text().find("Base"), std::string::npos) << "Walk does not animate tx: a plain edit goes to the Base";
    document().setAutoKey(true);
    EXPECT_NE(goes()->text().find("Walk"), std::string::npos);
    document().setAnimLayerLocked(id, true);
    EXPECT_NE(goes()->text().find("locked"), std::string::npos);
    document().setActiveAnimLayer(0);
    EXPECT_FALSE(goes()->isVisible());
}
