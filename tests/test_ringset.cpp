#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/ringset.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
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

namespace {

    const char* const twoSlots = R"({ id: "ring.a", title: "A", caption: "Back", hub: "a.hub", slots: [
        { label: "One", key: "O", command: "a.one" }, { label: "Two", key: "T", command: "a.two" } ] },
        { id: "ring.b", title: "B", slots: [ { label: "Bee", command: "b.bee" } ] })";

    curvy::RadialSlot slot(const std::string& label, const std::string& key, const std::string& command, const std::string& options = "") {
        return curvy::RadialSlot{label, key, command, options};
    }

}

TEST(RingSetOverrides, aChangedSlotSurvivesTheRoundTripThroughText) {
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    EXPECT_EQ(set.setSlot("ring.a", 1, slot("Arc", "A", "a.arc", "a.arcBox")), "");
    EXPECT_EQ(set.setSlot("ring.a", 0, curvy::RadialSlot()), "");
    EXPECT_EQ(set.setRing("ring.a", std::string("Make"), std::nullopt, std::string("a.other")), "");
    EXPECT_EQ(set.setContext("workspace", "ring.b"), "");

    curvy::RingSet loaded = parsed(twoSlots, R"(page: "ring.a")");
    loaded.overridesFromText(set.overridesToText());
    EXPECT_TRUE(loaded.problems().empty()) << loaded.problems().front().message;
    const curvy::RadialRing* ring = loaded.find("ring.a");
    ASSERT_NE(ring, nullptr);
    ASSERT_EQ(ring->slots.size(), 2u);
    EXPECT_TRUE(ring->slots[0].isGap());
    EXPECT_EQ(ring->slots[1].label, "Arc");
    EXPECT_EQ(ring->slots[1].key, "A");
    EXPECT_EQ(ring->slots[1].command, "a.arc");
    EXPECT_EQ(ring->slots[1].optionsCommand, "a.arcBox");
    EXPECT_EQ(ring->title, "Make");
    EXPECT_EQ(ring->caption, "Back");
    EXPECT_EQ(ring->hubCommand, "a.other");
    EXPECT_EQ(loaded.ringFor("workspace")->id, "ring.b");
    EXPECT_TRUE(loaded.isOverridden("ring.a"));
    EXPECT_FALSE(loaded.isOverridden("ring.b"));
    EXPECT_EQ(loaded.overridesToText(), set.overridesToText());
}

TEST(RingSetOverrides, aChangedDefaultShowsThroughForSlotsTheUserDidNotTouch) {
    curvy::RingSet set = parsed(twoSlots);
    set.setSlot("ring.a", 0, slot("Mine", "M", "a.mine"));
    set.fromText(R"({ version: 1, contexts: {}, rings: [ { id: "ring.a", title: "A2", slots: [
        { label: "New one", key: "O", command: "a.newOne" }, { label: "New two", key: "T", command: "a.newTwo" } ] } ] })");
    const curvy::RadialRing* ring = set.find("ring.a");
    ASSERT_NE(ring, nullptr);
    EXPECT_EQ(ring->title, "A2");
    EXPECT_EQ(ring->slots[0].command, "a.mine");
    EXPECT_EQ(ring->slots[1].command, "a.newTwo");
}

TEST(RingSetOverrides, aKeyTheUserGaveWinsOverADefaultThatTookItLater) {
    curvy::RingSet set = parsed(twoSlots);
    set.setSlot("ring.a", 0, slot("Mine", "X", "a.mine"));
    set.fromText(R"({ version: 1, contexts: {}, rings: [ { id: "ring.a", slots: [
        { label: "One", key: "O", command: "a.one" }, { label: "Two", key: "X", command: "a.two" } ] } ] })");
    EXPECT_EQ(set.find("ring.a")->slots[0].key, "X");
    EXPECT_EQ(set.find("ring.a")->slots[1].key, "");
    EXPECT_TRUE(mentions(set.problems(), "taken by a slot you changed"));
}

TEST(RingSetOverrides, settingWhatTheDefaultHoldsDropsTheOverride) {
    curvy::RingSet set = parsed(twoSlots);
    set.setSlot("ring.a", 1, slot("Arc", "A", "a.arc"));
    set.setRing("ring.a", std::string("Make"), std::nullopt, std::nullopt);
    EXPECT_TRUE(set.isOverridden("ring.a"));
    set.setSlot("ring.a", 1, slot("Two", "T", "a.two"));
    set.setRing("ring.a", std::string("A"), std::nullopt, std::nullopt);
    EXPECT_FALSE(set.isOverridden("ring.a"));
    EXPECT_FALSE(set.hasOverrides());
}

TEST(RingSetOverrides, aSlotPastTheLastAddsSlotsWithGapsBetween) {
    curvy::RingSet set = parsed(twoSlots);
    EXPECT_EQ(set.setSlot("ring.a", 4, slot("Five", "5", "a.five")), "");
    const curvy::RadialRing* ring = set.find("ring.a");
    ASSERT_EQ(ring->slots.size(), 5u);
    EXPECT_TRUE(ring->slots[2].isGap());
    EXPECT_TRUE(ring->slots[3].isGap());
    EXPECT_EQ(ring->slots[4].command, "a.five");
    EXPECT_EQ(set.setSlot("ring.a", 4, curvy::RadialSlot()), "");
    EXPECT_EQ(set.find("ring.a")->slots.size(), 2u);
    EXPECT_FALSE(set.isOverridden("ring.a"));
}

TEST(RingSetOverrides, setSlotRefusesABadOrTakenKeyAnUnknownRingAndAnIndexOutOfRange) {
    curvy::RingSet set = parsed(twoSlots);
    EXPECT_NE(set.setSlot("ring.a", 1, slot("Arc", "O", "a.arc")), "");
    EXPECT_NE(set.setSlot("ring.a", 1, slot("Arc", "a", "a.arc")), "");
    EXPECT_NE(set.setSlot("ring.zzz", 0, slot("Arc", "A", "a.arc")), "");
    EXPECT_NE(set.setSlot("ring.a", -1, slot("Arc", "A", "a.arc")), "");
    EXPECT_NE(set.setSlot("ring.a", curvy::RingSet::maxSlots, slot("Arc", "A", "a.arc")), "");
    EXPECT_FALSE(set.hasOverrides());
    EXPECT_EQ(set.setSlot("ring.a", 0, slot("Own key", "O", "a.own")), "");   // the slot's own key is not taken
    EXPECT_EQ(set.find("ring.a")->slots[0].key, "O");
}

TEST(RingSetOverrides, contextsAreCheckedAndReset) {
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    EXPECT_NE(set.setContext("nowhere", "ring.a"), "");
    EXPECT_NE(set.setContext("page", "ring.zzz"), "");
    EXPECT_EQ(set.setContext("page", "ring.b"), "");
    EXPECT_EQ(set.ringFor("page")->id, "ring.b");
    set.resetContext("page");
    EXPECT_EQ(set.ringFor("page")->id, "ring.a");
    EXPECT_FALSE(set.hasOverrides());
}

TEST(RingSetOverrides, resetPutsOneRingOrEverythingBack) {
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    set.setSlot("ring.a", 0, slot("Mine", "M", "a.mine"));
    set.setSlot("ring.b", 0, slot("Mine", "M", "b.mine"));
    set.setContext("page", "ring.b");
    set.reset("ring.a");
    EXPECT_EQ(set.find("ring.a")->slots[0].command, "a.one");
    EXPECT_EQ(set.find("ring.b")->slots[0].command, "b.mine");
    set.resetAll();
    EXPECT_EQ(set.find("ring.b")->slots[0].command, "b.bee");
    EXPECT_EQ(set.ringFor("page")->id, "ring.a");
    EXPECT_FALSE(set.hasOverrides());
}

TEST(RingSetOverrides, anOverrideForARingTheDefaultsLackIsKeptForSaving) {
    curvy::RingSet set = parsed(twoSlots);
    set.overridesFromText(R"({ version: 1, contexts: { tracing: "ring.gone" }, rings: [ { id: "ring.gone", title: "Gone", slots: [ { index: 0, label: "X", command: "x.x" } ] } ] })");
    EXPECT_EQ(set.find("ring.gone"), nullptr);
    EXPECT_EQ(set.ringFor("tracing"), nullptr);
    const std::string saved = set.overridesToText();
    EXPECT_NE(saved.find("ring.gone"), std::string::npos);
    EXPECT_NE(saved.find("tracing"), std::string::npos);
}

TEST(RingSetOverrides, aBadOverrideEntryIsSkippedAndReported) {
    curvy::RingSet set = parsed(twoSlots);
    set.overridesFromText(R"({ version: 1, contexts: { nowhere: "ring.a" }, rings: [ { title: "No id" },
        { id: "ring.a", slots: [ { label: "No index", command: "a.x" }, { index: 0, label: "Bad key", key: "ab", command: "a.bad" } ] } ] })");
    EXPECT_TRUE(mentions(set.problems(), "not one openRing knows"));
    EXPECT_TRUE(mentions(set.problems(), "no ring.* id"));
    EXPECT_TRUE(mentions(set.problems(), "has no index"));
    EXPECT_TRUE(mentions(set.problems(), "capital letter"));
    EXPECT_EQ(set.find("ring.a")->slots[0].command, "a.bad");
    EXPECT_EQ(set.find("ring.a")->slots[0].key, "");
    set.overridesFromText("{ rings: [");
    EXPECT_FALSE(set.hasOverrides());
    EXPECT_TRUE(mentions(set.problems(), "not a valid json5 object"));
}

TEST(RingSetOverrides, savingNoOverridesRemovesTheFile) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyRingSetOverrides" / "rings.json5";
    curvy::RingSet set = parsed(twoSlots);
    set.setSlot("ring.a", 0, slot("Mine", "M", "a.mine"));
    ASSERT_TRUE(set.saveOverrides(file.u8string()));
    curvy::RingSet loaded = parsed(twoSlots);
    loaded.loadOverrides(file.u8string());
    EXPECT_EQ(loaded.find("ring.a")->slots[0].command, "a.mine");
    loaded.resetAll();
    ASSERT_TRUE(loaded.saveOverrides(file.u8string()));
    EXPECT_FALSE(std::filesystem::exists(file));
    loaded.loadOverrides(file.u8string());
    EXPECT_FALSE(loaded.hasOverrides());
    std::filesystem::remove_all(file.parent_path());
}
