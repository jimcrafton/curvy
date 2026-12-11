#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/ringset.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

    // The rings as RingsController's functions made them before Resources/rings.json5 (ring menu plan, stage 1). Delete once stage 1 is
    // committed.
    struct OldRing {
        const char* id;
        curvy::RadialRing ring;
    };

    std::vector<OldRing> oldRings() {
        using curvy::RadialRing;
        return {
            {"ring.new", RadialRing{"", "New", "Create...", "dialog.new", {
                {"Letter", "1", "new.letter"}, {"A4", "2", "new.a4"}, {"Full HD", "3", "new.fullhd"}, {"Square", "4", "new.square"},
                {"Open", "O", "file.open"}, {"Import", "I", "file.importPdf"}, {"Settings", "S", "dialog.settings"}}, 3}},
            {"ring.create", RadialRing{"", "Create", "Shape options...", "dialog.shape", {
                {"Rectangle", "R", "tool.rect"}, {"Ellipse", "E", "tool.ellipse"}, {"Polygon", "P", "tool.polygon", "options.polygon"}, {"Star", "S", "tool.star", "options.star"},
                {"Line", "L", "tool.line"}, {"Freehand", "B", "tool.pencil", "options.pencil"}, {"Text", "T", "tool.text"}, {"Select", "V", "tool.select", "options.select"},
                {"Dimension", "M", "tool.dimension"}}}},
            {"ring.document", RadialRing{"", "Document", "Setup...", "dialog.setup", {
                {"New artboard", "A", "doc.newArtboard"}, {"New document", "N", "ring.new"}, {"Open", "O", "file.open"}, {"Save", "S", "file.save"},
                {"Export", "E", "ring.export"}, {"Import", "I", "ring.import"}, {"View", "V", "ring.view"}, {"Trace", "T", "tool.traceLine"}}}},
            {"ring.trace", RadialRing{"", "Trace", "Layer...", "ring.traceLayer", {
                {"Draw", "D", "ring.traceDraw"}, {"Select", "S", "tool.traceSelect"}, {"Dimension", "M", "tool.traceDimension"}, {"Snap", "N", "snap.toggle", "options.snap"},
                {"Perspective", "P", "tool.tracePerspective", "options.tracePerspective"}, {"Done", "X", "tool.select"}}}},
            {"ring.traceDraw", RadialRing{"", "Draw", "Back", "ring.trace", {
                {"Line", "L", "tool.traceLine"}, {"Rect", "R", "tool.traceRect"}, {"Ellipse", "E", "tool.traceEllipse"}, {"Curve", "C", "tool.traceCurve", "options.traceCurve"},
                {"Arc", "A", "tool.traceArc", "options.traceArc"}, {"PolyLine", "P", "tool.tracePolyline", "options.tracePolyline"}}}},
            {"ring.traceLayer", RadialRing{"", "Layer", "Back", "ring.trace", {
                {"Show / hide", "H", "view.toggleTrace"}, {"Lock", "K", "trace.lock"}, {"Delete all", "X", "trace.clear"},
                {"Place image", "P", "trace.placeImage"}, {"Image tool", "I", "tool.traceImage", "options.traceImage"},
                {"Guides", "G", "trace.toggleGuides"}}}},
            {"ring.export", RadialRing{"", "Export", "Back", "ring.document", {
                {"Image", "I", "file.exportImage"}, {"PDF", "P", "file.exportPdf"}, {"EPS", "E", "file.exportEps"}, {"Artboards", "A", "file.exportArtboards"},
                {"Render", "R", "file.renderOutput"}}}},
            {"ring.import", RadialRing{"", "Import", "Back", "ring.document", {
                {"Picture", "P", "file.placeImage"}, {"Trace", "T", "file.traceImage"}, {"PDF / AI", "F", "file.importPdf"}}}},
            {"ring.view", RadialRing{"", "View", "Back", "ring.document", {
                {"Toolbar", "T", "view.toolbar"}, {"Properties", "P", "view.properties"}, {"Rulers", "G", "ring.rulers"}, {"Fit page", "0", "view.fitPage"},
                {"Theme", "L", "view.theme"}, {"Graph", "N", "view.graph"}, {"Timeline", "M", "view.timeline"}, {"Settings", "S", "dialog.settings"},
                {"Dimensions", "D", "view.toggleDimensions"}}}},
            {"ring.rulers", RadialRing{"", "Rulers", "Back", "ring.view", {
                {"Rulers", "R", "view.toggleRulers"}, {"Guides", "G", "view.toggleGuides"}, {"Lock guides", "L", "view.lockGuides"},
                {"Clear guides", "C", "view.clearGuides"}, {"Reset origin", "O", "view.resetRulerOrigin"}}}},
            {"ring.object", RadialRing{"", "Object", "Properties...", "dialog.object", {
                {"Arrange", "1", "ring.arrange"}, {"Group", "2", "object.group"}, {"Color", "3", "card.color"}, {"Stroke", "4", "card.stroke"},
                {"Duplicate", "D", "edit.duplicate"}, {"Delete", "X", "edit.delete"}, {"Flip", "F", "object.flipHorizontal"}, {"Lock", "K", "object.lock"}}}},
            {"ring.arrange", RadialRing{"", "Arrange", "Back", "ring.object", {
                {"To front", "F", "arrange.bringToFront"}, {"Forward", "W", "arrange.bringForward"}, {"Backward", "B", "arrange.sendBackward"}, {"To back", "K", "arrange.sendToBack"}}}},
            {"ring.timelineEase", RadialRing{"", "Ease", "Back", "ring.timeline", {
                {"Linear", "L", "timeline.easeLinear"}, {"Smooth", "S", "timeline.easeSmooth"}, {"Step", "T", "timeline.easeStep"},
                {"Bezier", "B", "timeline.easeBezier"}, {"Ease in", "I", "timeline.easeIn"}, {"Ease out", "O", "timeline.easeOut"},
                {"In-out", "N", "timeline.easeInOut"}, {"Auto", "A", "timeline.autoTangents"}}}},
            {"ring.timelineScale", RadialRing{"", "Scale", "Back", "ring.timeline", {
                {"50%", "1", "timeline.scaleKeys50"}, {"80%", "2", "timeline.scaleKeys80"}, {"125%", "3", "timeline.scaleKeys125"},
                {"200%", "4", "timeline.scaleKeys200"}}}},
            {"ring.timelineRows", RadialRing{"", "Rows", "Back", "ring.timeline", {
                {"Selected / All", "A", "timeline.scope"}, {"Pin", "P", "timeline.pin"}, {"Normalise", "N", "timeline.normalise"},
                {"Fit", "T", "timeline.fit"}}}},
            {"ring.timeline", RadialRing{"", "{timeline}", "Rows...", "ring.timelineRows", {
                {"Ease", "E", "ring.timelineEase"}, {"Copy", "C", "timeline.copyKeys"}, {"Paste", "V", "timeline.pasteKeys"},
                {"Scale", "S", "ring.timelineScale"}, {"Delete", "X", "timeline.deleteKeys"}, {"Key", "K", "timeline.key"},
                {"Curves", "U", "timeline.curves"}, {"Full view", "F", "timeline.fullView"}}}},
            {"ring.node", RadialRing{"", "{node}", "Data...", "graph.data", {
                {"Display", "D", "graph.display"}, {"Bypass", "B", "graph.bypass"}, {"Freeze", "F", "graph.freeze"}, {"Rename", "R", "graph.rename"},
                {"Group", "G", "graph.group"}, {"Ungroup", "U", "graph.ungroup"}, {"Enter", "E", "graph.enter"}, {"Exit", "X", "graph.exit"}}}},
        };
    }

    curvy::RingSet shipped() {
        curvy::RingSet set;
        EXPECT_TRUE(set.load((curvy::executableDirectory() / "Resources" / "rings.json5").u8string()));
        return set;
    }

    curvy::RingSet parsed(const std::string& rings, const std::string& contexts = "") {
        curvy::RingSet set;
        set.fromText("{ version: 1, contexts: {" + contexts + "}, rings: [" + rings + "] }");
        return set;
    }

    bool mentions(const std::vector<curvy::RingSet::Problem>& problems, const std::string& words) {
        return std::any_of(problems.begin(), problems.end(), [&words](const curvy::RingSet::Problem& problem) {
            return problem.message.find(words) != std::string::npos;
        });
    }

}

TEST(RingSet, theShippedFileMakesTheRingsTheOldFunctionsMade) {
    const curvy::RingSet set = shipped();
    EXPECT_TRUE(set.problems().empty()) << set.problems().front().message;
    const std::vector<OldRing> old = oldRings();
    ASSERT_EQ(set.rings().size(), old.size());
    for (const OldRing& expected : old) {
        const curvy::RadialRing* ring = set.find(expected.id);
        ASSERT_NE(ring, nullptr) << expected.id;
        EXPECT_EQ(ring->title, expected.ring.title) << expected.id;
        EXPECT_EQ(ring->caption, expected.ring.caption) << expected.id;
        EXPECT_EQ(ring->hubCommand, expected.ring.hubCommand) << expected.id;
        EXPECT_EQ(ring->bottomSlot, expected.ring.bottomSlot) << expected.id;
        ASSERT_EQ(ring->slots.size(), expected.ring.slots.size()) << expected.id;
        for (std::size_t i = 0; i < ring->slots.size(); ++i) {
            EXPECT_EQ(ring->slots[i].label, expected.ring.slots[i].label) << expected.id << " slot " << i;
            EXPECT_EQ(ring->slots[i].key, expected.ring.slots[i].key) << expected.id << " slot " << i;
            EXPECT_EQ(ring->slots[i].command, expected.ring.slots[i].command) << expected.id << " slot " << i;
            EXPECT_EQ(ring->slots[i].optionsCommand, expected.ring.slots[i].optionsCommand) << expected.id << " slot " << i;
        }
        const bool timeline = std::string(expected.id).rfind("ring.timeline", 0) == 0;
        EXPECT_EQ(ring->openAtParent, timeline) << expected.id;
    }
}

TEST(RingSet, eachContextOpensTheRingOpenRingShowedBefore) {
    const curvy::RingSet set = shipped();
    const std::vector<std::pair<std::string, std::string>> expected = {
        {"timeline", "ring.timeline"}, {"node", "ring.node"}, {"noDocument", "ring.new"}, {"tracing", "ring.trace"},
        {"overShape", "ring.object"}, {"page", "ring.create"}, {"workspace", "ring.document"}};
    for (const auto& [context, id] : expected) {
        const curvy::RadialRing* ring = set.ringFor(context);
        ASSERT_NE(ring, nullptr) << context;
        EXPECT_EQ(ring->id, id);
    }
    EXPECT_EQ(set.commandForKey("ring.node", "B"), "graph.bypass");
    EXPECT_EQ(set.commandForKey("ring.node", "Q"), "");
}

TEST(RingSet, aNullSlotIsAGapThatKeepsItsPosition) {
    const curvy::RingSet set = parsed(R"({ id: "ring.a", slots: [ { label: "One", key: "1", command: "a.one" }, null, { label: "Three", key: "3", command: "a.three" } ] })");
    EXPECT_TRUE(set.problems().empty()) << set.problems().front().message;
    const curvy::RadialRing* ring = set.find("ring.a");
    ASSERT_NE(ring, nullptr);
    ASSERT_EQ(ring->slots.size(), 3u);
    EXPECT_TRUE(ring->slots[1].isGap());
    EXPECT_EQ(ring->slots[2].command, "a.three");
}

TEST(RingSet, aRepeatedKeyIsClearedOnTheSecondSlot) {
    const curvy::RingSet set = parsed(R"({ id: "ring.a", slots: [ { label: "One", key: "A", command: "a.one" }, { label: "Two", key: "A", command: "a.two" } ] })");
    EXPECT_TRUE(mentions(set.problems(), "already used"));
    EXPECT_EQ(set.find("ring.a")->slots[0].key, "A");
    EXPECT_EQ(set.find("ring.a")->slots[1].key, "");
    EXPECT_EQ(set.find("ring.a")->slots[1].command, "a.two");
}

TEST(RingSet, aKeyMustBeOneCapitalLetterOrDigit) {
    for (const char* key : {"a", "AB", "F1", "-", ""}) {
        const curvy::RingSet set = parsed(std::string(R"({ id: "ring.a", slots: [ { label: "One", key: ")") + key + R"(", command: "a.one" } ] })");
        EXPECT_EQ(set.find("ring.a")->slots[0].key, "") << key;
        EXPECT_EQ(mentions(set.problems(), "capital letter"), std::string(key) != "") << key;
    }
}

TEST(RingSet, slotsPastTheLimitAreLeftOut) {
    std::string slots;
    for (int i = 0; i < curvy::RingSet::maxSlots + 2; ++i) {
        slots += R"({ label: "S", command: "a.s" },)";
    }
    const curvy::RingSet set = parsed(R"({ id: "ring.a", slots: [)" + slots + "] }");
    EXPECT_EQ(int(set.find("ring.a")->slots.size()), curvy::RingSet::maxSlots);
    EXPECT_TRUE(mentions(set.problems(), "more than"));
}

TEST(RingSet, aContextMustBeKnownAndNameARing) {
    const curvy::RingSet set = parsed(R"({ id: "ring.a", slots: [ { label: "One", command: "a.one" } ] })",
                                      R"(page: "ring.a", workspace: "ring.missing", nowhere: "ring.a")");
    EXPECT_EQ(set.ringFor("page")->id, "ring.a");
    EXPECT_EQ(set.ringFor("workspace"), nullptr);
    EXPECT_EQ(set.ringFor("nowhere"), nullptr);
    EXPECT_TRUE(mentions(set.problems(), "names no ring"));
    EXPECT_TRUE(mentions(set.problems(), "not one openRing knows"));
}

TEST(RingSet, aRingNeedsAnIdOnceOnly) {
    const curvy::RingSet set = parsed(R"({ title: "No id" }, { id: "ring.a", title: "First" }, { id: "ring.a", title: "Second" })");
    ASSERT_EQ(set.rings().size(), 1u);
    EXPECT_EQ(set.rings()[0].title, "First");
    EXPECT_TRUE(mentions(set.problems(), "no ring.* id"));
    EXPECT_TRUE(mentions(set.problems(), "defined twice"));
}

TEST(RingSet, aBrokenFileGivesNoRingsAndSaysSo) {
    curvy::RingSet set;
    set.fromText("{ rings: [ ");
    EXPECT_TRUE(set.rings().empty());
    EXPECT_FALSE(set.problems().empty());
    EXPECT_FALSE(set.load("Z:/no/such/rings.json5"));
    EXPECT_TRUE(mentions(set.problems(), "cannot read"));
}

TEST(RingSet, checkFindsUnknownCommandsAndRingsNothingOpens) {
    TestOwner owner;
    curvy::CommandRegistry registry;
    registry.add(owner.component(), "a.one", "One", "Test", [] {});
    registry.add(owner.component(), "ring.a", "Ring a", "Test", [] {});
    registry.add(owner.component(), "ring.b", "Ring b", "Test", [] {});
    registry.add(owner.component(), "ring.c", "Ring c", "Test", [] {});
    registry.add(owner.component(), "a.planned", "Planned", "Test", [] {}).planned = true;
    const curvy::RingSet set = parsed(R"(
        { id: "ring.a", hub: "a.hub", slots: [ { label: "One", command: "a.one", options: "a.box" }, { label: "Sub", command: "ring.zzz" }, { label: "B", command: "ring.b" } ] },
        { id: "ring.b", hub: "ring.a", slots: [ { label: "Later", command: "a.planned" } ] },
        { id: "ring.c", slots: [ { label: "One", command: "a.one" } ] })", R"(page: "ring.a")");
    const std::vector<curvy::RingSet::Problem> problems = set.check(registry);
    EXPECT_TRUE(mentions(problems, "hub: unknown command a.hub"));
    EXPECT_TRUE(mentions(problems, "options: unknown command a.box"));
    EXPECT_TRUE(mentions(problems, "ring.zzz names no ring"));
    const auto unreached = std::find_if(problems.begin(), problems.end(), [](const curvy::RingSet::Problem& problem) {
        return problem.message.find("no context and no other ring") != std::string::npos;
    });
    ASSERT_NE(unreached, problems.end());
    EXPECT_EQ(unreached->ring, "ring.c");
    const auto planned = std::find_if(problems.begin(), problems.end(), [](const curvy::RingSet::Problem& problem) {
        return problem.message.find("no slot runs a built command") != std::string::npos;
    });
    ASSERT_NE(planned, problems.end());
    EXPECT_EQ(planned->ring, "ring.b");
    EXPECT_TRUE(planned->warning);
}
