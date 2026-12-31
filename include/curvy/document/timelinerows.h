#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/animation.h>

#include <newui/models.h>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;
    class SelectionModel;

    // @reflect ignore=true
    // Instance is an instance of a symbol with a length, showing where it loops or ends (shown only).
    // Weights is the "Layer weights" group, Weight one animation layer's keyed weight in it (shown only; its keys are not picked).
    enum class TimelineRowKind { Document, Layer, Group, Camera, Artboard, Param, Weights, Weight, Instance };

    // A row that opens and closes over its parameters.
    inline bool opensOverParams(TimelineRowKind kind) {
        return kind == TimelineRowKind::Layer || kind == TimelineRowKind::Group || kind == TimelineRowKind::Camera || kind == TimelineRowKind::Artboard;
    }

    // The label colour (0xRRGGBB) of a layer, group, camera or artboard: it goes by the node's uid, so it stays while others come and go.
    std::uint32_t labelColourOf(const jitnodes::Node& node);

    // Which objects the timeline lists: those of the selection (with the layers and groups around them), or every one.
    // @reflect ignore=true
    enum class TimelineScope { Selected, All };

    // One key of a parameter row, at a frame of the document's frame rate.
    // @reflect ignore=true
    struct TimelineKey {
        double frame = 0.0;
        double time = 0.0;   // seconds, as the parameter stores it (what names the key, see KeyRef)
        float value = 0.0f;
        jitnodes::KeyInterp interp = jitnodes::KeyInterp::linear;
    };

    // A row of the timeline (docs/timeline-research.md, "Owner's decision"): the document, a layer or group (a summary of the keys under
    // it), or one animated float parameter of a node inside an object.
    // @reflect ignore=true
    struct TimelineRow {
        TimelineRowKind kind = TimelineRowKind::Param;
        int depth = 0;
        std::string label;
        NodeRef object;                  // the layer, group, camera or artboard the row is, or holds the parameter; kNoNode for the document
        NodeRef node;                    // a parameter row's node
        std::string param;               // a parameter row's float parameter
        std::uint32_t layer = 0;         // the animation layer whose keys (or expression) a parameter row shows; 0 the base
        bool open = true;               // a layer or group twirled open
        std::uint32_t colour = 0;        // a layer or group's label colour, 0xRRGGBB
        std::uint32_t layerColour = 0;   // the animation layer's colour (a row on a layer, a weight row), 0xRRGGBB; 0 on the base
        bool muted = false;              // the animation layer is muted
        std::vector<double> keyFrames;   // the frames that hold a key: a parameter's own, or (summary rows) every key under the row
        std::vector<TimelineKey> keys;   // a parameter row's keys
        std::vector<jitnodes::Keyframe> keyframes;   // the same keys as the parameter stores them (handles included), for Curves
        std::string expression;          // a parameter driven by an expression (no keys then)
        std::vector<std::pair<double, float>> samples;   // an expression's value at frames of the range, (frame, value), for Curves
        bool poses = false;             // the poses of an edit node: the keys' values count them from 1, and there is no curve
        bool loops = false;              // an instance row: it runs over and over, else once
        std::vector<double> starts;      // the frames of the range where a loop starts
        std::optional<double> begins, ends;   // of playing once; the last frame is held after it
        bool stepped = false;           // every key holds its value (constant interpolation): drawn as exposure cells
    };

    // What a row's header shows at the current time: a parameter's value (or its expression) and its key mark.
    // @reflect ignore=true
    struct TimelineRowValue {
        std::string text;
        // KeyState as an int (0 not keyed, 1 between keys, 2 on a key); -1 when the row has no mark (not a parameter, or an expression).
        int keyState = -1;
    };

    // The rows of the timeline, built from the document's layers and groups and the animated parameters inside them. Parameter rows list
    // every float parameter with keys or an expression, of the object's own node and the nodes in its network (not those of the groups
    // inside it, which have their own rows): one row for the base when it is animated and one per animation layer that animates the
    // parameter, in the table's order ("Move X [Walk]"); each shows that layer's keys and the value the parameter shows. Layers come
    // front first, as on the canvas; after them a "Layer weights" group with a row per animation layer whose weight is keyed (every
    // scope lists it). With TimelineScope::Selected and something
    // selected, only the objects the selection is in (and the layers and groups around and inside them) are listed; with nothing
    // selected every object is. EX-25: the cameras and the animated artboards come before the layers, each over its animated parameters; one
    // that is selected is listed as an object is (an artboard only when it is animated). A closed object keeps its summary row and hides what is under it. rebuild() reads the document again.
    // @reflect ignore=true
    class TimelineRowModel : public newui::Model {
    public:
        TimelineRowModel(SketchDocument& document, const SelectionModel& selection);

        void rebuild();
        const std::vector<TimelineRow>& rows() const { return rows_; }
        std::size_t size() const override { return rows_.size(); }
        bool empty() const override { return rows_.empty(); }
        // One per row, at the document's current time (rows whose node is gone get an empty value).
        std::vector<TimelineRowValue> values();
        // The keys a row stands for: a parameter's own, or every key of every parameter under a layer, group or the document (closed
        // ones too). With `frame`, only those on that frame. An expression row has none.
        std::vector<KeyRef> keysOf(const TimelineRow& row, std::optional<double> frame = std::nullopt);
        // Whether the key still exists (a selection is pruned with it after an edit or undo).
        bool hasKey(const KeyRef& key) const;

        TimelineScope scope() const { return scope_; }
        void setScope(TimelineScope scope);
        // Pinned, the Selected scope keeps the objects the selection was in when it was pinned instead of following the selection
        // (those that are gone drop out; when none is left every object is listed).
        bool isPinned() const { return pinned_.has_value(); }
        std::set<NodeRef> pinnedObjects() const { return pinned_.value_or(std::set<NodeRef>()); }
        void setPinned(bool pinned);
        // The objects that pinning now would keep.
        std::set<NodeRef> selectedObjects() const;
        bool isOpen(const NodeRef& object) const { return closed_.count(object) == 0; }
        void setOpen(const NodeRef& object, bool open);

        // What a parameter is called on a row: the Transform panel's caption for a transform's own parameters ("Move X"), else the name.
        static std::string captionOf(const std::string& param);

    private:
        // Brings animated_ and children_ up to date with the graph, reading only what changed since the last time.
        void readChanges();
        void readAnimated(const NodeRef& ref);
        void readAllAnimated(const jitnodes::Network& network, std::uint32_t scope);
        // The layers and groups directly in `parent` (kNoNode: the document), as SketchDocument::childrenOf.
        const std::vector<NodeRef>& childrenOf(const NodeRef& parent);
        void groupAnimated();
        // document_.instanceCycle, kept until the instance or its symbol changes.
        const SketchDocument::InstanceCycle& cycleOf(const NodeRef& instance, const FrameRange& range);
        void addObject(const NodeRef& object, int depth, const std::set<NodeRef>& shown);
        // An instance row for each instance directly in `object`; in the Selected scope only for the selected ones when there are any.
        void addInstanceRows(const NodeRef& object, int depth, std::uint32_t colour);
        std::vector<TimelineRow> paramRowsOf(const NodeRef& object, int depth, bool sample = false);
        std::vector<std::pair<double, float>> sampleExpression(const NodeRef& node, const std::string& param);
        std::vector<double> keyFramesUnder(const NodeRef& object);
        void addWeightRows();
        // The cameras and the animated artboards; only those of `selected` when it is not empty.
        void addSheetRows(const std::set<NodeRef>& selected);
        std::vector<NodeRef> sheets() const;
        bool isSheet(const NodeRef& node) const;

        SketchDocument& document_;
        const SelectionModel& selection_;
        TimelineScope scope_ = TimelineScope::Selected;
        std::optional<std::set<NodeRef>> pinned_;
        std::set<NodeRef> closed_;
        std::vector<TimelineRow> rows_;
        std::uint64_t mark_ = 0;                            // GraphDocument::changesSince
        std::set<NodeRef> instances_;                       // every instance node
        std::map<NodeRef, std::vector<NodeRef>> instancesIn_;  // the instances directly in each layer, group and symbol
        struct KeptCycle {
            NodeRef symbol;
            SketchDocument::InstanceCycle cycle;
        };
        std::map<NodeRef, KeptCycle> cycles_;               // by instance, for cyclesRange_ and cyclesFps_
        FrameRange cyclesRange_;
        double cyclesFps_ = 0.0;
        std::set<NodeRef> animated_;                        // every node with an animated float parameter
        std::map<NodeRef, std::vector<NodeRef>> animatedIn_;   // those of each layer and group (not in the groups inside it), as they are listed
        std::map<NodeRef, std::vector<NodeRef>> children_;  // childrenOf, as far as asked since the wiring last changed
    };

}
