#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/ringset.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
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
    EXPECT_EQ(set.rings().size(), 35u);
    for (const curvy::RadialRing& ring : set.rings()) {
        EXPECT_EQ(ring.slots.empty(), !ring.dynamic.empty()) << ring.id << ": only a ring the editor fills ships empty";
        const bool timeline = ring.id.rfind("ring.timeline", 0) == 0;
        const bool category = ring.id.rfind("ring.nodes.", 0) == 0;
        const bool places = ring.id == "ring.newArtboard";   // the artboard goes where the document ring opened
        const bool text = ring.id == "ring.textAnimate";
        EXPECT_EQ(ring.openAtParent, timeline || category || places || text) << ring.id;
    }
    ASSERT_NE(set.find("ring.nodes.assets"), nullptr);
    EXPECT_EQ(set.find("ring.nodes.assets")->dynamic, "assets");
}

TEST(RingSet, aDynamicRingIsReadWrittenAndNeedsNoBuiltSlot) {
    curvy::RingSet set = parsed("{ id: 'ring.a', title: 'A', hub: 'x', dynamic: 'assets', slots: [] },"
                                "{ id: 'ring.b', title: 'B', hub: 'x', dynamic: 'weather', slots: [{ label: 'X', command: 'x' }] }",
                                "page: 'ring.a', workspace: 'ring.b'");
    ASSERT_NE(set.find("ring.a"), nullptr);
    EXPECT_EQ(set.find("ring.a")->dynamic, "assets");
    EXPECT_EQ(set.find("ring.b")->dynamic, "") << "a kind the editor does not fill is dropped";
    EXPECT_TRUE(mentions(set.problems(), "dynamic \"weather\""));
    TestOwner owner;
    curvy::CommandRegistry registry;
    registry.add(owner.component(), "x", "X", "Test", [] {});
    const std::vector<curvy::RingSet::Problem> found = set.check(registry);
    EXPECT_FALSE(std::any_of(found.begin(), found.end(), [](const curvy::RingSet::Problem& p) {
        return p.ring == "ring.a" && p.message.find("no slot runs") != std::string::npos;
    }));
    curvy::RingSet again;
    again.fromText(set.toText());
    ASSERT_NE(again.find("ring.a"), nullptr);
    EXPECT_EQ(again.find("ring.a")->dynamic, "assets");
}

TEST(RingSet, theAssetSlotsListRecentAssetsFirstThenByNameUpToElevenThenMore) {
    curvy::RadialRing ring;
    ring.id = "ring.nodes.assets";
    std::vector<std::string> assets;
    for (const char* name : {"zebra", "apple", "banana", "avocado", "cherry", "date", "elder", "fig", "grape", "kiwi", "lemon", "mango", "nut"}) {
        assets.push_back(name);
    }
    curvy::fillAssetSlots(ring, assets, {"mango", "circle", "zebra", "mango"}, "graph.browseNodes");
    ASSERT_EQ(int(ring.slots.size()), curvy::RingSet::maxSlots);
    EXPECT_EQ(ring.slots[0].label, "mango") << "the newest recent asset first; a recent type that is no asset is left out";
    EXPECT_EQ(ring.slots[0].command, "node.add.mango");
    EXPECT_EQ(ring.slots[1].label, "zebra");
    EXPECT_EQ(ring.slots[2].label, "apple") << "then the rest by name";
    EXPECT_EQ(ring.slots[3].label, "avocado");
    EXPECT_EQ(ring.slots[10].label, "kiwi") << "eleven assets in all";
    EXPECT_EQ(ring.slots[11].label, "More...");
    EXPECT_EQ(ring.slots[11].command, "graph.browseNodes");
    std::vector<std::string> keys;
    for (const curvy::RadialSlot& slot : ring.slots) {
        if (!slot.key.empty()) {
            EXPECT_EQ(std::count(keys.begin(), keys.end(), slot.key), 0) << slot.key;
            keys.push_back(slot.key);
        }
    }
    EXPECT_EQ(ring.slots[0].key, "M");
    EXPECT_EQ(ring.slots[2].key, "A");
    EXPECT_EQ(ring.slots[3].key, "V") << "avocado: A is taken, so its next letter";

    curvy::RadialRing none;
    curvy::fillAssetSlots(none, {}, {}, "graph.browseNodes");
    ASSERT_EQ(none.slots.size(), 1u);
    EXPECT_EQ(none.slots[0].label, "More...");
}

TEST(RingSet, eachContextOpensTheRingOpenRingShowedBefore) {
    const curvy::RingSet set = shipped();
    const std::vector<std::pair<std::string, std::string>> expected = {
        {"timeline", "ring.timeline"}, {"node", "ring.node"}, {"noDocument", "ring.new"}, {"tracing", "ring.trace"},
        {"overPoint", "ring.points"}, {"overText", "ring.text"}, {"overShape", "ring.object"}, {"artboard", "ring.artboard"}, {"page", "ring.create"}, {"workspace", "ring.document"}, {"graphEmpty", "ring.nodes"}};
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

namespace {

    curvy::RadialRing ownRing(const std::string& id) {
        curvy::RadialRing ring;
        ring.id = id;
        ring.title = "Mine";
        ring.slots = {slot("One", "O", "a.one"), curvy::RadialSlot(), slot("Bee", "B", "b.bee"), curvy::RadialSlot()};
        return ring;
    }

}

TEST(RingSetUserRings, aRingOfYourOwnIsAddedEditedSavedAndReadBack) {
    curvy::RingSet set = parsed(twoSlots);
    EXPECT_EQ(set.addRing(ownRing("ring.mine")), "");
    ASSERT_NE(set.find("ring.mine"), nullptr);
    EXPECT_TRUE(set.isUserRing("ring.mine"));
    EXPECT_FALSE(set.isUserRing("ring.a"));
    EXPECT_EQ(set.find("ring.mine")->slots.size(), 3u);   // the trailing gap goes
    EXPECT_TRUE(set.find("ring.mine")->slots[1].isGap());
    EXPECT_EQ(set.setSlot("ring.mine", 1, slot("Two", "T", "a.two")), "");
    EXPECT_EQ(set.setSlot("ring.mine", 2, slot("Twice", "T", "a.x")), "key T is already used by slot 1 (Two)");
    EXPECT_EQ(set.setRing("ring.mine", std::string("Own"), std::string("Back"), std::string("a.hub")), "");
    EXPECT_EQ(set.setContext("tracing", "ring.mine"), "");
    EXPECT_TRUE(set.hasOverrides());
    EXPECT_FALSE(set.isOverridden("ring.mine"));

    curvy::RingSet loaded = parsed(twoSlots);
    loaded.overridesFromText(set.overridesToText());
    EXPECT_TRUE(loaded.problems().empty()) << loaded.problems().front().message;
    const curvy::RadialRing* ring = loaded.find("ring.mine");
    ASSERT_NE(ring, nullptr);
    EXPECT_TRUE(loaded.isUserRing("ring.mine"));
    EXPECT_EQ(ring->title, "Own");
    EXPECT_EQ(ring->caption, "Back");
    EXPECT_EQ(ring->hubCommand, "a.hub");
    ASSERT_EQ(ring->slots.size(), 3u);
    EXPECT_EQ(ring->slots[1].command, "a.two");
    EXPECT_EQ(ring->slots[2].key, "B");
    EXPECT_EQ(loaded.ringFor("tracing"), ring);
}

TEST(RingSetUserRings, addRingRefusesABadIdATakenIdAndBadKeys) {
    curvy::RingSet set = parsed(twoSlots);
    EXPECT_EQ(set.addRing(ownRing("mine")), "a ring's id starts with 'ring.' ('ring.mine')");
    EXPECT_EQ(set.addRing(ownRing("ring.a")), "there is a ring 'ring.a' already");
    curvy::RadialRing twice = ownRing("ring.twice");
    twice.slots[2].key = "O";
    EXPECT_EQ(set.addRing(twice), "key O is used twice");
    curvy::RadialRing bad = ownRing("ring.bad");
    bad.slots[0].key = "ab";
    EXPECT_NE(set.addRing(bad), "");
    curvy::RadialRing many = ownRing("ring.many");
    many.slots.resize(curvy::RingSet::maxSlots + 1);
    EXPECT_NE(set.addRing(many), "");
    EXPECT_EQ(set.addRing(ownRing("ring.mine")), "");
    EXPECT_EQ(set.addRing(ownRing("ring.mine")), "there is a ring 'ring.mine' already");
    EXPECT_EQ(set.rings().size(), 3u);
}

TEST(RingSetUserRings, removingARingClearsWhatOpenedIt) {
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    ASSERT_EQ(set.addRing(ownRing("ring.mine")), "");
    curvy::RadialRing other = ownRing("ring.other");
    other.slots[1] = slot("Mine", "M", "ring.mine");
    ASSERT_EQ(set.addRing(other), "");
    ASSERT_EQ(set.setSlot("ring.a", 0, slot("Mine", "M", "ring.mine")), "");
    ASSERT_EQ(set.setContext("tracing", "ring.mine"), "");

    EXPECT_EQ(set.removeRing("ring.a"), "'ring.a' is a shipped ring: reset it instead");
    EXPECT_EQ(set.removeRing("ring.none"), "there is no ring of yours called 'ring.none'");
    EXPECT_EQ(set.removeRing("ring.mine"), "");
    EXPECT_EQ(set.find("ring.mine"), nullptr);
    EXPECT_EQ(set.ringFor("tracing"), nullptr);
    EXPECT_TRUE(set.find("ring.other")->slots[1].isGap());
    EXPECT_TRUE(set.find("ring.a")->slots[0].isGap());
    EXPECT_TRUE(set.problems().empty()) << set.problems().front().message;
}

TEST(RingSetUserRings, aUserRingWithAShippedIdIsIgnoredAndResetAllRemovesYourRings) {
    curvy::RingSet set = parsed(twoSlots);
    set.overridesFromText(R"({ version: 1, userRings: [ { id: "ring.a", title: "Clash", slots: [ { label: "X", command: "x.x" } ] },
        { id: "ring.mine", title: "Mine", slots: [ { label: "X", command: "x.x" }, null, { label: "Y", command: "y.y" } ] }, { title: "No id" } ] })");
    EXPECT_EQ(set.find("ring.a")->title, "A");
    EXPECT_TRUE(mentions(set.problems(), "id of a shipped one"));
    EXPECT_TRUE(mentions(set.problems(), "your ring file: ring 3 has no ring.* id"));
    ASSERT_NE(set.find("ring.mine"), nullptr);
    EXPECT_EQ(set.find("ring.mine")->slots.size(), 3u);
    EXPECT_TRUE(set.find("ring.mine")->slots[1].isGap());
    set.resetAll();
    EXPECT_EQ(set.find("ring.mine"), nullptr);
    EXPECT_FALSE(set.hasOverrides());
}

TEST(RingSetCoverage, coverageListsUnreachedSharedAndPlannedCommands) {
    TestOwner owner;
    curvy::CommandRegistry registry;
    registry.add(owner.component(), "a.one", "One", "Test", [] {});
    registry.add(owner.component(), "a.two", "Two", "Test", [] {});
    registry.add(owner.component(), "a.keyed", "Keyed", "Test", [] {});
    registry.add(owner.component(), "a.lost", "Lost", "Test", [] {});
    registry.add(owner.component(), "a.hub", "Hub", "Test", [] {});
    registry.add(owner.component(), "ring.a", "Ring a", "Test", [] {});
    registry.add(owner.component(), "a.planned", "Planned", "Test", [] {}).planned = true;
    registry.add(owner.component(), "a.plannedElsewhere", "Planned", "Test", [] {}).planned = true;
    const curvy::RingSet set = parsed(R"(
        { id: "ring.a", hub: "a.hub", slots: [ { label: "One", command: "a.one", options: "a.two" }, { label: "Two", command: "a.two" }, { label: "Later", command: "a.planned" } ] })");
    const curvy::RingSet::Coverage coverage = set.coverage(registry, [](const std::string& id) { return id == "a.keyed"; });
    EXPECT_EQ(coverage.unreached, std::vector<std::string>{"a.lost"});
    ASSERT_EQ(coverage.several.count("a.two"), 1u);
    EXPECT_EQ(coverage.several.at("a.two"), (std::vector<std::string>{"ring.a slot 0 options", "ring.a slot 1"}));
    EXPECT_EQ(coverage.plannedInRings, std::vector<std::string>{"a.planned"});
    EXPECT_EQ(set.uses().at("a.hub"), std::vector<std::string>{"ring.a hub"});
}

TEST(RingSet, toTextWritesTheRingsInUseAsAShippedFile) {
    curvy::RingSet set = shipped();
    ASSERT_EQ(set.setSlot("ring.create", 0, slot("Fit", "", "view.fitPage")), "");
    curvy::RadialRing own;
    own.id = "ring.mine";
    own.slots = {slot("Fit", "", "view.fitPage")};
    ASSERT_EQ(set.addRing(own), "");
    curvy::RingSet reread;
    reread.fromText(set.toText());
    EXPECT_TRUE(reread.problems().empty()) << reread.problems().front().message;
    EXPECT_EQ(reread.rings().size(), shipped().rings().size()) << "your own rings are left out";
    EXPECT_EQ(reread.find("ring.create")->slots[0].command, "view.fitPage");
    EXPECT_EQ(reread.contextRings(), shipped().contextRings());
    const curvy::RingSet original = shipped();
    for (const curvy::RadialRing& ring : original.rings()) {
        const curvy::RadialRing* back = reread.find(ring.id);
        ASSERT_NE(back, nullptr) << ring.id;
        EXPECT_EQ(back->openAtParent, ring.openAtParent) << ring.id;
        EXPECT_EQ(back->bottomSlot, ring.bottomSlot) << ring.id;
        EXPECT_EQ(back->slots.size(), ring.slots.size()) << ring.id;
    }
}

TEST(RingSetFile, differencesListChangedRingsYourRingsAndContextsAndEachCanBeReset) {
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    EXPECT_TRUE(set.differences().empty());
    ASSERT_EQ(set.setSlot("ring.a", 1, slot("Arc", "R", "a.arc")), "");
    ASSERT_EQ(set.setRing("ring.a", std::string("Ay"), std::nullopt, std::nullopt), "");
    ASSERT_EQ(set.addRing(ownRing("ring.mine")), "");
    ASSERT_EQ(set.setContext("page", "ring.b"), "");

    const std::vector<curvy::RingSet::Difference> found = set.differences();
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].kind, curvy::RingSet::Difference::Kind::Ring);
    EXPECT_EQ(found[0].id, "ring.a");
    EXPECT_NE(found[0].summary.find("1 slot, the title"), std::string::npos) << found[0].summary;
    EXPECT_NE(found[0].detail.find("slot 1: Arc (a.arc, key R) instead of Two (a.two, key T)"), std::string::npos) << found[0].detail;
    EXPECT_EQ(found[1].kind, curvy::RingSet::Difference::Kind::UserRing);
    EXPECT_EQ(found[1].id, "ring.mine");
    EXPECT_EQ(found[2].kind, curvy::RingSet::Difference::Kind::Context);
    EXPECT_EQ(found[2].id, "page");
    EXPECT_NE(found[2].summary.find("opens ring.b (shipped: ring.a)"), std::string::npos) << found[2].summary;

    EXPECT_EQ(set.resetDifference(found[2]), "");
    EXPECT_EQ(set.ringFor("page")->id, "ring.a");
    EXPECT_EQ(set.resetDifference(found[1]), "");
    EXPECT_EQ(set.find("ring.mine"), nullptr);
    EXPECT_EQ(set.resetDifference(found[0]), "");
    EXPECT_EQ(set.find("ring.a")->slots[1].command, "a.two");
    EXPECT_TRUE(set.differences().empty());
    EXPECT_FALSE(set.hasOverrides());
}

TEST(RingSetFile, anExportedFileImportsIntoAnotherSetAndReplacesItsChanges) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyTests_ringFileRoundTrip.json5";
    curvy::RingSet set = parsed(twoSlots, R"(page: "ring.a")");
    ASSERT_EQ(set.setSlot("ring.a", 0, slot("Arc", "R", "a.arc")), "");
    ASSERT_EQ(set.addRing(ownRing("ring.mine")), "");
    ASSERT_EQ(set.exportOverrides(file.u8string()), "");

    curvy::RingSet other = parsed(twoSlots, R"(page: "ring.a")");
    ASSERT_EQ(other.setContext("page", "ring.b"), "");
    ASSERT_EQ(other.importOverrides(file.u8string()), "");
    EXPECT_EQ(other.find("ring.a")->slots[0].command, "a.arc");
    EXPECT_TRUE(other.isUserRing("ring.mine"));
    EXPECT_EQ(other.ringFor("page")->id, "ring.a") << "import replaces the changes, it does not merge them";
    EXPECT_EQ(other.overridesToText(), set.overridesToText());

    curvy::RingSet empty = parsed(twoSlots);
    ASSERT_EQ(empty.exportOverrides(file.u8string()), "");
    EXPECT_TRUE(std::filesystem::exists(file)) << "export writes a file even with no changes";
    std::filesystem::remove(file);
}

TEST(RingSetFile, importRefusesAMissingOrBrokenFileAndChangesNothing) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyTests_ringFileBroken.json5";
    curvy::RingSet set = parsed(twoSlots);
    ASSERT_EQ(set.setSlot("ring.a", 0, slot("Arc", "R", "a.arc")), "");
    const std::string before = set.overridesToText();
    EXPECT_NE(set.importOverrides((std::filesystem::temp_directory_path() / "curvyTests_noSuchRingFile.json5").u8string()), "");
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << "[ 1, 2, 3 ]";
    }
    EXPECT_NE(set.importOverrides(file.u8string()), "");
    EXPECT_EQ(set.overridesToText(), before);
    std::filesystem::remove(file);
}
