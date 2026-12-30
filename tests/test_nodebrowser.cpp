#include "curvy/services/nodecatalogue.h"
#include "curvy/services/nodesearch.h"
#include "curvy/services/settings.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/graph/nodebrowsercard.h"
#include "curvy/ui/graph/nodeicons.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>
#include <newui/controls.h>
#include <newui/keyboard_constants.h>
#include <newui/rootview.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    const char* const kCatalogue = R"({
        categories: [
            { id: "shapes", label: "Shapes", key: "S", color: "#f5a623", icon: "star", nodes: [
                { type: "circle", key: "C" }, { type: "rect", label: "Box", key: "R" }, { type: "star", key: "T" } ] },
            { id: "utility", label: "Utility", key: "U", color: "#90a4ae", nodes: [ { type: "merge", key: "M" }, { type: "ghost", key: "G" } ] },
            { id: "assets", label: "Assets", key: "K", assets: true, nodes: [] },
        ],
        hidden: ["subnet0"],
    })";

    curvy::NodeCatalogue sampleCatalogue() {
        curvy::NodeCatalogue catalogue;
        catalogue.fromText(kCatalogue);
        return catalogue;
    }

    std::vector<std::string> typesOf(const std::vector<curvy::NodeBrowserEntry>& entries, const std::vector<curvy::NodeBrowserMatch>& matches) {
        std::vector<std::string> types;
        for (const curvy::NodeBrowserMatch& match : matches) {
            types.push_back(entries[match.entry].type);
        }
        return types;
    }

    // GD-16: the node browser, on the graph of a window.
    class NodeBrowserTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Browse", 400.0f, 300.0f);
            frame_.rootView().updateLayout();
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::GraphView& view() { return window().graph(); }
        curvy::GraphController& graph() { return window().graphController(); }
        curvy::NodeBrowserCard& card() { return graph().nodeBrowser(); }
        curvy::RingsController& rings() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::RingsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no RingsController");
        }
        std::uint32_t showEmptyLayer() {
            const curvy::NodeRef layer = document().addLayer("Browse");
            graph().show(true);
            frame_.rootView().updateLayout();
            EXPECT_TRUE(view().enter(layer));
            return view().scope();
        }
        std::size_t countOfType(std::uint32_t scope, const std::string& type) {
            std::size_t count = 0;
            const jitnodes::Network& network = document().networkOf(scope);
            for (const jitnodes::NodeId id : network.nodeIds()) {
                if (network.node(id).typeName() == type) {
                    ++count;
                }
            }
            return count;
        }
        bool key(std::uint32_t vk, std::uint32_t mask = 0) { return card().handleKey(vk, mask); }
    };

}

TEST(NodeSearch, entriesFollowTheCatalogueThenAssetsSortedThenTheUncataloguedAsOther) {
    const std::vector<std::string> registered = {"circle", "rect", "star", "merge", "noise", "subnet0", "zAsset", "aAsset"};
    const std::vector<curvy::NodeBrowserEntry> entries = curvy::nodeBrowserEntries(sampleCatalogue(), registered, {"zAsset", "aAsset"});
    std::vector<std::string> types;
    for (const curvy::NodeBrowserEntry& entry : entries) {
        types.push_back(entry.type);
    }
    EXPECT_EQ(types, (std::vector<std::string>{"circle", "rect", "star", "merge", "aAsset", "zAsset", "noise"}))
        << "ghost is not registered and subnet0 is hidden";
    EXPECT_EQ(entries[1].label, "Box");
    EXPECT_EQ(entries[0].color, "#f5a623");
    EXPECT_TRUE(entries[4].asset);
    EXPECT_EQ(entries[4].category, "assets");
    EXPECT_EQ(entries[6].category, curvy::otherCategoryId);
    EXPECT_EQ(entries[6].categoryLabel, "Other");
    EXPECT_EQ(curvy::countInCategory(entries, "shapes"), 3u);
    EXPECT_EQ(curvy::countInCategory(entries, ""), entries.size());
}

TEST(NodeSearch, labelsThatStartWithTheTextComeFirstThenContainItThenTheRestIgnoringCase) {
    const std::vector<std::string> registered = {"circle", "rect", "star", "merge", "noise"};
    const std::vector<curvy::NodeBrowserEntry> entries = curvy::nodeBrowserEntries(sampleCatalogue(), registered, {});
    EXPECT_EQ(typesOf(entries, curvy::searchNodes(entries, " BO ", "")), (std::vector<std::string>{"rect"})) << "Box, by its label";
    EXPECT_EQ(typesOf(entries, curvy::searchNodes(entries, "rec", "")), (std::vector<std::string>{"rect"})) << "and by its type";
    const std::vector<curvy::NodeBrowserMatch> r = curvy::searchNodes(entries, "r", "");
    ASSERT_FALSE(r.empty());
    EXPECT_EQ(entries[r.front().entry].type, "rect") << "rect starts with r; circle, star and merge only contain it";
    EXPECT_EQ(r.front().rank, 0);
    const auto circle = std::find_if(r.begin(), r.end(), [&entries](const curvy::NodeBrowserMatch& m) { return entries[m.entry].type == "circle"; });
    ASSERT_NE(circle, r.end());
    EXPECT_EQ(circle->rank, 1);
    EXPECT_EQ(circle->labelAt, 2u);
    const std::vector<curvy::NodeBrowserMatch> byCategory = curvy::searchNodes(entries, "utili", "");
    ASSERT_EQ(typesOf(entries, byCategory), (std::vector<std::string>{"merge"})) << "by its category's label";
    EXPECT_EQ(byCategory.front().rank, 2);
    EXPECT_EQ(typesOf(entries, curvy::searchNodes(entries, "", "shapes")), (std::vector<std::string>{"circle", "rect", "star"}));
    EXPECT_EQ(typesOf(entries, curvy::searchNodes(entries, "s", "")).front(), "star") << "of the labels that start with s, the shortest";
    EXPECT_TRUE(curvy::searchNodes(entries, "r", "utility").size() == 1u) << "merge only, in its category";
    EXPECT_TRUE(curvy::searchNodes(entries, "qqq", "").empty());
}

TEST(NodeSearch, favouritesListInTheOrderStarredUntilTextRanksThem) {
    const std::vector<std::string> registered = {"circle", "rect", "star", "merge", "noise"};
    const std::vector<curvy::NodeBrowserEntry> entries = curvy::nodeBrowserEntries(sampleCatalogue(), registered, {});
    const std::vector<std::string> starred = {"star", "noise", "rect", "goneType"};
    EXPECT_EQ(typesOf(entries, curvy::searchFavourites(entries, "", starred)), (std::vector<std::string>{"star", "noise", "rect"}))
        << "a starred type nobody registers is left out";
    EXPECT_EQ(typesOf(entries, curvy::searchFavourites(entries, "r", starred)), (std::vector<std::string>{"rect", "star", "noise"}))
        << "starts with r, contains it, has it in the description; circle has it but is not starred";
    EXPECT_TRUE(curvy::searchFavourites(entries, "", {}).empty());
}

TEST(NodeCatalogue, aCategoryCarriesItsIconName) {
    const curvy::NodeCatalogue catalogue = sampleCatalogue();
    ASSERT_NE(catalogue.findCategory("shapes"), nullptr);
    EXPECT_EQ(catalogue.findCategory("shapes")->icon, "star");
    EXPECT_EQ(catalogue.findCategory("utility")->icon, "");
}

TEST_F(NodeBrowserTest, anIconComesFromTheTypeThenTheCategoryThenTheFallbackAndSvgTextIsKept) {
    EXPECT_EQ(curvy::nodeIconSource("scatter", "star").source, "icons/nodes/scatter.svg");
    EXPECT_FALSE(curvy::nodeIconSource("scatter", "star").svgText);
    EXPECT_EQ(curvy::nodeIconSource("noSuchType", "star").source, "icons/nodes/star.svg");
    EXPECT_EQ(curvy::nodeIconSource("noSuchType", "noSuchIcon").source, "icons/nodes/node.svg");
    jitnodes::NodeRegistry& registry = jitnodes::NodeRegistry::instance();
    const jitnodes::NodeTypeInfo kept = registry.info("circle");
    jitnodes::NodeTypeInfo drawn = kept;
    drawn.icon = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><circle cx='12' cy='12' r='8' fill='#fff'/></svg>";
    registry.setInfo("circle", drawn);
    const curvy::NodeIconSource source = curvy::nodeIconSource("circle", "star");
    registry.setInfo("circle", kept);
    EXPECT_TRUE(source.svgText);
    EXPECT_EQ(source.source, drawn.icon);
    EXPECT_NE(curvy::nodeIconImage(source, 24, 0xff0000), nullptr) << "drawn from the text";
}

TEST_F(NodeBrowserTest, browseNodesOpensOnTheGraphWithTheTextAndShowsTheDetailOfTheFirstMatch) {
    ASSERT_FALSE(card().isOpen());
    graph().browseNodes("sca", std::string(), {}, {}, false);
    EXPECT_TRUE(window().graphShown());
    EXPECT_TRUE(card().isOpen());
    EXPECT_EQ(card().search(), "sca");
    EXPECT_EQ(card().pickedType(), "scatter") << "Scatter and Scatter along stroke both start with it: the shorter label first";
    const std::vector<std::string> shown = card().shownTypes();
    EXPECT_NE(std::find(shown.begin(), shown.end(), "strokeScatter"), shown.end());
    EXPECT_EQ(card().detailText("nodeBrowserDetailName"), "Scatter") << "the catalogue's label";
    EXPECT_EQ(card().detailText("nodeBrowserMetaCategory"), "Generate");
    EXPECT_EQ(card().detailText("nodeBrowserMetaAuthor"), "jitnodes");
    EXPECT_FALSE(card().detailText("nodeBrowserDetailAbout").empty());
    EXPECT_NE(card().detailText("nodeBrowserDetailPorts").find("Output"), std::string::npos);
}

TEST_F(NodeBrowserTest, aWheelNotchScrollsThreeRows) {
    graph().browseNodes(std::string(), std::string(), {}, {}, false);
    curvy::NodeResultsView& results = card().results();
    ASSERT_FLOAT_EQ(results.scroll(), 0.0f);
    results.onMouseWheel(results, newui::Point(20.0f, 20.0f), -120.0f);
    EXPECT_FLOAT_EQ(results.scroll(), 3.0f * curvy::NodeResultsView::rowHeight);
    results.onMouseWheel(results, newui::Point(20.0f, 20.0f), 120.0f);
    EXPECT_FLOAT_EQ(results.scroll(), 0.0f);
}

TEST_F(NodeBrowserTest, theKeysMoveStepCategoriesSwitchTheViewAndEscCloses) {
    graph().browseNodes(std::string(), std::string(), {}, {}, false);
    const std::vector<std::string> shown = card().shownTypes();
    ASSERT_GT(shown.size(), 3u);
    EXPECT_EQ(card().pickedType(), shown[0]);
    EXPECT_TRUE(key(newui::vkDownArrow));
    EXPECT_TRUE(key(newui::vkDownArrow));
    EXPECT_EQ(card().pickedType(), shown[2]);
    EXPECT_TRUE(key(newui::vkUpArrow));
    EXPECT_EQ(card().pickedType(), shown[1]);
    EXPECT_FALSE(key(newui::vkRightArrow)) << "the list leaves Left and Right to the search field";

    EXPECT_TRUE(key(newui::vkTab));
    EXPECT_EQ(card().category(), curvy::favouritesCategoryId) << "after All, Favourites";
    EXPECT_TRUE(key(newui::vkTab));
    EXPECT_EQ(card().category(), "shapes") << "then the first category";
    EXPECT_EQ(card().shownTypes().front(), "circle");
    EXPECT_TRUE(key(newui::vkTab, newui::kmShift));
    EXPECT_TRUE(key(newui::vkTab, newui::kmShift));
    EXPECT_EQ(card().category(), "");
    EXPECT_TRUE(key(newui::vkTab, newui::kmShift));
    EXPECT_EQ(card().category(), card().categories().rows().back().id) << "wrapping round to the last";

    bool tiles = false;
    std::size_t switched = 0;
    graph().onBrowserViewChanged += [&](curvy::GraphController&, bool value) {
        tiles = value;
        ++switched;
        return newui::SyncReturn::Handled;
    };
    card().pickCategory(std::string());
    EXPECT_TRUE(key(newui::vkLetterL, newui::kmCtrl));
    EXPECT_EQ(card().mode(), curvy::NodeBrowserCard::Mode::tiles);
    EXPECT_EQ(switched, 1u);
    EXPECT_TRUE(tiles);
    EXPECT_TRUE(settings_.nodeBrowserTiles) << "the settings keep the view";
    const std::vector<std::string> all = card().shownTypes();
    const std::size_t before = std::size_t(std::find(all.begin(), all.end(), card().pickedType()) - all.begin());
    ASSERT_LT(before + 1, all.size());
    EXPECT_TRUE(key(newui::vkRightArrow));
    EXPECT_EQ(card().pickedType(), all[before + 1]) << "the tiles move sideways";
    EXPECT_FALSE(key(newui::vkLetterL)) << "a plain letter is the search field's";

    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_FALSE(card().isOpen());
    settings_.nodeBrowserTiles = false;
}

TEST_F(NodeBrowserTest, choosingAddsTheTypeAtTheAddPointAsOneUndoStepAndClosesTheCard) {
    const std::uint32_t scope = showEmptyLayer();
    const std::size_t steps = document().undoStack().depth();
    graph().browseNodes("noise", std::string(), {}, {}, false);
    ASSERT_EQ(card().pickedType(), "noise");
    EXPECT_TRUE(card().choose());
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(countOfType(scope, "noise"), 1u);
    EXPECT_EQ(document().undoStack().depth(), steps + 1);
    ASSERT_FALSE(settings_.recentNodes.empty());
    EXPECT_EQ(settings_.recentNodes.front(), "noise");

    graph().browseNodes("qqqq", std::string(), {}, {}, false);
    EXPECT_TRUE(card().shownTypes().empty());
    EXPECT_FALSE(card().choose()) << "nothing to choose";
    EXPECT_TRUE(key(newui::vkEscape));
}

TEST_F(NodeBrowserTest, aWireLeftPendingByTheRingsIsUsedByTheBrowsersChoice) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const BLPoint at = view().graphPointOf(newui::Point(client.left() + 100.0f, client.top() + 100.0f));
    const curvy::NodeRef circle = document().addGraphNodeAt("circle", scope, float(at.x), float(at.y));
    view().selectionModel().set(circle);
    window().runCommand("graph.addAfter");
    ASSERT_TRUE(rings().menu().isOpen());
    ASSERT_EQ(view().pendingWiring().from, circle.id);

    // A letter none of the hub's slots has opens the browser searching for it.
    std::optional<char> free;
    for (char letter = 'A'; letter <= 'Z' && !free.has_value(); ++letter) {
        const std::vector<curvy::RadialSlot>& slots = rings().menu().ring().slots;
        const std::string name(1, letter);
        if (std::none_of(slots.begin(), slots.end(), [&name](const curvy::RadialSlot& slot) { return slot.key == name; })) {
            free = letter;
        }
    }
    ASSERT_TRUE(free.has_value());
    rings().handleKey(newui::vkLetterA + std::uint32_t(*free - 'A'), false, [] {});
    EXPECT_FALSE(rings().menu().isOpen());
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(card().search(), std::string(1, char(*free - 'A' + 'a')));
    EXPECT_EQ(view().pendingWiring().from, circle.id) << "the ring's pending wire waits for the browser";
    auto* search = dynamic_cast<newui::TextField*>(card().findView("nodeBrowserSearch"));
    ASSERT_NE(search, nullptr);
    EXPECT_EQ(frame_.rootView().focusedSubView(), search);
    graph().focus();
    EXPECT_EQ(frame_.rootView().focusedSubView(), search) << "a ring command handing the keyboard back to the graph leaves it with the browser";

    card().setSearch("twist");
    ASSERT_EQ(card().pickedType(), "twist");
    EXPECT_TRUE(card().choose());
    const curvy::NodeRef added = view().selected();
    ASSERT_TRUE(added.valid());
    EXPECT_EQ(document().node(added).typeName(), "twist");
    EXPECT_EQ(document().networkOf(scope).inputOf(added.id, 0), circle.id);
}

TEST_F(NodeBrowserTest, escInTheBrowserDropsThePendingWire) {
    const std::uint32_t scope = showEmptyLayer();
    const curvy::NodeRef circle = document().addGraphNodeAt("circle", scope, 0.0f, 0.0f);
    view().selectionModel().set(circle);
    window().runCommand("graph.addAfter");
    rings().menu().close();
    graph().browseNodes(std::string(), std::string(), {}, {}, false);
    EXPECT_EQ(view().pendingWiring().from, circle.id);
    EXPECT_TRUE(key(newui::vkEscape));
    EXPECT_TRUE(view().pendingWiring().empty());
}

TEST_F(NodeBrowserTest, theCategoryCommandsOpenTheBrowserOnTheirCategoryAndTheAssetsMoreSlotIsOne) {
    EXPECT_TRUE(window().commands().has("graph.browseNodes"));
    for (const curvy::NodeCategory& category : graph().nodeCatalogue().categories()) {
        EXPECT_TRUE(window().commands().has("graph.browseNodes." + category.id)) << category.id;
    }
    window().runCommand("graph.browseNodes.pattern");
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(card().category(), "pattern");
    const std::vector<std::string> shown = card().shownTypes();
    EXPECT_NE(std::find(shown.begin(), shown.end(), "noise"), shown.end());
    EXPECT_EQ(std::find(shown.begin(), shown.end(), "circle"), shown.end());
    EXPECT_TRUE(key(newui::vkEscape));

    showEmptyLayer();
    rings().openRingById("ring.nodes.assets");
    ASSERT_TRUE(rings().menu().isOpen());
    const std::vector<curvy::RadialSlot>& slots = rings().menu().ring().slots;
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(slots.back().command, "graph.browseNodes.assets");
    rings().menu().close();
}

TEST_F(NodeBrowserTest, starringFillsTheFavouritesRowAndTheSettingsKeepIt) {
    settings_.favouriteNodes = {"noise"};
    window().runCommand("graph.browseNodes.favourites");
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(card().category(), curvy::favouritesCategoryId);
    EXPECT_EQ(card().shownTypes(), (std::vector<std::string>{"noise"})) << "the settings' favourites";
    const std::vector<curvy::NodeCategoryList::Row>& rows = card().categories().rows();
    ASSERT_GE(rows.size(), 2u);
    EXPECT_EQ(rows[1].id, curvy::favouritesCategoryId) << "under All";
    EXPECT_EQ(rows[1].count, 1u);

    card().pickCategory(std::string());
    card().setSearch("scatter");
    ASSERT_EQ(card().pickedType(), "scatter");
    EXPECT_TRUE(key(newui::vkLetterB, newui::kmCtrl));
    EXPECT_TRUE(card().isFavourite("scatter"));
    EXPECT_EQ(settings_.favouriteNodes, (std::vector<std::string>{"noise", "scatter"})) << "in the order starred, kept at once";
    EXPECT_TRUE(card().results().items().front().favourite) << "the row shows its star";

    card().setSearch("twist");
    card().results().onContextPressed(card().results(), 0);   // a right press on the row
    EXPECT_TRUE(card().isFavourite("twist"));

    auto* star = dynamic_cast<newui::ToolbarButton*>(card().findView("nodeBrowserFavourite"));
    ASSERT_NE(star, nullptr);
    star->onClick(*star);                                     // the detail pane's star takes it off again
    EXPECT_FALSE(card().isFavourite("twist"));

    card().setSearch(std::string());
    card().pickCategory(curvy::favouritesCategoryId);
    EXPECT_EQ(card().shownTypes(), (std::vector<std::string>{"noise", "scatter"}));
    EXPECT_TRUE(key(newui::vkLetterB, newui::kmCtrl));         // unstar the picked one: it leaves the list
    EXPECT_EQ(card().shownTypes(), (std::vector<std::string>{"scatter"}));
    EXPECT_EQ(settings_.favouriteNodes, (std::vector<std::string>{"scatter"}));
    EXPECT_TRUE(key(newui::vkEscape));
    settings_.favouriteNodes.clear();
}

TEST(NodeBrowserSettings, favouritesAreWrittenAndReadBackInOrder) {
    curvy::Settings written;
    written.favouriteNodes = {"scatter", "noise", "star"};
    curvy::Settings read;
    read.fromText(written.toText());
    EXPECT_EQ(read.favouriteNodes, written.favouriteNodes);
}

TEST_F(NodeBrowserTest, aRecentChipChoosesItsType) {
    const std::uint32_t scope = showEmptyLayer();
    graph().browseNodes(std::string(), std::string(), {"star", "noSuchType", "merge"}, {}, false);
    card().recent().onPicked(card().recent(), "star");
    EXPECT_FALSE(card().isOpen());
    EXPECT_EQ(countOfType(scope, "star"), 1u);
}
