#include "curvy/document/imagenode.h"
#include "curvy/document/effectnodes.h"
#include "curvy/document/appearancenode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/textnode.h"
#include "curvy/scripting/scriptconsole.h"
#include "curvy/services/nodecatalogue.h"
#include "curvy/services/ringset.h"
#include "pythonconsole.h"

#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

    const char* const kSample = R"({
        categories: [
            { id: "shapes", label: "Shapes", key: "S", color: "#f5a623", nodes: [
                { type: "circle", key: "C" },
                { type: "rect", label: "Box", key: "R" },
                { type: "circle", key: "X" },
                { key: "Q" },
                { type: "star", key: "C" },
            ] },
            { label: "No id", nodes: [] },
            { id: "shapes", nodes: [] },
            { id: "utility", label: "Utility", key: "S", nodes: [ { type: "merge", key: "M" }, { type: "ghost", key: "G" } ] },
            { id: "assets", label: "Assets", key: "K", assets: true, nodes: [] },
        ],
        hidden: ["subnet0", "missingHidden"],
    })";

    bool says(const std::vector<curvy::NodeCatalogue::Problem>& problems, const std::string& where, const std::string& part) {
        return std::any_of(problems.begin(), problems.end(), [&](const curvy::NodeCatalogue::Problem& problem) {
            return problem.where == where && problem.message.find(part) != std::string::npos;
        });
    }

    std::string catalogueFile() {
        return (curvy::executableDirectory() / "Resources" / "nodes.json5").u8string();
    }

}

TEST(NodeCatalogue, readsCategoriesInOrderWithLabelsKeysAndTheHiddenList) {
    curvy::NodeCatalogue catalogue;
    catalogue.fromText(kSample);
    ASSERT_EQ(catalogue.categories().size(), 3u);
    const curvy::NodeCategory& shapes = catalogue.categories()[0];
    EXPECT_EQ(shapes.id, "shapes");
    EXPECT_EQ(shapes.color, "#f5a623");
    ASSERT_EQ(shapes.nodes.size(), 3u) << "the repeated circle and the node with no type are dropped";
    EXPECT_EQ(shapes.nodes[0].label, "circle") << "no label: the type name";
    EXPECT_EQ(shapes.nodes[1].label, "Box");
    EXPECT_EQ(shapes.nodes[2].type, "star");
    EXPECT_EQ(shapes.nodes[2].key, "") << "C is the circle's";
    EXPECT_EQ(catalogue.categories()[1].key, "") << "S is the shapes' key";
    EXPECT_TRUE(catalogue.categories()[2].assets);
    EXPECT_TRUE(catalogue.isHidden("subnet0"));
    EXPECT_EQ(catalogue.labelOf("rect"), "Box");
    EXPECT_EQ(catalogue.labelOf("noise"), "noise");
    EXPECT_EQ(catalogue.categoryOf("merge")->id, "utility");
    EXPECT_EQ(catalogue.categoryOf("noise"), nullptr);
    EXPECT_EQ(catalogue.categoryOf("Hatching", true)->id, "assets");

    const auto& problems = catalogue.problems();
    EXPECT_TRUE(says(problems, "", "category 1 has no id"));
    EXPECT_TRUE(says(problems, "shapes", "is defined twice"));
    EXPECT_TRUE(says(problems, "shapes", "circle is listed twice"));
    EXPECT_TRUE(says(problems, "shapes", "node 3 has no type"));
    EXPECT_TRUE(says(problems, "shapes", "star: key \"C\""));
    EXPECT_TRUE(says(problems, "utility", "key \"S\""));
}

TEST(NodeCatalogue, aCategoryKeepsAtMostTwelveNodes) {
    std::string text = "{ categories: [ { id: \"many\", nodes: [";
    for (int i = 0; i < 14; ++i) {
        text += "{ type: \"t" + std::to_string(i) + "\" },";
    }
    text += "] } ] }";
    curvy::NodeCatalogue catalogue;
    catalogue.fromText(text);
    ASSERT_EQ(catalogue.categories().size(), 1u);
    EXPECT_EQ(catalogue.categories()[0].nodes.size(), std::size_t(curvy::NodeCatalogue::maxPerCategory));
    EXPECT_TRUE(says(catalogue.problems(), "many", "t12 is left out"));
}

TEST(NodeCatalogue, theUsersFileReplacesACategoryByIdAddsNewOnesAndReplacesTheHiddenList) {
    curvy::NodeCatalogue catalogue;
    catalogue.fromText(kSample);
    catalogue.overridesFromText(R"({ categories: [ { id: "utility", label: "Tools", key: "U", nodes: [ { type: "null", key: "N" } ] },
                                                   { id: "mine", label: "Mine", key: "Y", nodes: [ { type: "noise", key: "N" } ] } ],
                                     hidden: ["star"] })");
    ASSERT_EQ(catalogue.categories().size(), 4u);
    EXPECT_EQ(catalogue.categories()[1].label, "Tools");
    ASSERT_EQ(catalogue.categories()[1].nodes.size(), 1u);
    EXPECT_EQ(catalogue.categoryOf("merge"), nullptr) << "the user's Utility has no merge";
    EXPECT_EQ(catalogue.categories()[3].id, "mine");
    EXPECT_TRUE(catalogue.isHidden("star"));
    EXPECT_FALSE(catalogue.isHidden("subnet0"));

    catalogue.overridesFromText("{ categories: [] }");
    EXPECT_TRUE(catalogue.isHidden("subnet0")) << "a user file with no hidden list keeps the default one";
    EXPECT_EQ(catalogue.categories()[1].label, "Utility");
    catalogue.loadOverrides("no such file.json5");
    EXPECT_EQ(catalogue.categories().size(), 3u);
}

TEST(NodeCatalogue, checkReportsUnknownTypesAndListsTheUncataloguedAsOther) {
    curvy::NodeCatalogue catalogue;
    catalogue.fromText(kSample);
    const std::vector<std::string> registered = {"circle", "rect", "star", "merge", "subnet0", "noise", "wave", "Hatching"};
    const std::vector<curvy::NodeCatalogue::Problem> problems = catalogue.check(registered, {"Hatching"});
    EXPECT_TRUE(says(problems, "utility", "ghost is not a registered node type"));
    EXPECT_TRUE(says(problems, "", "hidden type missingHidden"));
    EXPECT_TRUE(says(problems, "", "noise is in no category"));
    EXPECT_EQ(catalogue.uncatalogued(registered, {"Hatching"}), (std::vector<std::string>{"noise", "wave"})) << "assets and hidden types are not Other";
}

TEST(NodeCatalogue, theShippedFileCataloguesOrHidesEveryRegisteredType) {
    curvytest::sharedConsole();   // registers the python node, as the app's console does before the window loads
    const jitnodes::Network first(1);   // the first network registers jitnodes' built-in types; a test run alone may have made none yet
    curvy::registerAppearanceNodes();
    curvy::registerObjectNodes();
    curvy::registerRenderNode();
    curvy::registerArtboardNode();
    curvy::registerCameraNode();
    curvy::registerEffectNodes();
    curvy::registerLightNode();
    curvy::registerTextNodes();
    curvy::registerImageNode();
    curvy::NodeCatalogue catalogue;
    ASSERT_TRUE(catalogue.load(catalogueFile()));
    EXPECT_TRUE(catalogue.problems().empty()) << catalogue.problems().front().where << ": " << catalogue.problems().front().message;
    ASSERT_EQ(catalogue.categories().size(), 12u) << "twelve categories fill the Add node ring";
    const jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
    for (const curvy::NodeCatalogue::Problem& problem : catalogue.check(registry.typeNames(), registry.assetNames())) {
        EXPECT_TRUE(problem.warning) << problem.where << ": " << problem.message;
    }
    for (const std::string& type : catalogue.uncatalogued(registry.typeNames(), registry.assetNames())) {
        ADD_FAILURE() << type << " is registered but in no category and not hidden";
    }
    for (const curvy::NodeCategory& category : catalogue.categories()) {
        for (const curvy::NodeCatalogueEntry& entry : category.nodes) {
            EXPECT_FALSE(registry.description(entry.type).empty()) << entry.type << " has no description for the browser";
            EXPECT_FALSE(entry.key.empty()) << entry.type << " has no key in " << category.id;
        }
        EXPECT_FALSE(category.key.empty()) << category.id;
    }
    EXPECT_TRUE(catalogue.isHidden("curvyObject"));
    EXPECT_EQ(catalogue.labelOf("curvyFill"), "Fill");
}

TEST(NodeCatalogue, theShippedAddNodeRingsFollowTheShippedCatalogue) {
    // GD-15: the Add node rings in Resources/rings.json5 were written from Resources/nodes.json5; this keeps the two in step.
    curvy::NodeCatalogue catalogue;
    ASSERT_TRUE(catalogue.load(catalogueFile()));
    curvy::RingSet rings;
    ASSERT_TRUE(rings.load((curvy::executableDirectory() / "Resources" / "rings.json5").u8string()));
    const curvy::RadialRing* top = rings.find("ring.nodes");
    ASSERT_NE(top, nullptr);
    EXPECT_EQ(top->hubCommand, "graph.browseNodes");
    EXPECT_EQ(rings.ringFor("graphEmpty"), top);
    ASSERT_EQ(top->slots.size(), catalogue.categories().size());
    for (std::size_t c = 0; c < catalogue.categories().size(); ++c) {
        const curvy::NodeCategory& category = catalogue.categories()[c];
        const curvy::RadialSlot& slot = top->slots[c];
        EXPECT_EQ(slot.command, "ring.nodes." + category.id);
        EXPECT_EQ(slot.label, category.label);
        EXPECT_EQ(slot.key, category.key);
        const curvy::RadialRing* ring = rings.find("ring.nodes." + category.id);
        ASSERT_NE(ring, nullptr) << category.id;
        EXPECT_EQ(ring->title, category.label);
        EXPECT_EQ(ring->hubCommand, "ring.nodes") << "a category ring's hub goes back";
        EXPECT_TRUE(ring->openAtParent);
        if (category.assets) {
            EXPECT_EQ(ring->dynamic, "assets");
            EXPECT_TRUE(ring->slots.empty());
            continue;
        }
        ASSERT_EQ(ring->slots.size(), category.nodes.size()) << category.id;
        for (std::size_t n = 0; n < category.nodes.size(); ++n) {
            EXPECT_EQ(ring->slots[n].command, "node.add." + category.nodes[n].type) << category.id;
            EXPECT_EQ(ring->slots[n].label, category.nodes[n].label) << category.id;
            EXPECT_EQ(ring->slots[n].key, category.nodes[n].key) << category.id;
        }
    }
}
