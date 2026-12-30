#pragma once

#include "curvy/document/graphdocument.h"
#include "curvy/document/noderef.h"
#include "curvy/document/transformtarget.h"

#include <newui/delegate.h>
#include <newui/models.h>

#include <cstddef>
#include <set>
#include <vector>

namespace curvy {

    // The anchors selected on one shape. `node` is what the shape's chain starts with (a path's geometry node, a live shape's generator);
    // the anchors are named by number (PathPoints).
    // @reflect ignore=true
    struct PointSelection {
        NodeRef node;
        std::set<std::size_t> anchors;

        bool operator==(const PointSelection& other) const { return node == other.node && anchors == other.anchors; }
    };

    // What is selected in the document, shared by every view of it (the graph view, the canvas, the panels): a list of nodes, one of them the
    // primary, and what the primary means in the graph (the object it belongs to, its fill, its stroke ...). A view only turns its own input into
    // NodeRefs and calls set/add/toggle; it repaints from onChanged, so a pick in one view shows in the others. The model reads the graph and never
    // edits it. Nodes that are deleted (or whose edit is undone away) leave the selection when the document fires onGraphChanged.
    // A model may outlive its document: document() is then null and nothing more can be selected.
    // @reflect ignore=true
    class SelectionModel : public newui::Model {
    public:
        SelectionModel() = default;
        explicit SelectionModel(GraphDocument* document) { setDocument(document); }
        SelectionModel(const SelectionModel&) = delete;
        SelectionModel& operator=(const SelectionModel&) = delete;

        // Clears the selection (silently when it was empty, onChanged otherwise).
        void setDocument(GraphDocument* document);
        GraphDocument* document() const { return document_; }

        const std::vector<NodeRef>& items() const { return items_; }
        // The one the panels show; kNoNode when nothing is selected.
        const NodeRef& primary() const { return primary_; }
        bool empty() const override { return items_.empty(); }
        std::size_t size() const override { return items_.size(); }
        bool contains(const NodeRef& node) const;

        // Deselects everything (onChanged when something was selected).
        void clear() override;
        // Each returns whether the selection changed, and fires onChanged once when it did. An invalid or unknown node is not selected.
        bool set(const NodeRef& node);                      // just this one (an invalid ref clears)
        bool add(const NodeRef& node);                      // joins the selection and becomes the primary
        bool addAll(const std::vector<NodeRef>& nodes);     // a marquee: the last new one becomes the primary
        bool remove(const NodeRef& node);
        bool toggle(const NodeRef& node);
        bool setPrimary(const NodeRef& node);               // must already be selected; the selection itself stays
        bool replace(const std::vector<NodeRef>& nodes);    // the last one is the primary; unknown nodes are skipped
        // Selects the node that made the shapes with this key (what a click on the canvas hands over; see CanvasView::shapeAt). A key that
        // names no node clears the selection, unless `additive`, which then changes nothing; additive joins the selection like add().
        bool selectShapeKey(const std::string& key, bool additive = false);
        // A marquee or a select-by result: the nodes that made these shapes, combined with the selection. Replace with no shapes clears;
        // Add joins (the last new one becomes the primary); Subtract removes them. One onChanged at most.
        enum class Combine { Replace, Add, Subtract };
        bool selectShapeKeys(const std::vector<std::string>& keys, Combine how);
        // The same combine rules for nodes the caller already chose (the canvas picks them with pickShapeKey).
        bool selectNodes(const std::vector<NodeRef>& nodes, Combine how);

        // Isolation, as in Illustrator: a click on the canvas picks a whole group; a double-click enters that group, so its members become
        // the pickable things and the rest of the artwork is dimmed and not pickable, until exitGroup(). Layers are never entered.
        // kNoNode: the top level.
        const NodeRef& isolation() const { return isolation_; }
        // What a click on a shape with this key selects at the current level: the outermost group inside the isolated group (or inside the
        // layer at the top level), or the shape's own node when no group is left. kNoNode for a shape outside the isolated group.
        NodeRef pickShapeKey(const std::string& key) const;
        // DG-39, Ctrl+click: the shape's own node however deep it sits in groups, without entering them. kNoNode for a locked shape and one
        // outside the isolated group.
        NodeRef pickInnermostShapeKey(const std::string& key) const;
        // Enters the group a click on this shape would pick and selects what is under the pointer one level down. False (nothing
        // changes) when the click would pick a shape rather than a group.
        bool enterGroupAt(const std::string& key);
        // Enters a group directly (scripts); the selection is left as it is. False for a layer, a non-group or the group already entered.
        bool enterGroup(const NodeRef& group);
        // Goes up one level and selects the group that was left (from a symbol: the instance it was edited at). False at the top level.
        bool exitGroup();
        // DG-55, editing a symbol in place: isolates the definition the instance shows, at that instance (GraphDocument::editedInstances), and
        // selects nothing. `instances` leads there from the drawing: each but the first is in the definition of the one before. The second
        // form takes an instance in the drawing, or in the symbol being edited. False (nothing changes) for what is no such instance.
        bool enterSymbol(const std::vector<NodeRef>& instances);
        bool enterSymbol(const NodeRef& instance);
        // Leaves the innermost symbol, whatever group in it is isolated, and selects the instance. False when none is edited.
        bool leaveSymbol();
        // The definition of the innermost symbol in edit; kNoNode when there is none.
        NodeRef editedSymbol() const;
        // What stands for an entry of isolationPath() in the drawing: the instance for a definition in edit, else the object itself.
        NodeRef placedAs(const NodeRef& container) const;
        // The objects around the isolated group, outermost (its layer) first, ending with the isolated group; empty at the top level.
        std::vector<NodeRef> isolationPath() const;
        // Goes up to `level`, one of isolationPath() above the isolated group (a layer or kNoNode: the top level), and selects the group that
        // was left just below it, as exitGroup does. One onChanged. False when `level` is not above the isolated group.
        bool exitTo(const NodeRef& level);
        // Selects `node` and isolates the group around it (the top level when it sits in a layer), so it can be picked on the canvas. One
        // onChanged at most. False for a node the document does not have.
        bool reveal(const NodeRef& node);
        // True for a shape outside the isolated group.
        bool isShapeKeyDimmed(const std::string& key) const;
        // Replaces the selection with the nearest group or layer around the primary; false (nothing changes) at the top level.
        bool stepUp();
        // True when the node that made the shape, or a subnet around it (a layer or group), is selected: what the canvas highlights.
        bool isShapeKeySelected(const std::string& key) const;
        // True when a layer or group around the shape is locked (its `locked` parameter): pickShapeKey, selectShapeKey and selectShapeKeys pass
        // it over as if nothing were there (a click, a marquee, Select by). Nodes chosen directly (the graph view, the Outline panel, scripts)
        // are still selected.
        bool isShapeKeyLocked(const std::string& key) const;

        // The active layer, where new shapes go (the Outline panel shows it amber). Selecting something makes its layer active; setActiveLayer
        // picks one directly. kNoNode before the first. Not an edit: it is kept with the view state when the document is saved.
        const NodeRef& activeLayer() const { return activeLayer_; }
        // False (nothing changes) for a node that is not a layer; fires onChanged when it changes.
        bool setActiveLayer(const NodeRef& layer);
        // DG-39: what a move, scale or rotate of the selection changes (resolveTransformTarget): Local (the shape's local transform) or
        // Object (the shape object's own transform). The Select tool, the Transform panel, the dimensions and the keys follow it. Editor
        // state, not an edit: kept when the document changes; fires onChanged when it changes.
        TransformMode transformMode() const { return transformMode_; }
        bool setTransformMode(TransformMode mode);
        // The points Direct Select has selected (docs/pen-plan.md, PI-24), beside the selected items. Not an edit: kept with the view state,
        // and through undo as far as the points are still there. Shapes without a selected anchor are left out.
        const std::vector<PointSelection>& points() const { return points_; }
        bool setPoints(const std::vector<PointSelection>& points);
        bool clearPoints() { return setPoints({}); }
        newui::Delegate<SelectionModel> onPointsChanged;

        // Drops the nodes and points the document no longer has (done by itself on onGraphChanged).
        bool prune();
        // The nearest object (layer or group) that contains `node`, not the node itself; kNoNode at the top level.
        NodeRef enclosing(const NodeRef& node) const;

        // The parts of an object, found by walking the chain around a node: upstream along input 0 and downstream through the first consumer,
        // stopping at a merge. A graph that was built by hand may lack a part or have two; find() then gives the one nearest the merge (the one
        // whose stamp wins) and count() says how many there are. kNoNode: the part is missing.
        enum class Role { Object, Layer, ObjectXform, LocalTransform, Fill, Stroke, Shape };
        NodeRef find(Role role) const { return find(role, primary_); }
        int count(Role role) const { return count(role, primary_); }
        NodeRef find(Role role, const NodeRef& from) const;
        int count(Role role, const NodeRef& from) const;

        NodeRef object() const { return find(Role::Object); }
        NodeRef layer() const { return find(Role::Layer); }
        NodeRef objectXform() const { return find(Role::ObjectXform); }
        NodeRef localTransform() const { return find(Role::LocalTransform); }
        NodeRef fill() const { return find(Role::Fill); }
        NodeRef stroke() const { return find(Role::Stroke); }
        NodeRef shape() const { return find(Role::Shape); }

        // The nodes around `from` in flow order, from the source to the node before the merge (a shape's chain); empty for a layer or group.
        // A shape object gives the chain it shows. Layers and groups are the objects of Role::Object, Layer and ObjectXform: a shape object is
        // passed over there (what Object mode changes is resolveTransformTarget's, transformtarget.h).
        std::vector<NodeRef> chainOf(const NodeRef& from) const;

    private:
        bool deselect();
        void isolate(const NodeRef& container);
        void prunePoints();
        bool known(const NodeRef& node) const;
        void changed();
        // The object a node belongs to: itself when it is an object, else the nearest enclosing one.
        NodeRef objectOf(const NodeRef& node) const;

        GraphDocument* document_ = nullptr;
        newui::ScopedConnection connection_;      // to document_->onGraphChanged
        newui::ScopedConnection documentGoing_;   // to document_->onFreeing(): clears document_
        std::vector<NodeRef> items_;
        NodeRef primary_;
        NodeRef isolation_;
        NodeRef activeLayer_;
        std::vector<PointSelection> points_;
        TransformMode transformMode_ = TransformMode::Local;
    };

    // A shape object stands for the chain it shows: its display node. Any other node stands for itself; kNoNode for one the document does
    // not have or a shape object that shows nothing.
    NodeRef shapeEntryOf(const GraphDocument& document, const NodeRef& ref);
    // The chain parts without a SelectionModel, for the document's own edits.
    // SelectionModel::chainOf: the nodes around `from` in flow order; empty for an object or a node the document does not have.
    std::vector<NodeRef> shapeChainOf(const GraphDocument& document, const NodeRef& from);
    // SelectionModel::find for LocalTransform, Fill, Stroke and Shape; kNoNode for the other roles.
    NodeRef findInShape(const GraphDocument& document, SelectionModel::Role role, const NodeRef& from);
    // The shape `node` belongs to (the source of its chain); kNoNode for an object, or a chain that starts with a fill, stroke or transform.
    NodeRef shapeOf(const GraphDocument& document, const NodeRef& node);

}
