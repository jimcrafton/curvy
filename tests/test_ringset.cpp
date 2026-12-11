#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/ringset.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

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

TEST(RingSet, theShippedFileLoadsWithoutProblems) {
    const curvy::RingSet set = shipped();
    EXPECT_TRUE(set.problems().empty()) << set.problems().front().message;
    EXPECT_EQ(set.rings().size(), 17u);
    for (const curvy::RadialRing& ring : set.rings()) {
        EXPECT_FALSE(ring.slots.empty()) << ring.id;
        const bool timeline = ring.id.rfind("ring.timeline", 0) == 0;
        EXPECT_EQ(ring.openAtParent, timeline) << ring.id;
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
