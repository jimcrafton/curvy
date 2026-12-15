#pragma once

#include <jitnodes/graph/subnet.h>

#include <newui/color.h>

#include <string>
#include <vector>

namespace curvy {

    inline const char* const objectNodeType = "curvyObject";
    inline const char* const objectXformTag = "object:xform";   // only in files of version 3 and older (ObjectNode::absorbOldXform)
    inline const char* const objectMergeTag = "object:merge";
    inline const char* const layerTag = "layer";
    inline const char* const groupTag = "group";
    // On the root network's merge, which holds the layers in z-order and is the root's display node.
    inline const char* const rootMergeTag = "document:merge";

    // A layer or a group: a subnet whose child network's display node is `merge` (the z-order of the contents, found by tag, never by a
    // remembered id, so a loaded or pasted object works whatever ids its children have). Its transform is the subnet's own (tx ... py and the
    // offset, see jitnodes::SubnetNode). A file of version 3 or older kept it in a `transform` node tagged object:xform after the merge;
    // absorbOldXform moves that onto the subnet.
    // @reflect ignore=true
    class ObjectNode : public jitnodes::SubnetNode {
    public:
        ObjectNode();

        jitnodes::NodeId mergeId() const;

        // Empty when the object is sound; otherwise what is wrong (a missing or doubled merge, merge not shown, an old xform node left).
        std::string validate() const;
        // Makes validate() empty: absorbs an old xform node, adds a missing merge and shows it. Returns whether anything changed.
        bool repair();

        // Moves an old object:xform node's transform (values, keys, expressions, tags, offset) onto the subnet, makes `parent.` reads of it
        // inside follow, deletes it and shows the merge. Each change a person should hear about goes into `notes`. False when there is none.
        bool absorbOldXform(std::vector<std::string>& notes);

    private:
        jitnodes::NodeId findByTag(const char* tag, int& count) const;
    };

    // Helpers for the z-ordered merges that layers and groups hang off, so the document operations and tests share one way of reading and
    // writing them.
    namespace objecttree {
        ObjectNode* objectAt(jitnodes::Network& network, jitnodes::NodeId id);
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
        // Adds a circle node feeding a fill node and wires the fill on top of `merge`'s inputs; returns the fill.
        jitnodes::NodeId addCircle(jitnodes::Network& network, jitnodes::NodeId merge, float cx, float cy, float radius, const newui::Color& fill);
        // Adds an object tagged `role` (layerTag or groupTag) on top of `merge`'s inputs. A blank name gets the next free "Layer1" / "Group1".
        jitnodes::NodeId addObject(jitnodes::Network& network, jitnodes::NodeId merge, const char* role, const std::string& name);
        // ObjectNode::absorbOldXform on `node`, if it is an object, and on every object inside it; a note for each object converted.
        // Returns how many were.
        std::size_t absorbOldXforms(jitnodes::Node& node, std::vector<std::string>& notes);
    }

    void registerObjectNodes();

}
