#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/timelinerows.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/outlinepanel.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>

#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

// TX-19: what shows the graph follows an edit by what changed, not by reading the document again.

namespace {

    using curvy::GraphChanges;
    using curvy::NodeRef;
    using curvy::OutlineRow;
    using curvy::SketchDocument;
    using curvy::TimelineRow;

    const newui::Color kRed(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color kBlue(0.0f, 0.0f, 1.0f, 1.0f);

    std::string textOf(const OutlineRow& row) {
        return std::string(row.depth * 2, ' ') + row.key + "|" + row.text + "|" + row.summary + "|" + row.icon + "|" + std::to_string(int(row.kind)) + "|" +
               (row.chip ? std::to_string(row.chipColor) + "/" + std::to_string(row.chipAlpha) : "") + "|" + (row.hidden ? "hidden " : "") +
               (row.locked ? "locked " : "") + (row.active ? "active " : "") + (row.missing ? "font" : "");
    }

    std::string textOf(const TimelineRow& row) {
        std::string text = std::string(std::size_t(row.depth) * 2, ' ') + std::to_string(int(row.kind)) + "|" + row.label + "|" +
                           std::to_string(row.node.key()) + "|" + row.param + "|" + std::to_string(row.layer) + "|" + row.expression + "|";
        for (const double frame : row.keyFrames) {
            text += std::to_string(frame) + " ";
        }
        return text;
    }

    template <typename Row>
    std::vector<std::string> textsOf(const std::vector<Row>& rows) {
        std::vector<std::string> out;
        for (const Row& row : rows) {
            out.push_back(textOf(row));
        }
        return out;
    }

    class EditSpeed : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Edits", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            window().outlinePanel().setCollapsed(false);
            window().timeline().rows().setScope(curvy::TimelineScope::All);
        }

        SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }

        // The panels against the same rows read from the whole document.
        void expectInStep(const char* after) {
            EXPECT_EQ(textsOf(window().outlinePanel().rows()), textsOf(curvy::outlineDocumentRows(document(), selection()))) << after;
            TestOwner owner;
            auto& fresh = *owner.make<curvy::TimelineRowModel>(document(), selection());
            fresh.setScope(curvy::TimelineScope::All);
            fresh.rebuild();
            EXPECT_EQ(textsOf(window().timeline().rows().rows()), textsOf(fresh.rows())) << after;
        }
    };

}

TEST_F(EditSpeed, theChangesNameWhatWasEditedAndTheObjectsAroundIt) {
    const NodeRef layer = document().addLayer("Ink");
    const NodeRef circle = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const NodeRef other = document().addCircle(layer, 300.0f, 100.0f, 30.0f, kRed);
    EXPECT_TRUE(document().changesSince(0).everything);

    const std::uint64_t mark = document().changesSince(0).mark;
    EXPECT_TRUE(document().changesSince(mark).nodes.empty());

    document().setGraphParam(curvy::shapeOf(document(), circle), "radius", 40.0f);
    const GraphChanges changes = document().changesSince(mark);
    EXPECT_FALSE(changes.everything);
    EXPECT_TRUE(changes.rewired.empty()) << "a value is no wiring";
    EXPECT_EQ(1u, changes.nodes.count(curvy::shapeOf(document(), circle)));
    EXPECT_EQ(1u, changes.nodes.count(document().itemOf(circle)));
    EXPECT_EQ(1u, changes.nodes.count(layer));
    EXPECT_EQ(0u, changes.nodes.count(document().itemOf(other)));

    const NodeRef third = document().addCircle(layer, 200.0f, 300.0f, 30.0f, kRed);
    const GraphChanges added = document().changesSince(changes.mark);
    EXPECT_EQ(1u, added.rewired.count(document().scopeOfSubnet(layer)));
    EXPECT_EQ(1u, added.nodes.count(document().itemOf(third)));
}

TEST_F(EditSpeed, thePanelsShowWhatReadingTheWholeDocumentShows) {
    const NodeRef back = document().addLayer("Back");
    const NodeRef ink = document().addLayer("Ink");
    const NodeRef group = document().addGroup(ink, "Details");
    const NodeRef a = document().addCircle(ink, 100.0f, 100.0f, 30.0f, kRed);
    const NodeRef b = document().addCircle(group, 200.0f, 100.0f, 30.0f, kRed);
    const NodeRef text = document().addText(back, "Words", 50.0f, 400.0f, "", 20.0f, SketchDocument::PathLook());
    expectInStep("adding");

    const NodeRef itemA = document().itemOf(a), itemB = document().itemOf(b);
    const std::vector<std::pair<const char*, std::function<void()>>> edits = {
        {"colour", [&] { document().setShapesColor({a}, SketchDocument::LookKind::Fill, kBlue); }},
        {"move", [&] { document().transformItems({itemB}, jitnodes::Matrix2D::translation(5.0, 0.0), "Move"); }},
        {"retype", [&] { document().setGraphString(document().textNodeOf(text), "text", "Other words"); }},
        {"missing font", [&] { document().setGraphString(document().textNodeOf(text), "font", "No Such Font"); }},
        {"label", [&] { document().setObjectLabel(itemA, "Dot"); }},
        {"hide", [&] { document().setObjectVisible(group, false); }},
        {"lock", [&] { document().setObjectLocked(ink, true); }},
        {"unlock", [&] { document().setObjectLocked(ink, false); }},
        {"stroke", [&] { document().setShapesColor({a}, SketchDocument::LookKind::Stroke, kBlue); }},
        {"key", [&] { document().setGraphKey(itemB, "tx", 10.0f); }},
        {"key of a layer", [&] { document().setGraphKey(back, "ty", 10.0f); }},
        {"key inside a shape", [&] { document().setGraphKey(curvy::shapeOf(document(), a), "radius", 10.0f); }},
        {"selection", [&] { selection().set(back); }},
        {"another selection", [&] { selection().set(itemB); }},
        {"a shape in a group", [&] { document().addCircle(group, 250.0f, 100.0f, 30.0f, kRed); }},
        {"to another layer", [&] { document().moveItemsInto({itemA}, back); }},
        {"duplicate", [&] { document().duplicateItems({itemB}, 10.0f, 10.0f); }},
        {"delete", [&] { document().removeGraphNode(itemB); }},
        {"new layer", [&] { document().addLayer("Top"); }},
    };
    for (const auto& [name, edit] : edits) {
        edit();
        expectInStep(name);
    }
    for (std::size_t i = 0; document().undoStack().canUndo(); ++i) {
        document().undoStack().undo();
        expectInStep(("undo " + std::to_string(i)).c_str());
    }
    for (std::size_t i = 0; document().undoStack().canRedo(); ++i) {
        document().undoStack().redo();
        expectInStep(("redo " + std::to_string(i)).c_str());
    }
}

TEST_F(EditSpeed, aColourThatFollowsAnotherNodeKeepsItsChipInStep) {
    const NodeRef layer = document().addLayer("Ink");
    const NodeRef a = document().addCircle(layer, 100.0f, 100.0f, 30.0f, kRed);
    const NodeRef fill = curvy::findInShape(document(), curvy::SelectionModel::Role::Fill, a);
    document().setGraphExpression(fill, "r", "$T");
    expectInStep("the expression");
    window().timeline().setFrame(12);
    document().addLayer("Other");
    document().setObjectLabel(layer, "Renamed");
    expectInStep("an edit elsewhere at another time");
}

TEST_F(EditSpeed, anImportIsToldOnceHoweverMuchIsInIt) {
    const auto textsOfSvg = [](int texts) {
        std::string body = R"~(<svg xmlns="http://www.w3.org/2000/svg" width="600" height="800" viewBox="0 0 600 800">)~";
        for (int i = 0; i < texts; ++i) {
            body += "<text x=\"10\" y=\"" + std::to_string(20 + i * 10) + "\" font-family=\"Arial\" font-size=\"8\">Word</text>";
        }
        return body + "</svg>";
    };
    for (const int texts : {1, 60}) {
        TestOwner owner;
        SketchDocument& scratch = *owner.make<SketchDocument>();
        curvy::TaskProgress progress;
        ASSERT_TRUE(curvy::SvgFormat().read(textsOfSvg(texts), scratch, curvy::FormatOptions(), progress).ok);
        EXPECT_EQ(0u, scratch.undoStack().depth()) << "reading makes no steps";
        std::vector<std::size_t> told;
        newui::ScopedConnection listening = document().onGraphChanged.add([&](curvy::GraphDocument&) { told.push_back(document().texts().size()); return newui::SyncReturn(newui::SyncReturn::Ignored); });
        document().adoptImport(scratch, "texts");
        listening.disconnect();
        EXPECT_EQ((std::vector<std::size_t>{0, std::size_t(texts)}), told) << "once emptied, once with everything in it";
        EXPECT_EQ(0u, document().undoStack().depth());

        ASSERT_TRUE(curvy::SvgFormat().read(textsOfSvg(texts), scratch, curvy::FormatOptions(), progress).ok);
        const std::string items = scratch.copyItems(scratch.itemsOf(curvy::kNoNode));
        document().pasteItems(items, curvy::kNoNode, 0.0f, 0.0f, "Place");
        EXPECT_EQ(1u, document().undoStack().depth()) << "placing it is one step";
        EXPECT_EQ(std::size_t(2 * texts), document().texts().size());
    }
}

TEST_F(EditSpeed, anEditCostsTheSameHoweverManyTextsThereAre) {
    using Clock = std::chrono::steady_clock;
    const auto medianEdit = [this](int texts) {
        std::string body = R"~(<svg xmlns="http://www.w3.org/2000/svg" width="600" height="800" viewBox="0 0 600 800">)~";
        for (int i = 0; i < texts; ++i) {
            body += "<text x=\"" + std::to_string(10 + (i % 10) * 55) + "\" y=\"" + std::to_string(20 + (i / 10) % 75 * 10) +
                    "\" font-family=\"Arial\" font-size=\"8\">Word " + std::to_string(i % 50) + "</text>";
        }
        TestOwner owner;
        SketchDocument& scratch = *owner.make<SketchDocument>();
        curvy::TaskProgress progress;
        const curvy::IoResult result = curvy::SvgFormat().read(body + "</svg>", scratch, curvy::FormatOptions(), progress);
        EXPECT_TRUE(result.ok) << result.problem;
        document().adoptImport(scratch, "texts");
        const std::vector<NodeRef> all = document().texts();
        EXPECT_EQ(std::size_t(texts), all.size());
        const NodeRef text = document().textNodeOf(all[all.size() / 2]);
        document().transformItems({text}, jitnodes::Matrix2D::translation(1.0, 0.0), "Move");   // the first gives it a transform
        std::vector<double> times;
        for (int i = 0; i < 21; ++i) {
            const Clock::time_point start = Clock::now();
            document().setShapesColor({text}, SketchDocument::LookKind::Fill, newui::Color(float(i) / 30.0f, 0.0f, 0.0f, 1.0f));
            document().transformItems({text}, jitnodes::Matrix2D::translation(1.0, 0.0), "Move");
            document().setGraphString(text, "text", "Retyped " + std::to_string(i));
            times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        }
        std::sort(times.begin(), times.end());
        return times[times.size() / 2];
    };
    const double few = medianEdit(100), many = medianEdit(10000);
    std::printf("three edits: %.2f ms with 100 texts, %.2f ms with 10,000\n", few, many);
    EXPECT_LT(many, few * 2.0);
}

TEST_F(EditSpeed, thePanelsFollowEditsOfSymbolsAndTheirInstances) {
    const NodeRef layer = document().addLayer("Ink");
    const NodeRef loose = document().addCircle(layer, 300.0f, 300.0f, 20.0f, kRed);
    const NodeRef first = document().makeSymbol({document().addCircle(layer, 100.0f, 100.0f, 10.0f, kRed)}, "Dot");
    const NodeRef symbol = document().definitionOf(first);
    const NodeRef second = document().addInstance(symbol, layer, 200.0f, 100.0f);
    const NodeRef dot = document().itemsOf(symbol).at(0);
    const auto rowsOfInstances = [&] {
        const std::vector<TimelineRow>& rows = window().timeline().rows().rows();
        return std::count_if(rows.begin(), rows.end(), [](const TimelineRow& row) { return row.kind == curvy::TimelineRowKind::Instance; });
    };
    expectInStep("making them");
    EXPECT_EQ(0, rowsOfInstances());

    document().setSymbolLength(symbol, 12.0);
    EXPECT_EQ(2, rowsOfInstances()) << "a symbol with a length shows its loops";
    expectInStep("a length");
    const NodeRef inner = document().instanceNodeOf(second);
    document().setGraphParam(inner, "timeOffset", 5.0f);
    expectInStep("an offset");
    document().setGraphParam(inner, "timeMode", 1.0f);
    expectInStep("playing once");
    document().setSymbolLength(symbol, 20.0);
    expectInStep("another length");
    document().setShapesColor({dot}, SketchDocument::LookKind::Fill, kBlue);
    expectInStep("a colour inside the symbol");
    document().transformItems({dot}, jitnodes::Matrix2D::translation(3.0, 0.0), "Move");
    expectInStep("a move inside the symbol, which adds a node there");
    document().transformItems({loose}, jitnodes::Matrix2D::translation(3.0, 0.0), "Move");
    expectInStep("a move beside them");
    document().renameObject(symbol, "Point");
    expectInStep("a rename");
    document().undoStack().undo();
    expectInStep("its undo");
    while (document().undoStack().canUndo()) {
        document().undoStack().undo();
        expectInStep("an undo");
    }
    while (document().undoStack().canRedo()) {
        document().undoStack().redo();
        expectInStep("a redo");
    }
    EXPECT_EQ(2, rowsOfInstances());
}
