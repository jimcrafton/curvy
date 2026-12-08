#include "curvy/services/commandregistry.h"

#include <gtest/gtest.h>

#include <stdexcept>

TEST(CommandRegistryTest, aRegisteredCommandIsFoundAndRuns) {
    curvy::CommandRegistry registry;
    int count = 0;
    registry.add("tool.select", "Select", "Tools", [&count] { ++count; });
    EXPECT_TRUE(registry.has("tool.select"));
    ASSERT_NE(registry.find("tool.select"), nullptr);
    EXPECT_EQ(registry.find("tool.select")->title, "Select");
    EXPECT_EQ(registry.find("tool.select")->category, "Tools");
    EXPECT_TRUE(registry.run("tool.select"));
    EXPECT_EQ(count, 1);
}

TEST(CommandRegistryTest, anUnknownCommandDoesNotExistAndDoesNotRun) {
    curvy::CommandRegistry registry;
    EXPECT_FALSE(registry.has("nope"));
    EXPECT_EQ(registry.find("nope"), nullptr);
    EXPECT_FALSE(registry.enabled("nope"));
    EXPECT_FALSE(registry.run("nope"));
}

TEST(CommandRegistryTest, aRepeatedIdOrEmptyHandlerIsRefused) {
    curvy::CommandRegistry registry;
    registry.add("a", "A", "X", [] {});
    EXPECT_THROW(registry.add("a", "Again", "X", [] {}), std::invalid_argument);
    EXPECT_THROW(registry.add("", "Empty id", "X", [] {}), std::invalid_argument);
    EXPECT_THROW(registry.add("b", "No handler", "X", nullptr), std::invalid_argument);
    EXPECT_EQ(registry.all().size(), 1u);
}

TEST(CommandRegistryTest, aDisabledCommandIsKnownButDoesNotRun) {
    curvy::CommandRegistry registry;
    bool allowed = false;
    int count = 0;
    registry.add("a", "A", "X", [&count] { ++count; }).enabled = [&allowed] { return allowed; };
    EXPECT_TRUE(registry.has("a"));
    EXPECT_FALSE(registry.enabled("a"));
    EXPECT_FALSE(registry.run("a"));
    EXPECT_EQ(count, 0);
    allowed = true;
    EXPECT_TRUE(registry.run("a"));
    EXPECT_EQ(count, 1);
}

TEST(CommandRegistryTest, referencesStayValidAndOrderIsKept) {
    curvy::CommandRegistry registry;
    curvy::CommandRegistry::Entry& first = registry.add("a", "A", "X", [] {});
    for (int i = 0; i < 200; ++i) {
        registry.add("c" + std::to_string(i), "C", "X", [] {});
    }
    first.allowedWhileBusy = true;
    EXPECT_TRUE(registry.find("a")->allowedWhileBusy);
    EXPECT_EQ(registry.all().front().id, "a");
    EXPECT_EQ(registry.all().back().id, "c199");
}

TEST(CommandRegistryTest, aRemovedCommandIsGoneAndTheOthersAreStillFound) {
    curvy::CommandRegistry registry;
    int ran = 0;
    registry.add("a.one", "One", "A", [&ran] { ran += 1; });
    registry.add("a.two", "Two", "A", [&ran] { ran += 10; });
    registry.add("a.three", "Three", "A", [&ran] { ran += 100; });
    EXPECT_TRUE(registry.remove("a.two"));
    EXPECT_FALSE(registry.remove("a.two"));
    EXPECT_FALSE(registry.has("a.two"));
    EXPECT_FALSE(registry.run("a.two"));
    EXPECT_TRUE(registry.run("a.three"));
    EXPECT_TRUE(registry.run("a.one"));
    EXPECT_EQ(101, ran);
    EXPECT_EQ(2u, registry.all().size());
    registry.add("a.two", "Two again", "A", [] {});
    EXPECT_EQ("Two again", registry.find("a.two")->title);
}

TEST(CommandRegistryTest, searchMatchesEveryWordInIdTitleOrCategory) {
    curvy::CommandRegistry registry;
    registry.add("tool.traceArc", "Trace arc", "Trace tools", [] {});
    registry.add("tool.traceLine", "Trace line", "Trace tools", [] {});
    registry.add("view.fitPage", "Fit page", "View", [] {});
    EXPECT_EQ(registry.search("").size(), 3u);
    EXPECT_EQ(registry.search("trace").size(), 2u);
    EXPECT_EQ(registry.search("TRACE arc").size(), 1u);
    EXPECT_EQ(registry.search("fit view").size(), 1u);
    EXPECT_TRUE(registry.search("zzz").empty());
}
