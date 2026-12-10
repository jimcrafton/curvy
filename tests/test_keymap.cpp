#include "curvy/services/keymap.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

    using curvy::KeyMap;

    constexpr std::uint32_t kCtrl = newui::kmCtrl;
    constexpr std::uint32_t kShift = newui::kmShift;
    constexpr std::uint32_t kAlt = newui::kmAlt;

    KeyMap::Key key(std::uint32_t vk, std::uint32_t mask = 0) {
        return KeyMap::Key{vk, mask};
    }

    class KeyMapTest : public ::testing::Test {
    protected:
        KeyMapTest() {
            registry.add(owner.component(), "edit.undo", "Undo", "Edit", [] {}).bindings = {{"global", newui::vkLetterZ, kCtrl}};
            registry.add(owner.component(), "edit.redo", "Redo", "Edit", [] {}).bindings = {{"global", newui::vkLetterY, kCtrl}, {"global", newui::vkLetterZ, kCtrl | kShift}};
            registry.add(owner.component(), "text.undo", "Undo text", "Edit", [] {}).bindings = {{"textInput", newui::vkLetterZ, kCtrl}};
            registry.add(owner.component(), "edit.selectAll", "Select all", "Select", [] {}).bindings = {{"canvas", newui::vkLetterA, kCtrl}};
            registry.add(owner.component(), "view.fitPage", "Fit page", "View", [] {});
            map.setDefaults(registry);
            tree.setParent(newui::ActionContext("canvas"), newui::ActionContext::global());
            tree.setParent(newui::ActionContext("textInput"), newui::ActionContext::global());
        }
        TestOwner owner;
        curvy::CommandRegistry registry;
        KeyMap map;
        newui::ActionContextTree tree;
    };

}

TEST(KeyMapKeys, contextsListsEveryContextOutermostFirst) {
    const std::vector<std::string> expected = {"global", "canvas", "trace", "graph", "textInput", "ring"};
    EXPECT_EQ(KeyMap::contexts(), expected);
}

TEST(KeyMapKeys, parseAcceptsModifiersInAnyOrderAndCase) {
    KeyMap::Key parsed;
    ASSERT_TRUE(KeyMap::parseKey("ctrl+SHIFT+z", parsed));
    EXPECT_EQ(parsed, key(newui::vkLetterZ, kCtrl | kShift));
    ASSERT_TRUE(KeyMap::parseKey("Shift+Alt+Ctrl+F5", parsed));
    EXPECT_EQ(parsed, key(newui::vkF1 + 4, kCtrl | kAlt | kShift));
    ASSERT_TRUE(KeyMap::parseKey("Tab", parsed));
    EXPECT_EQ(parsed, key(newui::vkTab));
    ASSERT_TRUE(KeyMap::parseKey("Ctrl+[", parsed));
    EXPECT_EQ(parsed, key(newui::vkOpenBracket, kCtrl));
    ASSERT_TRUE(KeyMap::parseKey("7", parsed));
    EXPECT_EQ(parsed, key(newui::vkNumber7));
}

TEST(KeyMapKeys, parseRejectsReservedUnknownAndModifierOnlyKeys) {
    KeyMap::Key parsed;
    EXPECT_FALSE(KeyMap::parseKey("Esc", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+Space", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+", parsed));
    EXPECT_FALSE(KeyMap::parseKey("", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Hyper+K", parsed));
    EXPECT_FALSE(KeyMap::parseKey("F13", parsed));
    EXPECT_FALSE(KeyMap::parseKey("F0", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+KK", parsed));
}

TEST(KeyMapKeys, formatIsCanonicalAndRoundTrips) {
    EXPECT_EQ(KeyMap::formatKey(key(newui::vkLetterZ, kShift | kCtrl)), "Ctrl+Shift+Z");
    EXPECT_EQ(KeyMap::formatKey(key(newui::vkF1 + 11, kAlt)), "Alt+F12");
    EXPECT_EQ(KeyMap::formatKey(key(newui::vkPgDown)), "PgDn");
    EXPECT_EQ(KeyMap::formatKey(key(newui::vkUndefined)), "");
    for (std::uint32_t vk : {std::uint32_t(newui::vkLetterQ), std::uint32_t(newui::vkNumber0), std::uint32_t(newui::vkBackSlash), std::uint32_t(newui::vkReturn), std::uint32_t(newui::vkUpArrow)}) {
        KeyMap::Key parsed;
        ASSERT_TRUE(KeyMap::parseKey(KeyMap::formatKey(key(vk, kCtrl)), parsed)) << vk;
        EXPECT_EQ(parsed, key(vk, kCtrl));
    }
}

TEST(KeyMapKeys, aKeySequenceIsTwoKeysAndRoundTrips) {
    KeyMap::Key parsed;
    ASSERT_TRUE(KeyMap::parseKey("ctrl+k,  shift+C", parsed));
    EXPECT_TRUE(parsed.isSequence());
    EXPECT_EQ(parsed, (KeyMap::Key{newui::vkLetterK, kCtrl, newui::vkLetterC, kShift}));
    EXPECT_EQ(KeyMap::formatKey(parsed), "Ctrl+K, Shift+C");
    ASSERT_TRUE(KeyMap::parseKey("Ctrl+K, Q", parsed));
    EXPECT_EQ(parsed, (KeyMap::Key{newui::vkLetterK, kCtrl, newui::vkLetterQ, 0}));
    EXPECT_FALSE(key(newui::vkLetterK, kCtrl) == parsed) << "a key sequence is not its first key";
}

TEST(KeyMapKeys, theCommaKeyIsNotAKeySequenceSeparator) {
    KeyMap::Key parsed;
    ASSERT_TRUE(KeyMap::parseKey("Ctrl+,", parsed));
    EXPECT_EQ(parsed, key(newui::vkComma, kCtrl));
    ASSERT_TRUE(KeyMap::parseKey("Ctrl+,, Ctrl+K", parsed));
    EXPECT_EQ(parsed, (KeyMap::Key{newui::vkComma, kCtrl, newui::vkLetterK, kCtrl}));
    ASSERT_TRUE(KeyMap::parseKey("Ctrl+K, ,", parsed));
    EXPECT_EQ(parsed, (KeyMap::Key{newui::vkLetterK, kCtrl, newui::vkComma, 0}));
    EXPECT_EQ(KeyMap::formatKey(parsed), "Ctrl+K, ,");
}

TEST(KeyMapKeys, aKeySequenceNeedsTwoUsableKeys) {
    KeyMap::Key parsed;
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+K, Esc", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+K, Space", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+K, Ctrl", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+K, ", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Ctrl+K, Ctrl+C, Q", parsed));
    EXPECT_FALSE(KeyMap::parseKey("Esc, Ctrl+K", parsed));
    EXPECT_TRUE(KeyMap::isReserved(KeyMap::Key{newui::vkLetterK, kCtrl, newui::vkEscape, 0}));
}

TEST(KeyMapKeys, onlyTheFirstKeyOfAKeySequenceNeedsCtrlOrAltInGlobal) {
    EXPECT_TRUE(KeyMap::allowedIn("global", KeyMap::Key{newui::vkLetterK, kCtrl, newui::vkLetterC, 0}));
    EXPECT_FALSE(KeyMap::allowedIn("global", KeyMap::Key{newui::vkLetterK, 0, newui::vkLetterC, kCtrl}));
    EXPECT_TRUE(KeyMap::allowedIn("canvas", KeyMap::Key{newui::vkLetterK, 0, newui::vkLetterC, 0}));
}

TEST_F(KeyMapTest, aKeySequenceIsBoundAppliedSavedAndLoadedLikeAKey) {
    const KeyMap::Key sequence{newui::vkLetterK, kCtrl, newui::vkLetterC, kCtrl};
    ASSERT_TRUE(map.setKeys("view.fitPage", "global", {sequence}));
    newui::Action action;
    map.applyTo(action, "view.fitPage");
    ASSERT_EQ(action.bindings().size(), 1u);
    EXPECT_TRUE(action.bindings()[0].isSequence());
    EXPECT_EQ(static_cast<std::uint32_t>(action.bindings()[0].secondKey), newui::vkLetterC);
    EXPECT_EQ(action.bindings()[0].secondMask, kCtrl);

    KeyMap loaded;
    loaded.setDefaults(registry);
    loaded.fromText(map.toText());
    EXPECT_EQ(loaded.keysFor("view.fitPage", "global"), std::vector<KeyMap::Key>{sequence});
}

TEST_F(KeyMapTest, aKeySequenceClashesWithItsFirstKeyAndWithTheSameSequence) {
    ASSERT_TRUE(map.setKeys("view.fitPage", "global", {KeyMap::Key{newui::vkLetterZ, kCtrl, newui::vkLetterC, 0}}));
    bool prefix = false;
    for (const auto& conflict : map.conflicts(tree)) {
        prefix = prefix || (conflict.first.command == "edit.undo" && conflict.second.command == "view.fitPage");
    }
    EXPECT_TRUE(prefix) << "Ctrl+Z alone wins, so the key sequence could never start";

    ASSERT_TRUE(map.setKeys("edit.undo", "global", {KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterC, 0}}));
    ASSERT_TRUE(map.setKeys("view.fitPage", "global", {KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterC, 0}}));
    EXPECT_TRUE(KeyMap::clashes(KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterC, 0}, KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterC, 0}));
    EXPECT_FALSE(KeyMap::clashes(KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterC, 0}, KeyMap::Key{newui::vkLetterY, kCtrl, newui::vkLetterV, 0}))
        << "two key sequences that share only the first key can coexist";
}

TEST_F(KeyMapTest, removingACommandKeepsWhatTheUserSetForItAside) {
    ASSERT_TRUE(map.setKeys("view.fitPage", "canvas", {key(newui::vkNumber0, kCtrl)}));
    map.removeDefaults("view.fitPage");
    EXPECT_TRUE(map.bindingsFor("view.fitPage").empty());
    EXPECT_NE(std::string::npos, map.toText().find("view.fitPage")) << "saving must not lose the user's key";
    map.addDefaults(*registry.find("view.fitPage"));
    EXPECT_EQ(map.keysFor("view.fitPage", "canvas"), std::vector<KeyMap::Key>{key(newui::vkNumber0, kCtrl)});
}

TEST_F(KeyMapTest, defaultsComeFromTheRegistry) {
    EXPECT_EQ(map.bindings().size(), 5u);
    EXPECT_EQ(map.keysFor("edit.redo", "global").size(), 2u);
    EXPECT_TRUE(map.keysFor("view.fitPage", "canvas").empty());
    EXPECT_FALSE(map.isOverridden("edit.redo"));
}

TEST_F(KeyMapTest, anOverrideReplacesTheDefaultsOfThatCommandAndContextOnly) {
    ASSERT_TRUE(map.setKeys("edit.redo", "global", {key(newui::vkLetterR, kCtrl)}));
    EXPECT_EQ(map.keysFor("edit.redo", "global"), std::vector<KeyMap::Key>{key(newui::vkLetterR, kCtrl)});
    EXPECT_EQ(map.keysFor("edit.undo", "global").size(), 1u);
    EXPECT_TRUE(map.isOverridden("edit.redo"));
    map.reset("edit.redo");
    EXPECT_EQ(map.keysFor("edit.redo", "global").size(), 2u);
}

TEST_F(KeyMapTest, anEmptyListUnbindsAndSettingTheDefaultsAgainDropsTheOverride) {
    ASSERT_TRUE(map.setKeys("edit.undo", "global", {}));
    EXPECT_TRUE(map.keysFor("edit.undo", "global").empty());
    EXPECT_TRUE(map.isOverridden("edit.undo"));
    ASSERT_TRUE(map.setKeys("edit.undo", "global", {key(newui::vkLetterZ, kCtrl)}));
    EXPECT_FALSE(map.isOverridden("edit.undo"));
}

TEST_F(KeyMapTest, aCommandWithNoDefaultCanGetAKey) {
    ASSERT_TRUE(map.setKeys("view.fitPage", "canvas", {key(newui::vkNumber0, kCtrl)}));
    EXPECT_EQ(map.bindingsFor("view.fitPage").size(), 1u);
}

TEST_F(KeyMapTest, setKeysRefusesReservedUnnamedAndUnknown) {
    EXPECT_FALSE(map.setKeys("edit.undo", "global", {key(newui::vkEscape)}));
    EXPECT_FALSE(map.setKeys("edit.undo", "global", {key(newui::vkSpaceBar, kCtrl)}));
    EXPECT_FALSE(map.setKeys("edit.undo", "global", {key(newui::vkCapsLock)}));
    EXPECT_FALSE(map.setKeys("no.such", "global", {key(newui::vkLetterK)}));
    EXPECT_FALSE(map.setKeys("edit.undo", "", {key(newui::vkLetterK)}));
    EXPECT_FALSE(map.isOverridden("edit.undo"));
}

TEST_F(KeyMapTest, conflictsAreSameKeysInContextsThatCanBeActiveTogether) {
    auto conflicts = map.conflicts(tree);
    ASSERT_EQ(conflicts.size(), 1u) << "Ctrl+Z in textInput over global";
    EXPECT_TRUE(conflicts[0].shadows);

    ASSERT_TRUE(map.setKeys("edit.selectAll", "canvas", {key(newui::vkLetterZ, kCtrl)}));
    conflicts = map.conflicts(tree);
    ASSERT_EQ(conflicts.size(), 2u);   // also against Ctrl+Z in global: canvas is under global
    EXPECT_EQ(conflicts[1].first.command, "edit.undo");
    EXPECT_EQ(conflicts[1].second.command, "edit.selectAll");

    ASSERT_TRUE(map.setKeys("text.undo", "global", {key(newui::vkLetterZ, kCtrl)}));
    ASSERT_TRUE(map.setKeys("text.undo", "textInput", {}));
    bool real = false;
    for (const auto& conflict : map.conflicts(tree)) {
        real = real || (!conflict.shadows && conflict.first.command == "edit.undo" && conflict.second.command == "text.undo");
    }
    EXPECT_TRUE(real) << "same key, same context";
}

TEST_F(KeyMapTest, applyToGivesAnActionTheEffectiveBindings) {
    newui::Action action;
    map.applyTo(action, "edit.redo");
    EXPECT_EQ(action.bindings().size(), 2u);
    ASSERT_TRUE(map.setKeys("edit.redo", "global", {}));
    map.applyTo(action, "edit.redo");
    EXPECT_TRUE(action.bindings().empty());
}

TEST_F(KeyMapTest, onlyTheOverridesAreSavedAndLoadedBack) {
    EXPECT_EQ(map.toText().find("edit.undo"), std::string::npos) << "defaults are not saved";
    ASSERT_TRUE(map.setKeys("edit.redo", "global", {key(newui::vkLetterR, kCtrl | kShift)}));
    ASSERT_TRUE(map.setKeys("edit.undo", "global", {}));
    const std::string text = map.toText();

    KeyMap loaded;
    loaded.setDefaults(registry);
    loaded.fromText(text);
    EXPECT_EQ(loaded.keysFor("edit.redo", "global"), std::vector<KeyMap::Key>{key(newui::vkLetterR, kCtrl | kShift)});
    EXPECT_TRUE(loaded.keysFor("edit.undo", "global").empty());
    EXPECT_EQ(loaded.keysFor("edit.selectAll", "canvas").size(), 1u);
}

TEST_F(KeyMapTest, aHandEditedFileLoadsWhatItCanAndSkipsTheRest) {
    map.fromText(R"({
        bindings: [
            { command: "edit.undo", context: "global", keys: ["Ctrl+U"] },
            { command: "edit.undo", context: "canvas", keys: ["Esc"] },
            { command: "edit.undo", context: "graph", keys: "Ctrl+G" },
            { command: "no.such", context: "global", keys: ["Ctrl+K"] },
            { command: "edit.redo", context: "global", keys: ["Ctrl+Nope"] },
            { command: "edit.selectAll", context: "canvas" },
            7,
            { command: "view.fitPage", context: "canvas", keys: ["Ctrl+0"], },
        ],
        future: [1, 2],
    })");
    EXPECT_EQ(map.keysFor("edit.undo", "global"), std::vector<KeyMap::Key>{key(newui::vkLetterU, kCtrl)});
    EXPECT_TRUE(map.keysFor("edit.undo", "canvas").empty());
    EXPECT_TRUE(map.keysFor("edit.undo", "graph").empty());
    EXPECT_EQ(map.keysFor("edit.redo", "global").size(), 2u);
    EXPECT_EQ(map.keysFor("edit.selectAll", "canvas").size(), 1u);
    EXPECT_EQ(map.keysFor("view.fitPage", "canvas"), std::vector<KeyMap::Key>{key(newui::vkNumber0, kCtrl)});

    map.fromText("this is not json5 {{{");
    EXPECT_FALSE(map.isOverridden("edit.undo")) << "a broken file leaves the defaults";
}

TEST_F(KeyMapTest, saveAndLoadGoThroughAFile) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "curvyKeyMapTest";
    std::filesystem::remove_all(folder);
    const std::string file = (folder / "keymap.json5").u8string();
    ASSERT_TRUE(map.setKeys("edit.undo", "global", {key(newui::vkLetterU, kCtrl)}));
    ASSERT_TRUE(map.save(file));

    KeyMap loaded;
    loaded.setDefaults(registry);
    loaded.load(file);
    EXPECT_EQ(loaded.keysFor("edit.undo", "global"), std::vector<KeyMap::Key>{key(newui::vkLetterU, kCtrl)});
    loaded.load((folder / "missing.json5").u8string());
    std::filesystem::remove_all(folder);
}

TEST_F(KeyMapTest, anOverrideForACommandTheRegistryLostIsDropped) {
    ASSERT_TRUE(map.setKeys("edit.undo", "global", {key(newui::vkLetterU, kCtrl)}));
    curvy::CommandRegistry smaller;
    smaller.add(owner.component(), "edit.redo", "Redo", "Edit", [] {});
    map.setDefaults(smaller);
    EXPECT_FALSE(map.isOverridden("edit.undo"));
}

TEST(KeyMapKeys, bareKeysAreOnlyAllowedWhereTheyDoNotFireWhileTyping) {
    EXPECT_FALSE(KeyMap::allowedIn("global", key(newui::vkLetterQ)));
    EXPECT_FALSE(KeyMap::allowedIn("textInput", key(newui::vkLetterQ, kShift)));
    EXPECT_FALSE(KeyMap::allowedIn("global", key(newui::vkDelete)));
    EXPECT_TRUE(KeyMap::allowedIn("global", key(newui::vkLetterQ, kCtrl)));
    EXPECT_TRUE(KeyMap::allowedIn("global", key(newui::vkLetterQ, kAlt)));
    EXPECT_TRUE(KeyMap::allowedIn("global", key(newui::vkF5)));
    EXPECT_TRUE(KeyMap::allowedIn("canvas", key(newui::vkLetterQ)));
    EXPECT_TRUE(KeyMap::allowedIn("graph", key(newui::vkTab)));
}

TEST_F(KeyMapTest, setKeysRefusesABareKeyInTheGlobalContext) {
    EXPECT_FALSE(map.setKeys("view.fitPage", "global", {key(newui::vkLetterQ)}));
    EXPECT_TRUE(map.setKeys("view.fitPage", "canvas", {key(newui::vkLetterQ)}));
}

TEST_F(KeyMapTest, anOverrideForACommandNotRegisteredYetWaitsAndIsKeptWhenSaved) {
    map.fromText("{ bindings: [ { command: \"my.mark\", context: \"canvas\", keys: [\"Ctrl+K\"] } ] }");
    EXPECT_TRUE(map.bindingsFor("my.mark").empty());
    EXPECT_NE(std::string::npos, map.toText().find("my.mark")) << "saving must not drop it";
    map.setDefaults(registry);
    EXPECT_NE(std::string::npos, map.toText().find("my.mark")) << "nor must setDefaults";

    curvy::CommandRegistry::Entry& entry = registry.add(owner.component(), "my.mark", "Mark", "Script", [] {});
    entry.bindings = {{"canvas", newui::vkLetterM, 0}};
    map.addDefaults(entry);
    ASSERT_EQ(1u, map.keysFor("my.mark", "canvas").size());
    EXPECT_EQ(key(newui::vkLetterK, kCtrl), map.keysFor("my.mark", "canvas")[0]) << "the user's key wins over the script's default";
    EXPECT_TRUE(map.isOverridden("my.mark"));

    map.reset("my.mark");
    EXPECT_EQ(key(newui::vkLetterM), map.keysFor("my.mark", "canvas")[0]);
}

TEST_F(KeyMapTest, registeringACommandAgainReplacesItsDefaultKeys) {
    curvy::CommandRegistry::Entry& entry = registry.add(owner.component(), "my.mark", "Mark", "Script", [] {});
    entry.bindings = {{"canvas", newui::vkLetterM, 0}};
    map.addDefaults(entry);
    entry.bindings = {{"canvas", newui::vkLetterN, 0}};
    map.addDefaults(entry);
    ASSERT_EQ(1u, map.keysFor("my.mark", "canvas").size());
    EXPECT_EQ(key(newui::vkLetterN), map.keysFor("my.mark", "canvas")[0]);
}
