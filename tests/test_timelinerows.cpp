#include "testsupport.h"

#include "curvy/document/sketchdocument.h"
#include "curvy/document/timelinerows.h"

#include <newui/mouse_constants.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

    using curvy::TimelineRow;
    using curvy::TimelineRowKind;

    class TimelineRowsTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Rows", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::TimelineRowModel& rows() { return window().timeline().rows(); }

        std::vector<std::string> labels() {
            std::vector<std::string> out;
            for (const TimelineRow& row : rows().rows()) {
                out.push_back(std::string(std::size_t(row.depth) * 2, ' ') + row.label);
            }
            return out;
        }

        const TimelineRow* find(const std::string& label) {
            for (const TimelineRow& row : rows().rows()) {
                if (row.label == label) {
                    return &row;
                }
            }
            return nullptr;
        }

        curvy::NodeRef xformOf(const curvy::NodeRef& object) {
            return selection().find(curvy::SelectionModel::Role::ObjectXform, object);
        }

        // Keys Move X and Move Y of a layer at two frames: tx 0 -> 100, ty held at 5.
        void keyLayer(const curvy::NodeRef& layer, int from, int to) {
            const curvy::NodeRef xform = xformOf(layer);
            window().timeline().setFrame(from);
            document().setGraphKey(xform, "tx", 0.0f);
            document().setGraphKey(xform, "ty", 5.0f);
            window().timeline().setFrame(to);
            document().setGraphKey(xform, "tx", 100.0f);
            document().setGraphKey(xform, "ty", 5.0f);
        }
    };

}

TEST_F(TimelineRowsTest, aDocumentWithNoLayersHasTheDocumentRowOnly) {
    ASSERT_EQ(rows().rows().size(), 1u);
    EXPECT_EQ(rows().rows()[0].kind, TimelineRowKind::Document);
    EXPECT_TRUE(rows().rows()[0].keyFrames.empty());
}

TEST_F(TimelineRowsTest, layersComeFrontFirstWithTheirAnimatedParametersAndSummaries) {
    const curvy::NodeRef back = document().addLayer("Back");
    const curvy::NodeRef front = document().addLayer("Front");
    keyLayer(front, 6, 18);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Front", "    Move X", "    Move Y", "  Back"}));

    const TimelineRow& moveX = *find("Move X");
    EXPECT_EQ(moveX.kind, TimelineRowKind::Param);
    EXPECT_EQ(moveX.object, front);
    EXPECT_EQ(moveX.node, xformOf(front));
    EXPECT_EQ(moveX.param, "tx");
    ASSERT_EQ(moveX.keys.size(), 2u);
    EXPECT_DOUBLE_EQ(moveX.keys[0].frame, 6.0);
    EXPECT_DOUBLE_EQ(moveX.keys[1].frame, 18.0);
    EXPECT_FLOAT_EQ(moveX.keys[1].value, 100.0f);
    EXPECT_FALSE(moveX.stepped);
    EXPECT_EQ(find("Front")->keyFrames, (std::vector<double>{6.0, 18.0}));
    EXPECT_EQ(find("Front")->colour, moveX.colour) << "a parameter row takes its object's colour";
    EXPECT_TRUE(find("Back")->keyFrames.empty());
    EXPECT_EQ(rows().rows()[0].keyFrames, (std::vector<double>{6.0, 18.0}));
}

TEST_F(TimelineRowsTest, anExpressionIsARowWithoutKeysAndHeldKeysAreExposure) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    const curvy::NodeRef xform = xformOf(layer);
    ASSERT_EQ(document().setGraphExpression(xform, "rot", "frame * 15"), "");
    document().node(xform).setKeyframes("sx", {jitnodes::Keyframe{0.0, 1.0f, jitnodes::KeyInterp::constant},
                                               jitnodes::Keyframe{0.5, 2.0f, jitnodes::KeyInterp::constant}});
    rows().rebuild();

    const TimelineRow& rotate = *find("Rotate");
    EXPECT_EQ(rotate.expression, "frame * 15");
    EXPECT_TRUE(rotate.keys.empty());
    const TimelineRow& scale = *find("Scale X");
    EXPECT_TRUE(scale.stepped);
    EXPECT_DOUBLE_EQ(scale.keys[1].frame, 12.0);

    window().timeline().setFrame(2);
    const std::vector<curvy::TimelineRowValue> values = rows().values();
    const auto index = [this](const char* label) { return std::size_t(find(label) - rows().rows().data()); };
    EXPECT_EQ(values[index("Rotate")].text, "= frame * 15");
    EXPECT_EQ(values[index("Rotate")].keyState, -1);
    EXPECT_EQ(values[index("Scale X")].text, "1.00");
    EXPECT_EQ(values[index("Scale X")].keyState, 1) << "keyed, no key at frame 2";
}

TEST_F(TimelineRowsTest, groupsNestUnderTheirObjectAndKeepTheirOwnParameters) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    const curvy::NodeRef group = document().addGroup(layer, "Group");
    keyLayer(group, 0, 10);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Layer", "    Group", "      Move X", "      Move Y"}));
    EXPECT_EQ(find("Layer")->keyFrames, (std::vector<double>{0.0, 10.0})) << "the layer sums up the keys inside it";
    EXPECT_EQ(find("Group")->kind, TimelineRowKind::Group);
}

TEST_F(TimelineRowsTest, aClosedObjectHidesWhatIsUnderItAndKeepsItsSummary) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    document().addGroup(layer, "Group");
    keyLayer(layer, 0, 10);
    rows().setOpen(layer, false);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Layer"}));
    EXPECT_FALSE(find("Layer")->open);
    EXPECT_EQ(find("Layer")->keyFrames, (std::vector<double>{0.0, 10.0}));
    rows().setOpen(layer, true);
    EXPECT_EQ(labels().size(), 5u);
}

TEST_F(TimelineRowsTest, withASelectionOnlyItsObjectsAreListed) {
    const curvy::NodeRef first = document().addLayer("First");
    const curvy::NodeRef second = document().addLayer("Second");
    const curvy::NodeRef group = document().addGroup(second, "Inner");
    keyLayer(first, 0, 10);
    selection().set(group);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Second", "    Inner"})) << "the group and the layer around it";
    EXPECT_EQ(window().timeline().view().rowsShown().rows.size(), 3u) << "the view follows";

    selection().set(second);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Second", "    Inner"})) << "a selected layer lists what is inside";

    rows().setScope(curvy::TimelineScope::All);
    EXPECT_EQ(labels().size(), 6u);
    rows().setScope(curvy::TimelineScope::Selected);
    selection().clear();
    EXPECT_EQ(labels().size(), 6u) << "nothing selected: every object";
}

TEST_F(TimelineRowsTest, theRowsFollowEditsAndUndo) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    selection().set(layer);
    window().timeline().setFrame(4);
    window().runCommand("timeline.key");
    EXPECT_NE(find("Move X"), nullptr) << "the transform keys made rows";
    EXPECT_NE(find("Skew"), nullptr);
    window().undo();
    EXPECT_EQ(find("Move X"), nullptr);
    EXPECT_EQ(window().timeline().view().rowsShown().rows.size(), rows().rows().size());
}

TEST_F(TimelineRowsTest, eachAnimationLayerThatAnimatesAParameterIsItsOwnRow) {
    const curvy::NodeRef layer = document().addLayer("Front");
    keyLayer(layer, 0, 10);
    const std::uint32_t walk = document().addAnimLayer("Walk", jitnodes::AnimLayerMode::add);
    document().setActiveAnimLayer(walk);
    window().timeline().setFrame(5);
    document().setGraphKey(xformOf(layer), "tx", 80.0f);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Document", "  Front", "    Move X", "    Move X [Walk]", "    Move Y"}));

    const TimelineRow& base = *find("Move X");
    const TimelineRow& onWalk = *find("Move X [Walk]");
    EXPECT_EQ(base.layer, 0u);
    EXPECT_EQ(onWalk.layer, walk);
    EXPECT_EQ(base.keys.size(), 2u);
    ASSERT_EQ(onWalk.keys.size(), 1u);
    EXPECT_DOUBLE_EQ(onWalk.keys[0].frame, 5.0);
    EXPECT_FLOAT_EQ(onWalk.keys[0].value, 30.0f) << "the layer holds what is added to the base's 50";
    EXPECT_EQ(find("Front")->keyFrames, (std::vector<double>{0.0, 5.0, 10.0}));

    document().removeAnimLayer(walk);
    EXPECT_EQ(find("Move X [Walk]"), nullptr);
}

TEST_F(TimelineRowsTest, aRefusedWriteSaysWhyOnceAndLogsIt) {
    const curvy::NodeRef layer = document().addLayer("Front");
    keyLayer(layer, 0, 10);
    const std::uint32_t walk = document().addAnimLayer("Walk", jitnodes::AnimLayerMode::add);
    document().setActiveAnimLayer(walk);
    document().setAnimLayerLocked(walk, true);
    document().setAutoKey(true);
    curvy::MessageLog& log = window().activity().log();
    const std::size_t logged = log.messages().size();
    EXPECT_FALSE(document().setGraphFloatLive(xformOf(layer), "tx", 20.0f));
    EXPECT_FALSE(document().setGraphFloatLive(xformOf(layer), "tx", 21.0f));
    EXPECT_NE(window().workspace().hintKeys().find("on layer 'Walk': the layer is locked"), std::string::npos) << window().workspace().hintKeys();
    ASSERT_EQ(log.messages().size(), logged + 1) << "a drag refused on every move is logged once";
    EXPECT_NE(log.messages().back().text.find("tx cannot be set on layer 'Walk'"), std::string::npos) << log.messages().back().text;
}

TEST_F(TimelineRowsTest, theHeadersTwirlOpensAndClosesAndTheWheelScrolls) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    keyLayer(layer, 0, 10);
    window().runCommand("view.timeline");
    frame_.rootView().updateLayout();
    curvy::TimelineView& view = window().timeline().view();
    curvy::TimelineHeaders& headers = view.headers();
    ASSERT_GT(headers.bounds().height(), 0.0f);
    EXPECT_EQ(view.rowsShown().values.size(), view.rowsShown().rows.size());

    const float y = headers.getClientBounds().top() + curvy::TimelineRowsBase::kRowHeight * 1.5f;   // the layer's row
    EXPECT_EQ(headers.rowAt(y), 1u);
    const float x = headers.getClientBounds().left() + 4.0f + curvy::TimelineHeaders::kIndent + 6.0f;
    ASSERT_TRUE(headers.onTwirl(1, x));
    EXPECT_FALSE(headers.onTwirl(0, x)) << "the document's row does not close";
    headers.onMouseDown(headers, newui::Point(x, y), newui::mbmLeftButton, 0);
    EXPECT_FALSE(rows().isOpen(layer));
    EXPECT_EQ(view.rowsShown().rows.size(), 2u);
    headers.onMouseDown(headers, newui::Point(x, y), newui::mbmLeftButton, 0);
    EXPECT_TRUE(rows().isOpen(layer));

    view.lanes().onMouseWheel(view.lanes(), newui::Point(10.0f, 10.0f), -120.0f);   // one notch: three rows
    EXPECT_GE(view.rowsShown().scroll, 0.0f);
    const float most = (std::max)(float(view.rowsShown().rows.size()) * curvy::TimelineRowsBase::kRowHeight - view.lanes().bounds().height(), 0.0f);
    EXPECT_FLOAT_EQ(view.rowsShown().scroll, (std::min)(most, 3.0f * curvy::TimelineRowsBase::kRowHeight));
    view.scrollBy(-10000.0f);
    EXPECT_FLOAT_EQ(view.rowsShown().scroll, 0.0f);
}

TEST_F(TimelineRowsTest, theValuesFollowThePlayhead) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    keyLayer(layer, 0, 10);
    curvy::TimelineView& view = window().timeline().view();
    const auto moveX = [&view]() {
        const auto& shown = view.rowsShown();
        for (std::size_t i = 0; i < shown.rows.size(); ++i) {
            if (shown.rows[i].label == "Move X") {
                return shown.values[i];
            }
        }
        return curvy::TimelineRowValue();
    };
    window().timeline().setFrame(5);
    EXPECT_EQ(moveX().text, "50.0");
    EXPECT_EQ(moveX().keyState, 1);
    window().timeline().setFrame(10);
    EXPECT_EQ(moveX().text, "100.0");
    EXPECT_EQ(moveX().keyState, 2);
    EXPECT_EQ(view.lanes().scale().range, (curvy::FrameRange{0, 48}));
}

TEST_F(TimelineRowsTest, anInstancesRowShowsItsCycle) {
    const curvy::NodeRef layer = document().addLayer("Layer");
    const curvy::NodeRef star = document().makeSymbol({document().addCircle(layer, 50, 50, 10, newui::Color(1.0f, 0.0f, 0.0f, 1.0f))}, "Star");
    const curvy::NodeRef symbol = document().definitionOf(star);
    rows().rebuild();
    EXPECT_EQ(find("Star"), nullptr) << "nothing moves in it";
    const curvy::NodeRef dot = document().itemsOf(symbol).at(0);
    document().node(dot).setKeyframes("tx", {jitnodes::Keyframe{0.0, 0.0f, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, 24.0f, jitnodes::KeyInterp::linear}});
    rows().rebuild();
    const TimelineRow* row = find("Star");
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->kind, TimelineRowKind::Instance);
    EXPECT_TRUE(row->loops);
    ASSERT_GE(row->starts.size(), 2u);
    EXPECT_DOUBLE_EQ(row->starts[1] - row->starts[0], 24.0);
    EXPECT_TRUE(rows().keysOf(*row).empty());
    const curvy::NodeRef inner = document().instanceNodeOf(star);
    document().setGraphParam(inner, "timeMode", 1.0f);
    document().setGraphParam(inner, "timeOffset", 6.0f);
    rows().rebuild();
    row = find("Star");
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->loops);
    EXPECT_EQ(row->begins, 6.0);
    EXPECT_EQ(row->ends, 30.0);
    document().setGraphKey(inner, "timeSpeed", 1.0f);
    rows().rebuild();
    EXPECT_NE(find("Star Speed"), nullptr);
    const curvy::NodeRef circle = curvy::shapeOf(document(), dot);
    document().setExposed(circle, "radius", true, "Size");
    const auto sizeRows = [&] {
        return std::count_if(rows().rows().begin(), rows().rows().end(), [](const TimelineRow& each) { return each.param == "Size"; });
    };
    rows().rebuild();
    EXPECT_EQ(sizeRows(), 0) << "it only follows the symbol";
    document().setGraphKey(inner, "Size", 12.0f);
    rows().rebuild();
    EXPECT_EQ(sizeRows(), 1);
    document().setGraphParam(inner, "timeMode", 2.0f);
    rows().rebuild();
    EXPECT_EQ(find("Star"), nullptr) << "one frame has no cycle";

    selection().selectNodes({star}, curvy::SelectionModel::Combine::Replace);
    ASSERT_TRUE(selection().enterSymbol(star));
    rows().rebuild();
    EXPECT_NE(find("Star"), nullptr) << "the symbol being edited";
    EXPECT_EQ(rows().rows()[1].object, symbol);
}
