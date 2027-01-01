#pragma once

#include <cstdint>
#include <jitnodes/graph/network.h>
#include <jitnodes/graph/serialize.h>
#include "curvy/document/gradient.h"
#include "curvy/document/noderef.h"
#include <newui/models.h>
#include <newui/undostack.h>

#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace curvy {

    // One key of a float parameter, named by its time in seconds (a parameter has at most one key at a time on each animation layer) and
    // the animation layer it is on (0: the base).
    // @reflect ignore=true
    struct KeyRef {
        NodeRef node;
        std::string param;
        double time = 0.0;
        std::uint32_t layer = 0;

        bool operator==(const KeyRef& other) const {
            return node == other.node && param == other.param && time == other.time && layer == other.layer;
        }
        bool operator<(const KeyRef& other) const {
            if (node != other.node) {
                return node < other.node;
            }
            if (param != other.param) {
                return param < other.param;
            }
            if (layer != other.layer) {
                return layer < other.layer;
            }
            return time < other.time;
        }
    };

    // A write the active animation layer cannot take (GraphDocument::refuseGraphFloat), or an edit of keys on a locked layer. The document
    // has fired onLayerRefused with the same reason before it throws this; nothing was written.
    // @reflect ignore=true
    class LayerRefusal : public std::runtime_error {
    public:
        using std::runtime_error::runtime_error;
    };

    // Animation layer colours (AN-19, 0xRRGGBB): the Base's, and the fixed set a new layer takes its colour from by its id (the order the
    // layers were made in), repeating after the last.
    constexpr std::uint32_t kBaseLayerColour = 0xA0A0A0;
    std::uint32_t defaultAnimLayerColour(std::uint32_t id);
    const std::vector<std::uint32_t>& animLayerColourSet();

    // A parameter's keys and expression on an animation layer (0: the base, Node::keyframes and Node::expression).
    const std::vector<jitnodes::Keyframe>& keysOnLayer(const jitnodes::Node& node, const std::string& name, std::uint32_t layer);
    const std::string& expressionOnLayer(const jitnodes::Node& node, const std::string& name, std::uint32_t layer);
    // The parameter of an edit node whose keys hold poses (jitnodes/graph/editNode.h), or that of a fill or stroke whose keys hold lists of
    // gradient stops (AppearanceNode::stopsKeyParam). It is keyed on the base only, whatever layer is active.
    bool isPoseParam(const jitnodes::Node& node, const std::string& name);
    // Keys of such a parameter with 0, 1, 2 ... as their values: what may be eased as other keys are.
    std::vector<jitnodes::Keyframe> posesByOrder(std::vector<jitnodes::Keyframe> keys);
    // Replaces them (empty keys on a layer remove the parameter from it; on the base they leave its value as it is).
    void setKeysOnLayer(jitnodes::Node& node, const std::string& name, std::uint32_t layer, std::vector<jitnodes::Keyframe> keys);
    // The layers a parameter has animation on, in the table's order, the base first when it has keys or an expression.
    std::vector<std::uint32_t> animatedLayersOf(const jitnodes::Network& network, const jitnodes::Node& node, const std::string& name);

    // A key copied from the timeline: the parameter it came from, its time after the earliest key copied, its value, interpolation and
    // bezier handles.
    // @reflect ignore=true
    struct KeyCopy {
        NodeRef node;
        std::string param;
        double offset = 0.0;   // seconds after the earliest key copied
        float value = 0.0f;
        jitnodes::KeyInterp interp = jitnodes::KeyInterp::linear;
        jitnodes::KeyTangent tangent = jitnodes::KeyTangent::free;
        float inSlope = 0.0f;
        float inInfluence = 1.0f / 3.0f;
        float outSlope = 0.0f;
        float outInfluence = 1.0f / 3.0f;
        std::uint32_t layer = 0;   // the animation layer it came from
        jitnodes::GeometryHandle pose;   // of a key of an edit node's poses, whose value is only the pose's number there
        std::string stops;               // of a key of a gradient's stops: the list
    };

    // New bezier handles for keys (GraphDocument::setGraphKeyHandles): the parts that are set change, the rest stay. Slopes in value
    // per second, influences 0..1 of the segment.
    // @reflect ignore=true
    struct KeyHandleEdit {
        std::optional<float> inSlope;
        std::optional<float> inInfluence;
        std::optional<float> outSlope;
        std::optional<float> outInfluence;
        std::optional<jitnodes::KeyTangent> tangent;
    };

    // GD-15: what a node added by hand is wired to, in its network: `from`'s output into its first input, or (when `into` is set) put into the
    // wire that feeds `into`'s input `input`: that wire's source into the new node's first input, the new node's output into that input.
    // A wire of a network is named the same way (`into`, `input`).
    // @reflect ignore=true
    struct GraphWiring {
        jitnodes::NodeId from = jitnodes::invalidNodeId;
        jitnodes::NodeId into = jitnodes::invalidNodeId;
        int input = -1;
        bool empty() const { return from == jitnodes::invalidNodeId && into == jitnodes::invalidNodeId; }
        bool isWire() const { return into != jitnodes::invalidNodeId; }
    };

    // The network inside a node when its nodes are the document's own; null for a node without one, and for an instance, which holds copies of
    // its definition's nodes.
    jitnodes::Network* contentsOf(jitnodes::Node& node);
    const jitnodes::Network* contentsOf(const jitnodes::Node& node);

    // What changed in the graph since a mark (GraphDocument::changesSince).
    // @reflect ignore=true
    struct GraphChanges {
        std::uint64_t mark = 0;        // to pass the next time
        bool everything = false;       // the mark is too old, or another graph's: read the whole graph again
        std::set<NodeRef> nodes;       // edited, added or removed (a removed one no longer exists), and the subnet nodes around them
        std::set<std::uint32_t> rewired;   // scopes in which nodes or wires were added or removed
    };

    struct ScrubTemplate;
    using ScrubTypes = std::map<std::string, std::vector<ScrubTemplate>>;   // as scrubtags.h declares it

    // A newui Document that owns a jitnodes Network and the one undo stack shared by graph and (in derived classes) other edits.
    // It knows nothing of sketch types, so it is testable alone.
    class GraphDocument : public newui::Document {
    public:
        GraphDocument();

        newui::UndoStack& undoStack() { return undoStack_; }
        // How many changes marked the document modified since it was made (graph edits, undo and redo, the document's own setup changes);
        // what keeps a copy of it (the autosave) compares it to tell whether there is anything new.
        std::uint64_t editCount() const { return editCount_; }
        // Fired after every change of the graph (an edit, undo or redo, a load that replaced it, a clear); what holds NodeRefs prunes them here.
        newui::Delegate<GraphDocument> onGraphChanged;
        // What changed since the mark an earlier call gave (0: everything), so that what shows the graph follows an edit without reading all of it.
        GraphChanges changesSince(std::uint64_t mark) const;
        // Fired after the time moved and the views were told (not an undo step).
        newui::Delegate<GraphDocument> onTimeMoved;
        // removeGraphNode(s) fires these around a delete that was accepted: beforeRemove with the nodes still in place (before the edit is
        // recorded), afterRemove once the step is recorded. Used to run the onDeleted events inside the delete's undo step.
        newui::Delegate<GraphDocument, const std::vector<NodeRef>&> beforeRemove;
        newui::Delegate<GraphDocument> afterRemove;
        // Fired by commitGraphEdit once the step is on the undo stack (not for undo or redo), with the step's description.
        newui::Delegate<GraphDocument, const std::string&> afterEdit;
        jitnodes::Network& network() { return *network_; }
        const jitnodes::Network& network() const { return *network_; }

        // What each node type offers the scrub HUD (scrubtags.h, a ScrubSet's effective entries), given by the editor; null: only the nodes'
        // own scrub tags. Kept across new, open and clear, as it belongs to the editor, not to the file.
        const ScrubTypes* scrubTypes() const { return scrubTypes_.get(); }
        void setScrubTypes(std::shared_ptr<const ScrubTypes> types) { scrubTypes_ = std::move(types); }

        // Scopes: the networks of the document. Scope 0 is the root; every subnet that holds nodes has one, named by the path of subnet ids from the root.
        // A scope number is never reused, so a NodeRef survives an undo that recreates its subnet under the same id.
        std::uint32_t scopeOf(const std::vector<jitnodes::NodeId>& path) const;
        std::uint32_t scopeOfSubnet(const NodeRef& subnet) const { return scopeOf(childPath(subnet)); }
        // The scope of a network of this document, interned when it has none yet; nothing for any other network.
        std::optional<std::uint32_t> scopeOfNetwork(const jitnodes::Network* network);
        std::uint32_t scopeCount() const { return std::uint32_t(scopePaths_.size()); }
        const std::vector<jitnodes::NodeId>& scopePath(std::uint32_t scope) const { return scopePaths_.at(scope); }
        // Null when a subnet on the path is gone.
        jitnodes::Network* findNetwork(std::uint32_t scope);
        const jitnodes::Network* findNetwork(std::uint32_t scope) const;
        jitnodes::Network& networkOf(std::uint32_t scope);
        const jitnodes::Network& networkOf(std::uint32_t scope) const;
        jitnodes::Node& node(const NodeRef& ref) { return networkOf(ref.scope).node(ref.id); }
        const jitnodes::Node& node(const NodeRef& ref) const { return networkOf(ref.scope).node(ref.id); }
        bool hasNode(const NodeRef& ref) const;
        // The scope a subnet node's contents live in.
        NodeRef parentOfScope(std::uint32_t scope) const;

        // Shapes are keyed by node uid (see docs/shape-structure.md). nodeOfUid finds a node anywhere in the document by its uid, nothing
        // (an invalid ref) when there is none. The index behind it is rebuilt when a lookup finds it stale, so it needs no upkeep.
        NodeRef nodeOfUid(std::uint32_t uid);
        // The node that made the shapes with this key: the last of shownUids. Invalid when the node is gone.
        NodeRef nodeForShapeKey(const std::string& key);
        // What every key of the shapes a node makes starts with: the uids of the subnets around it, then its own.
        std::string shapeKeyOf(const NodeRef& ref) const;
        // The uids a key is made of, the outermost subnet first and the generator last; empty for a key that does not parse.
        static std::vector<std::uint32_t> uidsOfShapeKey(const std::string& key);

        // Symbols (docs/architecture.md, "Symbols"). An instance is a shape object holding one InstanceNode; its definition is an object of the
        // root network tagged symbolTag. The nodes of a definition are in the document once: no ref leads into an instance's copy of them.
        // The InstanceNode in a shape object, or the node itself when it is one; kNoNode for anything else.
        NodeRef instanceNodeOf(const NodeRef& node) const;
        // The definition the instance shows; kNoNode when `node` is no instance or its definition is gone.
        NodeRef definitionOf(const NodeRef& node) const;
        // The instances being edited in place, outermost first: each but the first is in the definition of the one before. View state, not an
        // edit. While an instance is edited, the shapes drawn in it stand for the nodes of its definition, and the definition's place is the
        // instance's; it shows them at the document's time, whatever its own time settings say, so its keys are where the playhead is.
        const std::vector<NodeRef>& editedInstances() const { return editedInstances_; }
        void setEditedInstances(std::vector<NodeRef> objects);
        // What `node` is drawn in: the subnet around it, for a definition the instance being edited, kNoNode for another node of the root.
        NodeRef outerOf(const NodeRef& node) const;
        // uidsOfShapeKey as far as the canvas goes into the shape: up to the InstanceNode for a shape in an instance that is not being edited.
        std::vector<std::uint32_t> shownUids(const std::string& key);

        // Each of these is one undo step. New nodes go into `scope`.
        NodeRef addGraphNode(const std::string& type, const std::string& name = {}, std::uint32_t scope = 0);
        // GD-14: adds a node of `type` to `scope` placed at (x, y) in the graph view, wired as `wiring` says, all one undo step ("Add <type>").
        // A node that takes no input is added unwired (`wired` false; an insertion then leaves the wire as it was). Throws std::runtime_error
        // and changes nothing when the type is unknown, the document refuses (refuseGraphAdd: a locked layer or group; refuseGraphEdit on
        // the node an insertion rewires) or a wire would make a cycle.
        // An unwired Text node comes with the Glyphs node and the fill that show it; in a layer or group they are a new shape object, which is
        // what is returned.
        NodeRef addGraphNodeAt(const std::string& type, std::uint32_t scope, float x, float y, const std::string& name = {},
                               const GraphWiring& wiring = {}, bool* wired = nullptr);
        // GD-18: puts an existing node into a wire of its network (`wire` names it as wireAt does: `into`, `input`): the wire's source then
        // feeds the node's first input and the node's output feeds `into`'s input. One undo step ("Insert <name>"); when `before` is given the
        // step starts from it, so a drag that moved the node first undoes with the insertion. Throws std::runtime_error (changing nothing
        // since `before`) when refuseInsert does not allow it or a wire would make a cycle.
        void insertGraphNode(const NodeRef& node, const GraphWiring& wire, const jitnodes::GraphSnapshot* before = nullptr);
        // Why `node` cannot go into `wire`, or "" when it can: the node needs a first input that is not wired and an output that feeds
        // nothing, and must be neither end of the wire; the document must allow both nodes to be rewired (refuseGraphEdit).
        std::string refuseInsert(const NodeRef& node, const GraphWiring& wire) const;
        // The nodes as clipboard text (the jitnodes "jitnodes-nodes" document), connections between them kept. Nodes the document does not let
        // be copied are left out (`skipped` counts them); the text is empty when nothing was left. Nodes must be in `scope`.
        std::string copyGraphNodes(std::uint32_t scope, const std::vector<jitnodes::NodeId>& ids, std::size_t* skipped = nullptr) const;
        // Adds copies of the nodes in `text` to `scope` as one undo step, moved by `offset` in the editor when they have a layout position (so they
        // do not sit on the originals). Returns the new nodes. Text that is not a copy of nodes adds nothing and returns none; throws
        // std::runtime_error (and changes nothing) for a copy that cannot be pasted, such as an asset that is not installed or a node the
        // document refuses there (refuseGraphAdd).
        std::vector<NodeRef> pasteGraphNodes(const std::string& text, std::uint32_t scope, float offset = 30.0f);

        // Each of the three throws std::runtime_error when the document refuses it (see refuseGraphEdit), and changes nothing then.
        void removeGraphNode(const NodeRef& ref);
        // Deletes all of them as one undo step, named `description` ("Delete Node(s)" when empty); when the document refuses any of them, none
        // is deleted.
        void removeGraphNodes(const std::vector<NodeRef>& refs, const std::string& description = std::string());
        // Takes the wire that feeds input `oldIndex` of `oldTo` and feeds input `newIndex` of `newTo` with it instead: one undo step. The
        // nodes are in one scope.
        void moveGraphWire(const NodeRef& oldTo, int oldIndex, const NodeRef& newTo, int newIndex);
        // Both ends are in one scope.
        void connectGraphNodes(const NodeRef& from, const NodeRef& to, int inputIndex = 0);
        // Unwires input `inputIndex` of `to`; nothing happens (and no undo step is made) when it was not wired.
        void disconnectGraphNode(const NodeRef& to, int inputIndex);
        void setGraphParam(const NodeRef& ref, const std::string& name, float value);
        // Several float parameters of a node as one undo step.
        void setGraphFloats(const NodeRef& ref, const std::map<std::string, float>& values, const std::string& description);
        void setGraphString(const NodeRef& ref, const std::string& name, const std::string& value);
        void setGraphGeometry(const NodeRef& ref, const std::string& name, jitnodes::GeometryHandle geometry);
        void renameGraphNode(const NodeRef& ref, const std::string& name);
        // Replaces the node's tags as one undo step (nothing happens, and no step is made, when they are the same). Throws std::runtime_error
        // when the document refuses (see refuseTagEdit).
        void setGraphTags(const NodeRef& ref, const std::vector<std::string>& tags);
        // The node's tags and the tags a person added to its float parameters (jitnodes::Node::userParamTags; a parameter left out of
        // `paramTags` has none afterwards; the declared ones stay), as one undo step. Throws std::runtime_error for an unknown parameter or when
        // the document refuses the node tags.
        void setGraphTags(const NodeRef& ref, const std::vector<std::string>& tags, const std::map<std::string, std::vector<std::string>>& paramTags);
        // One parameter's added tags, as one undo step.
        void setGraphParamTags(const NodeRef& ref, const std::string& param, const std::vector<std::string>& tags);
        // Whether promoteRamp can work on this ramp: the node is inside a subnet (not a locked asset) and the ramp does not follow one yet.
        bool canPromoteRamp(const NodeRef& ref, const std::string& name) const;
        // Gives the subnet around the node a ramp with this ramp's curve and makes this one follow it (`parent.<new name>`), as one undo
        // step. The new name is `name`, numbered when the subnet already has it, and is returned. Throws std::runtime_error when it cannot.
        std::string promoteRamp(const NodeRef& ref, const std::string& name);
        // Gives a float parameter an expression (empty text clears it, back to its stored value) as one undo step. Returns the parser's message
        // when the expression is not valid, and changes nothing then.
        std::string setGraphExpression(const NodeRef& ref, const std::string& name, const std::string& expression);

        // The key edits named by a parameter (setGraphKey to removeGraphKeys) work on the active animation layer: a layer's keys hold its own
        // values, and setGraphKey's `value` is what the parameter shows (written as writeGraphFloat writes). Those named by KeyRef work on
        // each key's own layer. Keys on a locked layer are refused (LayerRefusal, nothing changed).
        // Keys a float parameter at the current time with `value` (making it keyed if it was not); one undo step. Editing a keyed parameter
        // (setGraphParam, setGraphFloatLive) does the same. Removing the last key leaves the parameter a plain number at the value it had.
        void setGraphKey(const NodeRef& ref, const std::string& name, float value);
        void removeGraphKey(const NodeRef& ref, const std::string& name);
        bool hasKeyAtTime(const NodeRef& ref, const std::string& name) const;
        // What a key diamond does: removes the key at the current time, or keys the parameter there with the value it has now; one undo
        // step. Nothing happens to a parameter driven by an expression.
        void toggleGraphKey(const NodeRef& ref, const std::string& name);
        // A float parameter of a node, for the edits of many parameters at once.
        using ParamRef = std::pair<NodeRef, std::string>;
        // Keys each parameter at the current time with the value it has there, as one undo step (none when nothing was keyed). A parameter
        // driven by an expression, or that is already keyed at this time, is left as it is. Returns how many were keyed.
        std::size_t keyGraphParams(const std::vector<ParamRef>& params, const std::string& description);
        // The same without the undo step, for an edit that records one step around more than this (see commitGraphEdit).
        std::size_t keyGraphParamsLive(const std::vector<ParamRef>& params);
        // Removes each parameter's key at the current time, as one undo step (none when there was no such key), as removeGraphKey does.
        // Returns how many keys went.
        std::size_t removeGraphKeys(const std::vector<ParamRef>& params, const std::string& description);

        // Moves and scales keys (any time, not only the current one): each key's new time is pivot + (time - pivot) * factor + offset
        // (seconds), put on the nearest whole frame of the document's frame rate. A key that lands where a key that is not moving is
        // replaces it; moved keys that land on one frame keep the one that was later. One undo step (none when nothing moved); returns
        // where the keys are now, in the same order (a key that was not found keeps its old time).
        std::vector<KeyRef> retimeGraphKeys(const std::vector<KeyRef>& keys, double offset, double factor, double pivot, const std::string& description);
        // Removes these keys as one undo step; a parameter's last key leaves it a plain number at the value it had. Returns how many went.
        std::size_t deleteGraphKeys(const std::vector<KeyRef>& keys, const std::string& description);
        // Sets how the segment after each key is interpolated, as one undo step; returns how many keys changed. Bezier keeps each
        // segment's shape (jitnodes::makeBezier), so its handles start where the curve already was.
        std::size_t setGraphKeyInterp(const std::vector<KeyRef>& keys, jitnodes::KeyInterp interp, const std::string& description);
        // Eases into (easeIn) and / or out of (easeOut) each key: the segments on that side become bezier and the key's handle there goes
        // flat with this influence (jitnodes::easeKey). One undo step; returns how many keys changed.
        std::size_t easeGraphKeys(const std::vector<KeyRef>& keys, bool easeIn, bool easeOut, float influence, const std::string& description);
        // Sets these keys' handles (and tangent mode) as one undo step; returns how many keys changed. Making a key automatic also makes
        // the segments on both sides of it bezier, so its worked-out slopes show.
        std::size_t setGraphKeyHandles(const std::vector<KeyRef>& keys, const KeyHandleEdit& edit, const std::string& description);
        // The keys that exist of these, as copies timed from the earliest of them (in time order).
        std::vector<KeyCopy> copyGraphKeys(const std::vector<KeyRef>& keys) const;
        // Puts copied keys back on the parameters they came from, the earliest at `at` (seconds), each on the nearest whole frame; a
        // key already there takes the copy's value and interpolation. A parameter whose node is gone, or that an expression drives, is
        // left out. One undo step (none when nothing was pasted); returns the keys pasted.
        std::vector<KeyRef> pasteGraphKeys(const std::vector<KeyCopy>& keys, double at, const std::string& description);
        // Gives a parameter `value` over frames first..last (both included, whole frames of the document's rate), as typing over cells of
        // the Xsheet does; one undo step (none when nothing changed). Held: one held (constant) key at `first`, the keys inside the run go,
        // and a key at last + 1 keeps what followed (the value and ease it had there) unless a key is there already or it would hold the
        // same value. Not held: a key at every frame of the run (one already there keeps its ease, a new one takes the ease of the key before
        // it, linear without one). An expression on the parameter is replaced, as any typed number replaces it. Throws
        // std::invalid_argument for last < first or a parameter the node does not have.
        // On an animation layer (`layer`, the Xsheet column's) the values are the layer's own; a locked layer refuses (LayerRefusal).
        bool setGraphExposure(const NodeRef& ref, const std::string& name, int first, int last, float value, bool held, const std::string& description,
                              std::uint32_t layer = 0);
        // What setGraphExposure does to one parameter's keys; `plain` is the parameter's value when it has no keys.
        static std::vector<jitnodes::Keyframe> exposeKeyframes(const std::vector<jitnodes::Keyframe>& keys, double fps, int first, int last, float value,
                                                               bool held, float plain);
        // One step of a key drag (no undo step; the drag records it with commitGraphEdit): replaces a parameter's keys.
        void setGraphKeyframesLive(const NodeRef& ref, const std::string& name, std::vector<jitnodes::Keyframe> keys, std::uint32_t layer = 0);
        // What retimeGraphKeys does to one parameter's keys: `moving` are the times (seconds) of the keys that move, `fps` the frame rate.
        // Returns the new keys, sorted by time, and in `moved` where each moving key went (same order as `moving`).
        static std::vector<jitnodes::Keyframe> retimeKeyframes(const std::vector<jitnodes::Keyframe>& keys, const std::vector<double>& moving, double offset,
                                                               double factor, double pivot, double fps, std::vector<double>* moved = nullptr);

        // Auto-key: while it is on, an edit of a float parameter that is not keyed (setGraphParam, setGraphFloats, setGraphFloatLive) keys it
        // at the current time instead of changing its stored value. Those edits also replace an expression that drives the parameter. A
        // working choice: never saved, no undo step, and kept when another document is opened.
        bool autoKey() const { return autoKey_; }
        void setAutoKey(bool on);
        // Fired after setAutoKey changed it.
        newui::Delegate<GraphDocument> onAutoKeyChanged;

        // Animation layers (AN-18; jitnodes' table on the root network, docs/architecture.md "Animation layers"). Each change is one undo
        // step; an id that is not in the table throws std::runtime_error (0, the base, is not a row). Edits that change nothing make no step.
        const std::vector<jitnodes::AnimLayer>& animLayers() const { return network_->animLayers(); }
        const jitnodes::AnimLayer* findAnimLayer(std::uint32_t id) const { return network_->findAnimLayer(id); }
        // The layer's name, "Base" for 0.
        std::string animLayerName(std::uint32_t id) const;
        // Adds a layer at the top (the name made unique) and returns its id. It does not become the active layer.
        std::uint32_t addAnimLayer(const std::string& name, jitnodes::AnimLayerMode mode = jitnodes::AnimLayerMode::automatic);
        // AN-19: a new layer directly above `below` (0: at the bottom, above the Base) that becomes the active layer, as one undo step.
        std::uint32_t addAnimLayerAbove(std::uint32_t below, const std::string& name);
        // Removes the layer and every parameter's animation on it; when it was the active layer the base is.
        void removeAnimLayer(std::uint32_t id);
        void renameAnimLayer(std::uint32_t id, const std::string& name);
        // To `index` in the table, bottom first.
        void moveAnimLayer(std::uint32_t id, int index);
        // Where keys go; 0 is the base.
        std::uint32_t activeAnimLayer() const { return network_->activeAnimLayer(); }
        void setActiveAnimLayer(std::uint32_t id);
        void setAnimLayerMode(std::uint32_t id, jitnodes::AnimLayerMode mode);
        // The weight (kept within 0..1) as a parameter is written: a key at the current time when the weight is keyed or auto-key is on,
        // otherwise the plain weight.
        void setAnimLayerWeight(std::uint32_t id, float weight);
        // A key of the weight at the current time, whether it was keyed or not.
        void keyAnimLayerWeight(std::uint32_t id, float weight);
        // The weight's keys (empty: back to the plain weight).
        void setAnimLayerWeightKeys(std::uint32_t id, std::vector<jitnodes::Keyframe> keys);
        void setAnimLayerMuted(std::uint32_t id, bool muted);
        void setAnimLayerSolo(std::uint32_t id, bool solo);
        // A locked layer takes no keys: writes into it are refused (LayerRefusal), and so are key edits on it.
        void setAnimLayerLocked(std::uint32_t id, bool locked);
        // The colour the editor shows the layer in, 0xRRGGBB: the one it was given, else the fixed set's colour for its id (layers made
        // before colours were kept); kBaseLayerColour for 0.
        std::uint32_t animLayerColour(std::uint32_t id) const;
        void setAnimLayerColour(std::uint32_t id, std::uint32_t colour);
        // A copy of the layer directly above it ("Walk copy", the next colour of the set) with every parameter's animation on it; returns
        // its id. It does not become the active layer.
        std::uint32_t duplicateAnimLayer(std::uint32_t id);
        // Every key on the layer, of every node in the document (the weight's keys are not parameter keys and are left out); none for the
        // Base (0).
        std::vector<KeyRef> animLayerKeys(std::uint32_t id) const;
        // SketchDocument::mergeAnimLayer folds a layer into the one below.

        // Root-scope shortcuts for code that only deals with the document's top graph; code that can meet a node inside a subnet uses the NodeRef forms.
        void removeGraphNode(jitnodes::NodeId id) { removeGraphNode(NodeRef(id)); }
        void connectGraphNodes(jitnodes::NodeId from, jitnodes::NodeId to, int inputIndex = 0) { connectGraphNodes(NodeRef(from), NodeRef(to), inputIndex); }
        void setGraphParam(jitnodes::NodeId id, const std::string& name, float value) { setGraphParam(NodeRef(id), name, value); }
        void setGraphFloats(jitnodes::NodeId id, const std::map<std::string, float>& values, const std::string& description) { setGraphFloats(NodeRef(id), values, description); }
        void setGraphString(jitnodes::NodeId id, const std::string& name, const std::string& value) { setGraphString(NodeRef(id), name, value); }
        void setGraphGeometry(jitnodes::NodeId id, const std::string& name, jitnodes::GeometryHandle geometry) { setGraphGeometry(NodeRef(id), name, std::move(geometry)); }
        void renameGraphNode(jitnodes::NodeId id, const std::string& name) { renameGraphNode(NodeRef(id), name); }
        std::string setGraphExpression(jitnodes::NodeId id, const std::string& name, const std::string& expression) { return setGraphExpression(NodeRef(id), name, expression); }
        void setGraphKey(jitnodes::NodeId id, const std::string& name, float value) { setGraphKey(NodeRef(id), name, value); }
        void removeGraphKey(jitnodes::NodeId id, const std::string& name) { removeGraphKey(NodeRef(id), name); }
        bool hasKeyAtTime(jitnodes::NodeId id, const std::string& name) const { return hasKeyAtTime(NodeRef(id), name); }
        bool setGraphFloatLive(jitnodes::NodeId id, const std::string& name, float value) { return setGraphFloatLive(NodeRef(id), name, value); }
        jitnodes::GeometryHandle cook(jitnodes::NodeId id) { return cook(NodeRef(id)); }

        // The time (seconds) expressions and keys are evaluated at. Moving it is not an undo step; everything that depends on it follows.
        double time() const { return network_->time(); }
        void setTime(double seconds);

        // For a drag: edit the network directly, then record the finished edit from the snapshot taken first.
        // Only the nodes edited since the previous snapshot are written out again; the rest share its text.
        jitnodes::GraphSnapshot snapshotGraph() const;
        void commitGraphEdit(const jitnodes::GraphSnapshot& before, const std::string& description);
        // One step of such a drag: sets the parameter and lets everything that depends on the graph follow, without an undo step. When the
        // active animation layer cannot take it (refuseGraphFloat) it fires onLayerRefused, writes nothing and returns false; it does not
        // throw, so a drag goes on.
        bool setGraphFloatLive(const NodeRef& ref, const std::string& name, float value);
        // Sets the gradient stops of a fill or stroke node without an undo step: the key at the current time when they are keyed or auto-key is
        // on, else the one list. Throws std::runtime_error for another node.
        void setGradientStopsLive(const NodeRef& ref, const Gradient::Stops& stops);
        // Makes the paint of a fill or stroke node this gradient (Kind::Solid: its colour again), writing what differs as setGraphFloatLive
        // does. Throws as that and writeGraphFloat do.
        void writeGradient(const NodeRef& ref, const Gradient& gradient);
        // Writes the parameter as setGraphFloatLive does (a key at the current time when it is keyed or auto-key is on; an expression is
        // replaced) but fires nothing: for several writes between snapshotGraph and commitGraphEdit, or before one graphChanged.
        // Where it goes (docs/architecture.md, "Animation layers"): with auto-key on, or when the parameter is already animated on the
        // active layer, into the active layer as a key at the current time with the value that makes the parameter show `value`
        // (jitnodes::Network::layerValueFor); otherwise into the base as above. When the layer it goes to cannot take it
        // (refuseGraphFloat) it fires onLayerRefused and throws LayerRefusal, and writes nothing.
        void writeGraphFloat(const NodeRef& ref, const std::string& name, float value);
        // The animation layer writeGraphFloat would write the parameter into now (0: the base); `key` true for an explicit key, which
        // always goes to the active layer.
        std::uint32_t editLayerOf(const NodeRef& ref, const std::string& name, bool key = false) const;
        // Why writeGraphFloat would refuse `value` now, "" when it would take it: the layer it goes to is locked, muted or not soloed, its
        // weight is 0 here, its mode cannot reach the value, or a layer above it animates the parameter too. Fires nothing.
        std::string refuseGraphFloat(const NodeRef& ref, const std::string& name, float value);
        // Fires onLayerRefused with `message` and throws LayerRefusal with it.
        [[noreturn]] void refuseLayerWrite(const std::string& message);
        // Fired when a write or key edit is refused by the animation layers, with the reason (before LayerRefusal is thrown, or before an
        // edit session gives up on it). The editor shows it as a hint and logs it.
        newui::Delegate<GraphDocument, const std::string&> onLayerRefused;
        // Fired after an edit's undo step when the edit left keys or an expression on a colour row tied to a swatch: commitGraphEdit
        // untied the row in that same step (swatchlinks::untie). The message names the rows; the editor shows it as a hint.
        newui::Delegate<GraphDocument, const std::string&> onSwatchUntied;
        // Fired after an edit's undo step when the edit (a group, an ungroup, a move into another layer or group, a paste) rewrote parameter
        // paths so they still read the same nodes. The message lists them; the editor logs it.
        newui::Delegate<GraphDocument, const std::string&> onPathsRewritten;
        // Fired after an edit's undo step when settleGraphEdit had something to say (overrides that went); the editor shows it as a hint.
        newui::Delegate<GraphDocument, const std::string&> onEditNote;
        // The same for a string parameter (a ramp being dragged in the ramp editor).
        void setGraphStringLive(const NodeRef& ref, const std::string& name, const std::string& value);

        // One step of a node drag in the graph view: places these nodes of `scope` (editor positions only, nothing is cooked) without an undo
        // step. The view records the finished drag with commitGraphEdit("Move Node") from the snapshot it took before the first step.
        void setGraphPositionsLive(std::uint32_t scope, const std::map<jitnodes::NodeId, std::pair<float, float>>& positions);

        // Makes the graph match `target` with no undo step, for derived documents that fold graph changes into their own steps.
        void restoreGraph(const jitnodes::GraphSnapshot& target);

        virtual jitnodes::GeometryHandle cook(const NodeRef& ref) { return networkOf(ref.scope).cook(ref.id); }

        std::string graphToText() const { return jitnodes::saveNetwork(*network_, true, true); }
        // Leaves the current graph untouched and returns false when the text is not a valid graph.
        bool graphFromText(const std::string& text);
        // For a loader that replaced the network itself (jitnodes::loadNetworkValue on network()): refreshes what depends on the graph, as
        // graphFromText does after it loads.
        void graphReplaced() { graphChanged(); }

    protected:
        // Empties the graph and lets go of what was kept of it, but for the undo steps. Fires nothing.
        void clearGraph();
        // Says which graph this is among all that are open anywhere: another number after clearGraph and takeGraph.
        std::uint64_t graphToken() const { return graphToken_; }
        void renewGraphToken();
        // Replaces the graph with that of `from`, which is left empty, and takes over its last snapshot. Fires nothing.
        void takeGraph(GraphDocument& from);
        // Why the document will not delete `node` (`removing`) or change what feeds it (not `removing`); empty when it is allowed. A derived
        // document protects the nodes it relies on.
        virtual std::string refuseGraphEdit(const NodeRef& node, bool removing) const {
            (void)node;
            (void)removing;
            return {};
        }
        // Why the document will not delete these nodes together; empty when it is allowed. By default the first refusal of refuseGraphEdit.
        virtual std::string refuseGraphRemoval(const std::vector<NodeRef>& nodes) const;
        // `node` is about to be deleted, inside the undo step: a derived document joins again what its going would part.
        virtual void mendBeforeRemoval(const NodeRef& node) { (void)node; }
        // Sets a string parameter and what goes along with it (mendAfterString), without a step or an event.
        void writeString(const NodeRef& ref, const std::string& name, const std::string& value);
        // A string parameter was set to something else than `before`; still part of the edit that set it.
        virtual void mendAfterString(const NodeRef& node, const std::string& name, const std::string& before) {
            (void)node;
            (void)name;
            (void)before;
        }
        // The node has a new name or label; still part of the edit that gave it one.
        virtual void mendAfterRename(const NodeRef& node, const std::string& oldName, const std::string& oldLabel) {
            (void)node;
            (void)oldName;
            (void)oldLabel;
        }
        // Why the document will not add a node of `type` to `scope`; empty when it is allowed.
        virtual std::string refuseGraphAdd(std::uint32_t scope, const std::string& type) const {
            (void)scope;
            (void)type;
            return {};
        }
        // Adds Text, Glyphs and Fill, wired, to `scope` (addGraphNodeAt), without an undo step: the new shape object, or the Text node where
        // `scope` is no layer's or group's.
        jitnodes::NodeId addTextChain(std::uint32_t scope, float x, float y, const std::string& name);
        // The name a node of `type` added to `scope` without one gets; empty for the network's own default (the type's name, numbered).
        virtual std::string defaultNodeName(std::uint32_t scope, const std::string& type) const {
            (void)scope;
            (void)type;
            return {};
        }
        // Why the document will not copy `node` to the clipboard (a node it relies on cannot exist twice); empty when it is allowed.
        virtual std::string refuseGraphCopy(const NodeRef& node) const {
            (void)node;
            return {};
        }
        // Why the document will not give `node` these tags; empty when it is allowed. A derived document protects the tags it relies on.
        virtual std::string refuseTagEdit(const NodeRef& node, const std::vector<std::string>& tags) const {
            (void)node;
            (void)tags;
            return {};
        }
    public:
        // Whether `tag` is one the program keeps on a node for itself, which an editor leaves out of what it lets a person type; with `param`,
        // a tag of that parameter.
        virtual bool isInternalTag(const NodeRef& node, const std::string& tag, const std::string& param = std::string()) const;

    protected:
        // An edit is about to be recorded: a derived document brings in line what follows from it, in the same step. `since` is the graph's
        // touchRevision before the edit. Returns what a person should be told, usually nothing.
        virtual std::string settleGraphEdit(std::uint64_t since) {
            (void)since;
            return {};
        }
        // The graph changed (an edit, undo or redo); derived documents refresh what depends on it.
        virtual void graphChanged();
        // The time moved. `graphAffected`: some node depends on time, so the views are updated; derived documents refresh what else shows
        // time-dependent values.
        virtual void timeChanged(bool graphAffected);

        // A document of only a graph is saved as the graph text; derived documents with another format override these.
        bool readFromFile(const std::string& path) override;
        bool writeToFile(const std::string& path) override;

        newui::UndoStack undoStack_;
        void countEdit() { ++editCount_; }

    private:
        std::uint64_t editCount_ = 0;
        // Runs `edit` on each key's parameter list (with the key's index in it); the lists it reports changed are stored, all as one undo
        // step. Returns how many keys changed.
        std::size_t editGraphKeys(const std::vector<KeyRef>& keys, const std::string& description,
                                  const std::function<bool(std::vector<jitnodes::Keyframe>&, std::size_t)>& edit);
        // refuseLayerWrite when any of the layers is locked.
        void refuseLockedLayers(const std::vector<std::uint32_t>& layers);
        void refuseLockedKeys(const std::vector<KeyRef>& keys);
        // One undo step around a change of the layer table.
        void editAnimLayers(const std::string& description, const std::function<void(jitnodes::Network&)>& edit);
        void collectChanges(const jitnodes::Network& net, std::uint32_t scope, std::uint64_t mark, GraphChanges& changes) const;
        void indexUids(jitnodes::Network& net, std::vector<jitnodes::NodeId>& path);
        static bool findPath(const jitnodes::Network& from, const jitnodes::Network* target, std::vector<jitnodes::NodeId>& path);
        std::unordered_map<std::uint32_t, NodeRef> uidIndex_;
        // The uids of the instance nodes; one that is gone may still be in it.
        const std::unordered_set<std::uint32_t>& instanceUids();
        void indexInstances(const jitnodes::Network& net);
        std::unordered_set<std::uint32_t> instanceUids_;
        std::uint64_t instancesMark_ = 0;
        std::vector<NodeRef> editedInstances_;
        std::uint64_t graphToken_ = 0;
        std::vector<jitnodes::NodeId> childPath(const NodeRef& subnet) const;
        // Mutable: interning a scope (scopeOf) changes no node and no NodeRef already handed out.
        mutable std::vector<std::vector<jitnodes::NodeId>> scopePaths_{std::vector<jitnodes::NodeId>{}};
        mutable std::map<std::vector<jitnodes::NodeId>, std::uint32_t> scopeIndex_{{std::vector<jitnodes::NodeId>{}, 0}};

        // One thread: documents are created freely (clipboard, symbols) and live shapes are small. Held by pointer so documents stay movable.
        std::unique_ptr<jitnodes::Network> network_ = std::make_unique<jitnodes::Network>(1);
        mutable std::shared_ptr<const jitnodes::GraphSnapshot> lastSnapshot_;   // the base snapshotGraph() reuses the text of; a node's revision is process-unique, so a replaced network cannot match it
        bool autoKey_ = false;
        std::shared_ptr<const ScrubTypes> scrubTypes_;
    };

}
