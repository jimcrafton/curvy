#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/graph/graphcontroller.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "testsupport.h"

#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>
#include <jitnodes/graph/subnet.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    // GD-14: node.add.<type> adds a node of that type to the network the graph shows (docs/add-nodes-plan.md).
    class AddNodeTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Nodes", 400.0f, 300.0f);
            frame_.rootView().updateLayout();
        }

        curvy::SketchDocument& document() { return window().document(); }
        curvy::GraphView& view() { return window().graph(); }
        newui::UndoStack& undo() { return document().undoStack(); }
        curvy::RingsController& rings() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::RingsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no RingsController");
        }
        std::string openTitle() {
            return rings().menu().isOpen() ? rings().menu().ring().title : std::string();
        }
        // GD-15 tests work in a layer of their own, shown in the graph: an empty network.
        std::uint32_t showEmptyLayer() {
            const curvy::NodeRef layer = document().addLayer("Rings");
            window().graphController().show(true);
            frame_.rootView().updateLayout();
            EXPECT_TRUE(view().enter(layer));
            return view().scope();
        }
        // The first point of the graph view (in its own coordinates) where `wanted` holds, scanning its client area.
        template <typename Wanted> std::optional<newui::Point> spot(Wanted wanted) {
            const newui::Rect client = view().getClientBounds();
            for (float y = client.top() + 40.0f; y < client.bottom() - 40.0f; y += 2.0f) {
                for (float x = client.left() + 40.0f; x < client.right() - 40.0f; x += 2.0f) {
                    if (wanted(newui::Point(x, y))) {
                        return newui::Point(x, y);
                    }
                }
            }
            return std::nullopt;
        }
        void pointerAt(const newui::Point& viewPoint) {
            window().canvasInput().setPointer(view().mapTo(window().canvas(), viewPoint));
        }
        void press(char letter) {
            rings().handleKey(newui::vkLetterA + std::uint32_t(letter - 'A'), false, [] {});
        }
        curvy::NodeRef addAt(std::uint32_t scope, const std::string& type, const newui::Point& viewPoint) {
            const BLPoint at = view().graphPointOf(viewPoint);
            return document().addGraphNodeAt(type, scope, float(at.x), float(at.y));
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
    };

}

TEST_F(AddNodeTest, everyRegisteredTypeTheCatalogueDoesNotHideHasACommand) {
    // Types registered since the window loaded (another test's, the python node once a console starts) get theirs on the next refresh.
    window().graphController().registerAddNodeCommands(window().commandsController());
    for (const std::string& type : jitnodes::NodeRegistry::instance().typeNames()) {
        const bool hidden = window().graphController().nodeCatalogue().isHidden(type);
        EXPECT_EQ(window().commands().has("node.add." + type), !hidden) << type;
    }
    EXPECT_FALSE(window().commands().has("node.add.curvyObject"));
    EXPECT_FALSE(window().commands().has("node.add.subnet0"));
    ASSERT_TRUE(window().commands().has("node.add.curvyFill"));
    EXPECT_EQ(window().commands().find("node.add.curvyFill")->title, "Add node: Fill") << "the catalogue's label";
    EXPECT_EQ(window().commands().find("node.add.noise")->category, "Add node");
}

TEST_F(AddNodeTest, aCommandAddsOneNodeAtTheMiddleOfTheViewAsOneUndoStepSelectedAndRecent) {
    ASSERT_FALSE(window().graphShown());
    const std::size_t steps = undo().depth();
    const std::size_t circles = countOfType(0, "circle");
    window().runCommand("node.add.circle");
    EXPECT_TRUE(window().graphShown()) << "the graph comes up to show the new node";
    EXPECT_EQ(view().scope(), 0u);
    EXPECT_EQ(countOfType(0, "circle"), circles + 1);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Add circle");
    const curvy::NodeRef added = view().selected();
    ASSERT_TRUE(added.valid());
    EXPECT_EQ(document().node(added).typeName(), "circle");
    const jitnodes::Node& node = document().node(added);
    ASSERT_TRUE(node.hasPosition());
    const BLRect seen = view().visibleRect();
    EXPECT_NEAR(node.posX() + 75.0, seen.x + seen.w * 0.5, 0.5) << "the box is centred on the middle of the view";
    EXPECT_NEAR(node.posY() + 20.0, seen.y + seen.h * 0.5, 0.5);
    ASSERT_FALSE(settings_.recentNodes.empty());
    EXPECT_EQ(settings_.recentNodes.front(), "circle");

    undo().undo();
    EXPECT_EQ(countOfType(0, "circle"), circles);
}

TEST_F(AddNodeTest, theNodeGoesIntoTheNetworkShownALayerOrAShapeObjectAndAtTheAddPoint) {
    const curvy::NodeRef layer = document().addLayer("L");
    const curvy::NodeRef object = document().itemOf(document().addCircle(layer, 50.0f, 50.0f, 10.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f)));
    ASSERT_TRUE(object.valid());
    window().graphController().show(true);
    ASSERT_TRUE(view().enter(layer));
    const std::uint32_t layerScope = view().scope();
    window().runCommand("node.add.noise");
    EXPECT_EQ(countOfType(layerScope, "noise"), 1u);
    EXPECT_EQ(view().selected().scope, layerScope);

    ASSERT_TRUE(view().enter(object));
    const std::uint32_t objectScope = view().scope();
    view().setAddPoint(BLPoint(300.0, 200.0));
    window().runCommand("node.add.transform");
    const curvy::NodeRef added = view().selected();
    EXPECT_EQ(added.scope, objectScope);
    EXPECT_NEAR(document().node(added).posX(), 300.0 - 75.0, 0.01);
    EXPECT_NEAR(document().node(added).posY(), 200.0 - 20.0, 0.01);
    EXPECT_NE(view().addPoint().x, 300.0) << "the add point is used once";
}

TEST_F(AddNodeTest, aLockedLayerRefusesTheAddAndNothingChanges) {
    const curvy::NodeRef layer = document().addLayer("Locked");
    document().setObjectLocked(layer, true);
    window().graphController().show(true);
    ASSERT_TRUE(view().enter(layer));
    const std::string graph = document().graphToText();
    const std::size_t steps = undo().depth();
    EXPECT_FALSE(window().graphController().addNode("star"));
    EXPECT_EQ(document().graphToText(), graph);
    EXPECT_EQ(undo().depth(), steps);
    EXPECT_NE(window().workspace().hintKeys().find("Locked is locked"), std::string::npos) << window().workspace().hintKeys();
    EXPECT_TRUE(settings_.recentNodes.empty());
}

TEST_F(AddNodeTest, recentKeepsTheLastEightTypesOnceEachNewestFirst) {
    for (const char* type : {"circle", "rect", "star", "line", "noise", "merge", "null", "wave", "scatter", "rect"}) {
        ASSERT_TRUE(window().graphController().addNode(type)) << type;
    }
    EXPECT_EQ(settings_.recentNodes, (std::vector<std::string>{"rect", "scatter", "wave", "null", "merge", "noise", "line", "star"}));
}

TEST_F(AddNodeTest, anInstalledAssetGetsACommandAndLosesItWhenRemoved) {
    jitnodes::Network rig(1);
    const jitnodes::NodeId sub = rig.addNode("subnet", "rig");
    jitnodes::Network& inner = dynamic_cast<jitnodes::SubnetNode&>(rig.node(sub)).network();
    const jitnodes::NodeId in = inner.addNode("subnetInput", "in");
    inner.setDisplayNode(in);
    jitnodes::registerAsset(jitnodes::saveAsset(rig, sub, "addNodeTestAsset"));
    window().graphController().registerAddNodeCommands(window().commandsController());
    ASSERT_TRUE(window().commands().has("node.add.addNodeTestAsset"));
    EXPECT_EQ(window().commands().find("node.add.addNodeTestAsset")->title, "Add asset: addNodeTestAsset");
    window().runCommand("node.add.addNodeTestAsset");
    EXPECT_EQ(countOfType(view().scope(), "addNodeTestAsset"), 1u);

    ASSERT_TRUE(jitnodes::NodeRegistry::instance().unregisterAsset("addNodeTestAsset"));
    window().graphController().registerAddNodeCommands(window().commandsController());
    EXPECT_FALSE(window().commands().has("node.add.addNodeTestAsset"));
}

TEST_F(AddNodeTest, theDocumentRefusesAnUnknownTypeAndAGoneNetwork) {
    EXPECT_THROW(document().addGraphNodeAt("noSuchNodeType", 0, 0.0f, 0.0f), std::runtime_error);
    EXPECT_THROW(document().addGraphNodeAt("circle", 9999, 0.0f, 0.0f), std::runtime_error);
    const curvy::NodeRef added = document().addGraphNodeAt("circle", 0, 12.0f, 34.0f, "mine");
    EXPECT_EQ(document().node(added).name(), "mine");
    EXPECT_FLOAT_EQ(document().node(added).posX(), 12.0f);
}

TEST_F(AddNodeTest, theDocumentWiresOrInsertsTheNewNodeInOneUndoStep) {
    const std::uint32_t scope = showEmptyLayer();
    const jitnodes::Network& network = document().networkOf(scope);
    const curvy::NodeRef circle = document().addGraphNodeAt("circle", scope, 0.0f, 0.0f);
    const curvy::NodeRef last = document().addGraphNodeAt("transform", scope, 400.0f, 0.0f);
    document().connectGraphNodes(circle, last, 0);

    curvy::GraphWiring after;
    after.from = circle.id;
    bool wired = false;
    const std::size_t steps = undo().depth();
    const curvy::NodeRef smooth = document().addGraphNodeAt("smooth", scope, 200.0f, 100.0f, {}, after, &wired);
    EXPECT_TRUE(wired);
    EXPECT_EQ(network.inputOf(smooth.id, 0), circle.id);
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    EXPECT_FALSE(network.hasNode(smooth.id)) << "the add and its wire go in one step";

    curvy::GraphWiring into;
    into.into = last.id;
    into.input = 0;
    const curvy::NodeRef twist = document().addGraphNodeAt("twist", scope, 200.0f, 0.0f, {}, into, &wired);
    EXPECT_TRUE(wired);
    EXPECT_EQ(network.inputOf(twist.id, 0), circle.id) << "the wire's source feeds the new node";
    EXPECT_EQ(network.inputOf(last.id, 0), twist.id) << "and the new node feeds the wire's target";
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id) << "undo puts the wire back";

    const curvy::NodeRef star = document().addGraphNodeAt("star", scope, 200.0f, 0.0f, {}, into, &wired);
    EXPECT_FALSE(wired) << "a star takes no input, so the wire is left as it was";
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id);
    EXPECT_TRUE(network.hasNode(star.id));
}

TEST_F(AddNodeTest, theRingKeyOverEmptyGraphOpensAddNodeAndShapesCircleAddsWhereItOpened) {
    const std::uint32_t scope = showEmptyLayer();
    const std::optional<newui::Point> empty = spot([this](const newui::Point& pt) { return !view().nodeAt(pt).valid(); });
    ASSERT_TRUE(empty.has_value());
    pointerAt(*empty);
    rings().openRing(false);
    EXPECT_EQ(openTitle(), "Add node");
    const BLPoint expected = view().graphPointOf(*empty);
    EXPECT_NEAR(view().addPoint().x, expected.x, 0.01);

    const std::size_t steps = undo().depth();
    press('S');
    EXPECT_EQ(openTitle(), "Shapes") << "the category ring follows";
    press('C');
    EXPECT_FALSE(rings().menu().isOpen());
    EXPECT_EQ(countOfType(scope, "circle"), 1u);
    EXPECT_EQ(undo().depth(), steps + 1);
    const curvy::NodeRef added = view().selected();
    ASSERT_TRUE(added.valid());
    EXPECT_EQ(added.scope, scope);
    EXPECT_NEAR(document().node(added).posX() + 75.0, expected.x, 0.5) << "centred where the ring opened";
    EXPECT_NEAR(document().node(added).posY() + 20.0, expected.y, 0.5);
    const BLRect seen = view().visibleRect();
    EXPECT_NEAR(view().addPoint().x, seen.x + seen.w * 0.5, 0.01) << "the add point is used up";
}

TEST_F(AddNodeTest, theRingKeyOverANodeOpensTheNodeRingForIt) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const curvy::NodeRef circle = addAt(scope, "circle", newui::Point(client.left() + client.width() * 0.5f, client.top() + client.height() * 0.5f));
    view().selectionModel().clear();
    const std::optional<newui::Point> over = spot([this, circle](const newui::Point& pt) { return view().nodeAt(pt) == circle; });
    ASSERT_TRUE(over.has_value());
    pointerAt(*over);
    rings().openRing(false);
    EXPECT_EQ(openTitle(), document().node(circle).name());
    EXPECT_EQ(view().selected(), circle) << "the node under the pointer is selected for its ring";
    EXPECT_NE(rings().menu().ring().slots.end(),
              std::find_if(rings().menu().ring().slots.begin(), rings().menu().ring().slots.end(),
                           [](const curvy::RadialSlot& slot) { return slot.command == "graph.addAfter"; }));
}

TEST_F(AddNodeTest, escapeOrAClickAwayCancelsTheAddAndChangesNothing) {
    const std::uint32_t scope = showEmptyLayer();
    const std::optional<newui::Point> empty = spot([this](const newui::Point& pt) { return !view().nodeAt(pt).valid(); });
    ASSERT_TRUE(empty.has_value());
    const std::string graph = document().graphToText();
    pointerAt(*empty);
    rings().openRing(false);
    press('S');
    rings().handleKey(newui::vkEscape, false, [] {});
    EXPECT_FALSE(rings().menu().isOpen());
    const BLRect seen = view().visibleRect();
    EXPECT_NEAR(view().addPoint().x, seen.x + seen.w * 0.5, 0.01) << "the add point is forgotten";

    rings().openRing(false);
    rings().menu().onMouseDown(rings().menu(), newui::Point(1.0f, 1.0f), newui::mbmLeftButton, 0);
    EXPECT_FALSE(rings().menu().isOpen());
    EXPECT_NEAR(view().addPoint().x, seen.x + seen.w * 0.5, 0.01);
    EXPECT_EQ(document().graphToText(), graph);
    EXPECT_EQ(countOfType(scope, "circle"), 0u);
}

TEST_F(AddNodeTest, aWireDroppedOnEmptyGraphOpensAddNodeAndWiresTheNewNodeInOneStep) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const curvy::NodeRef circle = addAt(scope, "circle", newui::Point(client.left() + 100.0f, client.top() + 100.0f));
    const std::optional<newui::Point> empty = spot([this](const newui::Point& pt) { return !view().nodeAt(pt).valid() && pt.x > 400.0f; });
    ASSERT_TRUE(empty.has_value());
    view().onWireDropped(view(), *empty, circle.id);
    EXPECT_EQ(openTitle(), "Add node");
    EXPECT_EQ(view().pendingWiring().from, circle.id);

    const std::size_t steps = undo().depth();
    press('D');
    press('T');
    ASSERT_EQ(countOfType(scope, "transform"), 1u);
    const curvy::NodeRef added = view().selected();
    EXPECT_EQ(document().networkOf(scope).inputOf(added.id, 0), circle.id);
    EXPECT_EQ(undo().depth(), steps + 1);
    undo().undo();
    EXPECT_EQ(countOfType(scope, "transform"), 0u);

    view().onWireDropped(view(), *empty, circle.id);
    rings().handleKey(newui::vkEscape, false, [] {});
    EXPECT_TRUE(view().pendingWiring().empty()) << "Esc drops the pending wire";
    EXPECT_EQ(undo().depth(), steps);
}

TEST_F(AddNodeTest, theRingKeyOverAWireInsertsTheNewNodeIntoIt) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const float middle = client.top() + client.height() * 0.5f;
    const curvy::NodeRef circle = addAt(scope, "circle", newui::Point(client.left() + 60.0f, middle));
    const curvy::NodeRef last = addAt(scope, "transform", newui::Point(client.right() - 260.0f, middle));
    document().connectGraphNodes(circle, last, 0);
    const std::optional<newui::Point> onWire =
        spot([this, last](const newui::Point& pt) { return !view().nodeAt(pt).valid() && view().wireAt(pt).into == last.id; });
    ASSERT_TRUE(onWire.has_value());
    pointerAt(*onWire);
    rings().openRing(false);
    EXPECT_EQ(openTitle(), "Add node");
    EXPECT_TRUE(view().pendingWiring().isWire());

    const std::size_t steps = undo().depth();
    press('D');
    press('W');
    const curvy::NodeRef twist = view().selected();
    ASSERT_TRUE(twist.valid());
    const jitnodes::Network& network = document().networkOf(scope);
    EXPECT_EQ(network.node(twist.id).typeName(), "twist");
    EXPECT_EQ(network.inputOf(twist.id, 0), circle.id);
    EXPECT_EQ(network.inputOf(last.id, 0), twist.id);
    EXPECT_EQ(undo().depth(), steps + 1);
}

TEST_F(AddNodeTest, theDocumentInsertsAnExistingNodeIntoAWireAsOneUndoStepOrRefuses) {
    const std::uint32_t scope = showEmptyLayer();
    const jitnodes::Network& network = document().networkOf(scope);
    const curvy::NodeRef circle = document().addGraphNodeAt("circle", scope, 0.0f, 0.0f);
    const curvy::NodeRef last = document().addGraphNodeAt("transform", scope, 400.0f, 0.0f);
    document().connectGraphNodes(circle, last, 0);
    const curvy::NodeRef twist = document().addGraphNodeAt("twist", scope, 200.0f, 200.0f);
    curvy::GraphWiring wire;
    wire.into = last.id;
    wire.input = 0;

    EXPECT_EQ(document().refuseInsert(twist, wire), "");
    const std::size_t steps = undo().depth();
    document().insertGraphNode(twist, wire);
    EXPECT_EQ(network.inputOf(twist.id, 0), circle.id);
    EXPECT_EQ(network.inputOf(last.id, 0), twist.id);
    EXPECT_EQ(undo().depth(), steps + 1);
    EXPECT_EQ(undo().undoDescription(), "Insert " + network.node(twist.id).name());
    EXPECT_FALSE(document().refuseInsert(twist, wire).empty()) << "it is now an end of that wire";
    undo().undo();
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id) << "undo puts the wire back";
    EXPECT_EQ(network.inputOf(twist.id, 0), jitnodes::invalidNodeId);

    const curvy::NodeRef star = document().addGraphNodeAt("star", scope, 200.0f, 300.0f);
    EXPECT_FALSE(document().refuseInsert(star, wire).empty()) << "a star takes no input";
    EXPECT_THROW(document().insertGraphNode(star, wire), std::runtime_error);
    EXPECT_FALSE(document().refuseInsert(circle, wire).empty()) << "the wire's own source";
    const curvy::NodeRef smooth = document().addGraphNodeAt("smooth", scope, 600.0f, 300.0f);
    document().connectGraphNodes(twist, smooth, 0);
    EXPECT_FALSE(document().refuseInsert(twist, wire).empty()) << "its output already feeds a node";
    curvy::GraphWiring gone;
    gone.into = smooth.id;
    gone.input = 3;
    EXPECT_FALSE(document().refuseInsert(star, gone).empty());
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id) << "nothing refused changed the wire";
}

TEST_F(AddNodeTest, draggingALooseNodeOntoAWireLightsItAndLettingGoInsertsTheNodeInOneStep) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const float middle = client.top() + client.height() * 0.5f;
    const curvy::NodeRef circle = addAt(scope, "circle", newui::Point(client.left() + 60.0f, middle));
    const curvy::NodeRef last = addAt(scope, "transform", newui::Point(client.right() - 260.0f, middle));
    document().connectGraphNodes(circle, last, 0);
    const curvy::NodeRef twist = addAt(scope, "twist", newui::Point(client.left() + client.width() * 0.4f, client.bottom() - 90.0f));
    frame_.rootView().updateLayout();
    const std::optional<newui::Point> grab = spot([this, twist](const newui::Point& pt) { return view().nodeAt(pt) == twist; });
    const std::optional<newui::Point> onWire =
        spot([this, last](const newui::Point& pt) { return !view().nodeAt(pt).valid() && view().wireAt(pt).into == last.id; });
    ASSERT_TRUE(grab.has_value());
    ASSERT_TRUE(onWire.has_value());
    const jitnodes::Network& network = document().networkOf(scope);
    const jitnodes::Node& moved = network.node(twist.id);
    const HWND target = newui::win32::toHWND(frame_.rootView().windowHandle());
    const auto at = [this](const newui::Point& viewPoint) {
        const newui::Point inRoot = view().mapTo(frame_.rootView(), viewPoint);
        return MAKELPARAM(int(inRoot.x), int(inRoot.y));
    };

    const std::size_t steps = undo().depth();
    ::SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, at(*grab));
    ::SendMessageW(target, WM_MOUSEMOVE, MK_LBUTTON, at(newui::Point(grab->x + 10.0f, grab->y - 10.0f)));
    EXPECT_FALSE(view().dropWire().isWire());
    ::SendMessageW(target, WM_MOUSEMOVE, MK_LBUTTON, at(*onWire));
    EXPECT_EQ(view().dropWire().into, last.id) << "the wire under the pointer is lit";
    ::SendMessageW(target, WM_LBUTTONUP, 0, at(*onWire));

    EXPECT_FALSE(view().dropWire().isWire());
    EXPECT_EQ(network.inputOf(twist.id, 0), circle.id);
    EXPECT_EQ(network.inputOf(last.id, 0), twist.id);
    EXPECT_EQ(undo().depth(), steps + 1) << "the move and the insertion are one step";
    const float movedX = moved.posX();
    undo().undo();
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id);
    EXPECT_NE(moved.posX(), movedX) << "undo takes the move back too";

    // A node whose output is wired already only moves.
    const curvy::NodeRef smooth = addAt(scope, "smooth", newui::Point(client.right() - 100.0f, client.bottom() - 60.0f));
    document().connectGraphNodes(twist, smooth, 0);
    frame_.rootView().updateLayout();
    const std::optional<newui::Point> grabAgain = spot([this, twist](const newui::Point& pt) { return view().nodeAt(pt) == twist; });
    ASSERT_TRUE(grabAgain.has_value());
    ::SendMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, at(*grabAgain));
    ::SendMessageW(target, WM_MOUSEMOVE, MK_LBUTTON, at(newui::Point(grabAgain->x + 10.0f, grabAgain->y - 10.0f)));
    ::SendMessageW(target, WM_MOUSEMOVE, MK_LBUTTON, at(*onWire));
    EXPECT_FALSE(view().dropWire().isWire()) << "nothing is lit for a node that cannot go in";
    ::SendMessageW(target, WM_LBUTTONUP, 0, at(*onWire));
    EXPECT_EQ(network.inputOf(last.id, 0), circle.id);
    EXPECT_EQ(undo().undoDescription(), "Move Node");
}

TEST_F(AddNodeTest, addAfterOpensAddNodeWiredFromTheSelectedNode) {
    const std::uint32_t scope = showEmptyLayer();
    const newui::Rect client = view().getClientBounds();
    const curvy::NodeRef circle = addAt(scope, "circle", newui::Point(client.left() + 100.0f, client.top() + 100.0f));
    view().selectionModel().set(circle);
    window().runCommand("graph.addAfter");
    EXPECT_EQ(openTitle(), "Add node");
    EXPECT_EQ(view().pendingWiring().from, circle.id);
    press('D');
    press('T');
    const curvy::NodeRef added = view().selected();
    ASSERT_TRUE(added.valid());
    EXPECT_EQ(document().networkOf(scope).inputOf(added.id, 0), circle.id);
    EXPECT_GT(document().node(added).posX(), document().node(circle).posX() + 150.0f) << "to the right of the node";

    view().selectionModel().clear();
    window().runCommand("graph.addAfter");
    EXPECT_FALSE(rings().menu().isOpen());
}

TEST_F(AddNodeTest, theAssetsRingListsInstalledAssetsWhenItOpens) {
    jitnodes::Network rig(1);
    const jitnodes::NodeId sub = rig.addNode("subnet", "rig");
    jitnodes::Network& inner = dynamic_cast<jitnodes::SubnetNode&>(rig.node(sub)).network();
    inner.setDisplayNode(inner.addNode("subnetInput", "in"));
    jitnodes::registerAsset(jitnodes::saveAsset(rig, sub, "ringTestAsset"));
    window().graphController().registerAddNodeCommands(window().commandsController());
    showEmptyLayer();
    rings().openRingById("ring.nodes.assets");
    ASSERT_TRUE(rings().menu().isOpen());
    const std::vector<curvy::RadialSlot>& slots = rings().menu().ring().slots;
    EXPECT_NE(std::find_if(slots.begin(), slots.end(), [](const curvy::RadialSlot& slot) { return slot.command == "node.add.ringTestAsset"; }),
              slots.end());
    ASSERT_FALSE(slots.empty());
    EXPECT_EQ(slots.back().label, "More...");
    rings().menu().close();
    ASSERT_TRUE(jitnodes::NodeRegistry::instance().unregisterAsset("ringTestAsset"));
    window().graphController().registerAddNodeCommands(window().commandsController());
}
