#pragma once

#include <jitnodes/graph/subnet.h>

#include <newui/color.h>

#include <string>
#include <vector>

namespace curvy {

    inline const char* const objectNodeType = "curvyObject";
    inline const char* const objectMergeTag = "object:merge";
    inline const char* const layerTag = "layer";
    inline const char* const groupTag = "group";
    inline const char* const shapeTag = "shape";
    // The definition of a symbol: an object of the root network that nothing is wired to, holding items as a group does.
    inline const char* const symbolTag = "symbol";
    // TC-16: an object's display label, as the tag "label:<text>" on its subnet, kept only while it differs from the node name.
    inline const char* const labelTagKey = "label";

    // The label a node shows (Outline, graph view, timeline, hints): its label tag, else for an instance of a symbol the symbol's label, else
    // its name. Expressions use the name.
    std::string objectLabel(const jitnodes::Node& node);
    // `label` without the spaces around it; std::runtime_error when nothing is left.
    std::string trimmedLabel(const std::string& label);
    // A node name for `label`: letters, digits and underscores (every other run of characters one underscore, ends trimmed), not starting
    // with a digit (an underscore goes first); "object" when nothing is left. "Rectangle 1" -> "Rectangle_1".
    std::string identifierOf(const std::string& label);

    // Point attribute: how far a point's plane lies behind the artboard's, the sum of the `depth` of the objects around it. Only there when one
    // of them is not 0. Only a camera reads it (cameras::parallax).
    inline const char* const planeDepthAttrib = "plane.depth";
    // Point attribute, as the depth: how many stops brighter a camera sees a point's plane, the sum of the `brightness` of the objects around it.
    inline const char* const planeBrightnessAttrib = "plane.brightness";

    // On the root network's merge, which holds the layers in z-order and is the root's display node.
    inline const char* const rootMergeTag = "document:merge";

    // A layer or a group: a subnet whose child network's display node is `merge` (the z-order of the contents, found by tag, never by a
    // remembered id, so a loaded or pasted object works whatever ids its children have). Its transform is the subnet's own (tx ... py and the
    // offset, see jitnodes::SubnetNode). A shape object (tagged shapeTag) has no merge: its display node is the end of the one chain it holds.
    // @reflect ignore=true
    class ObjectNode : public jitnodes::SubnetNode {
    public:
        ObjectNode();

        // The merge: the display node when it is one (as in every sound object), else the first node with the merge tag.
        jitnodes::NodeId mergeId() const;
        bool isShape() const { return hasTag(shapeTag); }

        // Empty when the object is sound; otherwise what is wrong (a missing or doubled merge, or the merge not shown; for a shape object, a
        // merge, or a display node that is not one of its nodes).
        std::string validate() const;
        // Makes validate() empty: adds a missing merge and shows it. A shape object's merges go (an input of one takes its place) and a node
        // no other node reads is shown. Returns whether anything changed.
        bool repair();

        // The subnet's result, with `depth` added to its points' planeDepthAttrib and `brightness` to their planeBrightnessAttrib.
        jitnodes::GeometryHandle cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>& inputs) override;

    private:
        jitnodes::NodeId findByTag(const char* tag, int& count) const;
    };

    // Helpers for the z-ordered merges that layers and groups hang off, so the document operations and tests share one way of reading and
    // writing them.
    namespace objecttree {
        ObjectNode* objectAt(jitnodes::Network& network, jitnodes::NodeId id);
        // A layer or group (an object with a merge that holds items), null for anything else, a shape object included.
        ObjectNode* asContainer(jitnodes::Node& node);
        const ObjectNode* asContainer(const jitnodes::Node& node);
        // A shape object, null for anything else.
        const ObjectNode* asShapeObject(const jitnodes::Node& node);
        // The wired inputs of a merge, bottom first (gaps skipped).
        std::vector<jitnodes::NodeId> mergeInputs(const jitnodes::Network& network, jitnodes::NodeId merge);
        // Wires `order` into inputs 0.. of the merge, in that order, unwiring everything else.
        void setMergeInputs(jitnodes::Network& network, jitnodes::NodeId merge, const std::vector<jitnodes::NodeId>& order);
        // The root network's layer merge; invalidNodeId before the first layer.
        jitnodes::NodeId rootMergeOf(const jitnodes::Network& network);
        // The root network's render node, the display node after the merge; invalidNodeId in a file made before it existed.
        jitnodes::NodeId rootRenderOf(const jitnodes::Network& network);
        // Makes the root merge and the render node that follows it (and shows it) when missing; returns the merge.
        jitnodes::NodeId ensureRootMerge(jitnodes::Network& network);
        // Adds an empty shape object named `name` (made unique; blank: "shape") on top of `merge`'s inputs. The caller builds its chain in
        // its network and shows the chain's end.
        ObjectNode& addShapeObject(jitnodes::Network& network, jitnodes::NodeId merge, const std::string& name);
        // addShapeObject and addObject without wiring the new object into a merge: for a reader adding thousands, which wires each merge
        // once with setMergeInputs (wiring one at a time reads every input already there).
        ObjectNode& makeShapeObject(jitnodes::Network& network, const std::string& name);
        jitnodes::NodeId makeObject(jitnodes::Network& network, const char* role, const std::string& name);
        // The name of the geometry node a new shape object starts its chain with: "Rectangle1" -> "Rectangle1_geo".
        std::string geometryNameOf(const ObjectNode& shape);
        // Adds a shape object holding a circle node feeding a fill node on top of `merge`'s inputs; returns the shape object.
        jitnodes::NodeId addCircle(jitnodes::Network& network, jitnodes::NodeId merge, float cx, float cy, float radius, const newui::Color& fill);
        // Adds an object tagged `role` (layerTag or groupTag) on top of `merge`'s inputs. A blank name gets the next free "Layer1" / "Group1".
        jitnodes::NodeId addObject(jitnodes::Network& network, jitnodes::NodeId merge, const char* role, const std::string& name);
        // Makes `object` a shape object: tags it shapeTag, shows what its merge holds and removes the merge. Throws std::runtime_error, changing
        // nothing, when the merge holds more than one input.
        void makeShape(ObjectNode& object);
    }

    void registerObjectNodes();

}
