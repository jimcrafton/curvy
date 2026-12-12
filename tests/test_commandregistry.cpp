#include "curvy/services/commandregistry.h"

#include "testowner.h"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

    class CommandRegistryTest : public ::testing::Test {
    protected:
        curvy::CommandRegistry::Entry& add(std::string id, std::string title, std::string category, std::function<void()> handler) {
            return registry.add(owner.component(), std::move(id), std::move(title), std::move(category), std::move(handler));
        }

        TestOwner owner;
        curvy::CommandRegistry registry;
    };

}

TEST_F(CommandRegistryTest, aRegisteredCommandIsFoundAndRuns) {
    int count = 0;
    add("tool.select", "Select", "Tools", [&count] { ++count; });
    EXPECT_TRUE(registry.has("tool.select"));
    ASSERT_NE(registry.find("tool.select"), nullptr);
    EXPECT_EQ(registry.find("tool.select")->title, "Select");
    EXPECT_EQ(registry.find("tool.select")->category, "Tools");
    EXPECT_EQ(registry.find("tool.select")->owner, &owner.component());
    EXPECT_TRUE(registry.run("tool.select"));
    EXPECT_EQ(count, 1);
}

TEST_F(CommandRegistryTest, anUnknownCommandDoesNotExistAndDoesNotRun) {
    EXPECT_FALSE(registry.has("nope"));
    EXPECT_EQ(registry.find("nope"), nullptr);
    EXPECT_FALSE(registry.enabled("nope"));
    EXPECT_FALSE(registry.run("nope"));
}

TEST_F(CommandRegistryTest, aRepeatedIdOrEmptyHandlerIsRefused) {
    add("a", "A", "X", [] {});
    EXPECT_THROW(add("a", "Again", "X", [] {}), std::invalid_argument);
    EXPECT_THROW(add("", "Empty id", "X", [] {}), std::invalid_argument);
    EXPECT_THROW(add("b", "No handler", "X", nullptr), std::invalid_argument);
    EXPECT_EQ(registry.all().size(), 1u);
}

TEST_F(CommandRegistryTest, aDisabledCommandIsKnownButDoesNotRun) {
    bool allowed = false;
    int count = 0;
    add("a", "A", "X", [&count] { ++count; }).enabled = [&allowed] { return allowed; };
    EXPECT_TRUE(registry.has("a"));
    EXPECT_FALSE(registry.enabled("a"));
    EXPECT_FALSE(registry.run("a"));
    EXPECT_EQ(count, 0);
    allowed = true;
    EXPECT_TRUE(registry.run("a"));
    EXPECT_EQ(count, 1);
}

TEST_F(CommandRegistryTest, referencesStayValidAndOrderIsKept) {
    curvy::CommandRegistry::Entry& first = add("a", "A", "X", [] {});
    for (int i = 0; i < 200; ++i) {
        add("c" + std::to_string(i), "C", "X", [] {});
    }
    first.allowedWhileBusy = true;
    EXPECT_TRUE(registry.find("a")->allowedWhileBusy);
    EXPECT_EQ(registry.all().front().id, "a");
    EXPECT_EQ(registry.all().back().id, "c199");
}

TEST_F(CommandRegistryTest, aRemovedCommandIsGoneAndTheOthersAreStillFound) {
    int ran = 0;
    add("a.one", "One", "A", [&ran] { ran += 1; });
    add("a.two", "Two", "A", [&ran] { ran += 10; });
    add("a.three", "Three", "A", [&ran] { ran += 100; });
    EXPECT_TRUE(registry.remove("a.two"));
    EXPECT_FALSE(registry.remove("a.two"));
    EXPECT_FALSE(registry.has("a.two"));
    EXPECT_FALSE(registry.run("a.two"));
    EXPECT_TRUE(registry.run("a.three"));
    EXPECT_TRUE(registry.run("a.one"));
    EXPECT_EQ(101, ran);
    EXPECT_EQ(2u, registry.all().size());
    add("a.two", "Two again", "A", [] {});
    EXPECT_EQ("Two again", registry.find("a.two")->title);
}

TEST_F(CommandRegistryTest, searchMatchesEveryWordInIdTitleOrCategory) {
    add("tool.traceArc", "Trace arc", "Trace tools", [] {});
    add("tool.traceLine", "Trace line", "Trace tools", [] {});
    add("view.fitPage", "Fit page", "View", [] {});
    EXPECT_EQ(registry.search("").size(), 3u);
    EXPECT_EQ(registry.search("trace").size(), 2u);
    EXPECT_EQ(registry.search("TRACE arc").size(), 1u);
    EXPECT_EQ(registry.search("fit view").size(), 1u);
    EXPECT_TRUE(registry.search("zzz").empty());
}

TEST_F(CommandRegistryTest, freeingAnOwnerRemovesItsEntriesAndKeepsTheOthers) {
    TestOwner other;
    auto* feature = other.make<newui::Component>();
    int ran = 0;
    add("a.kept", "Kept", "A", [&ran] { ran += 1; });
    registry.add(*feature, "b.one", "One", "B", [&ran] { ran += 10; });
    registry.add(*feature, "b.two", "Two", "B", [&ran] { ran += 100; });
    add("a.after", "After", "A", [&ran] { ran += 1000; });

    feature->free();

    EXPECT_FALSE(registry.has("b.one"));
    EXPECT_FALSE(registry.has("b.two"));
    EXPECT_EQ(2u, registry.all().size());
    EXPECT_TRUE(registry.run("a.kept"));
    EXPECT_TRUE(registry.run("a.after")) << "the index still finds the entries after the removed ones";
    EXPECT_EQ(1001, ran);
}

TEST_F(CommandRegistryTest, replaceMovesAnEntryToItsNewOwner) {
    TestOwner first;
    TestOwner second;
    registry.add(first.component(), "my.mark", "Mark", "Script", [] {});
    registry.replace(second.component(), "my.mark", "Mark again", "Script", [] {});
    EXPECT_EQ(registry.find("my.mark")->owner, &second.component());
}

TEST_F(CommandRegistryTest, everyAddReplaceAndRemoveIsToldAndAReplacedPlannedCommandIsBuilt) {
    int changes = 0;
    auto connection = registry.onChanged.add([&changes](curvy::CommandRegistry&) {
        ++changes;
        return newui::SyncReturn::Ignored;
    });
    add("tool.rect", "Rectangle", "Tools", [] {}).planned = true;
    EXPECT_EQ(changes, 1);
    TestOwner builder;
    registry.replace(builder.component(), "tool.rect", "Rectangle", "Tools", [] {});
    EXPECT_EQ(changes, 2);
    EXPECT_FALSE(registry.find("tool.rect")->planned);
    EXPECT_TRUE(registry.remove("tool.rect"));
    EXPECT_EQ(changes, 3);
    EXPECT_FALSE(registry.remove("tool.rect"));
    EXPECT_EQ(changes, 3) << "nothing removed, nothing told";

    {
        TestOwner script;
        registry.add(script.component(), "my.mark", "Mark", "Script", [] {});
        EXPECT_EQ(changes, 4);
    }
    EXPECT_EQ(changes, 5) << "the owner went, and its command";
}

TEST(CommandRegistryLifetime, aRegistryThatGoesFirstLeavesItsOwnersAlone) {
    TestOwner owner;
    {
        curvy::CommandRegistry registry;
        registry.add(owner.component(), "a", "A", "X", [] {});
    }
    // The owner is freed at the end of the test: its onFreeing must no longer reach the registry that has gone.
    SUCCEED();
}
