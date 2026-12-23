#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/graph/network.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // ED-06: SketchDocument::transformItems as a live session, for a drag. begin() reads the items, preview() writes them for a matrix in
    // document space with no undo step (each preview starts again from what begin read), commit() makes the one undo step and cancel() puts
    // the graph back exactly. The items, their transforms and the refusals are transformItems's.
    // @reflect ignore=true
    class ItemTransformSession {
    public:
        explicit ItemTransformSession(SketchDocument& document) : document_(document) {}

        bool active() const { return before_.has_value(); }
        // Reads the items `nodes` stand for; locked ones are skipped (skipped()). False (no session, nothing changed) when no item can be
        // transformed; the reason is in message(). `mode` says which transform each item changes (resolveTransformTarget).
        bool begin(const std::vector<NodeRef>& nodes, TransformMode mode = TransformMode::Local);
        // TC-16, the setting "Scaling a live shape changes its size" (Settings::scaleShapeSize): read by the next begin(). In Local mode a scale
        // of a rect, ellipse, polygon or star then writes its generator's size and place where it can (SketchDocument::solveShapeSize), so
        // rounded corners stay round, and its transform where it cannot.
        void setScaleShapeSize(bool on) { scaleShapeSize_ = on; }
        // False when `m` is refused (scaled to nothing, a value driven by an expression); the reason is in message() and the last preview stays.
        bool preview(const jitnodes::Matrix2D& m);
        // Records the previews as one undo step named `description` (with the count for more than one item, as transformItems names it) and
        // ends the session; when nothing changed it cancels instead. True when a step was made.
        bool commit(const std::string& description);
        void cancel();
        // Ends the session with the last preview in place and no undo step: the caller records the step, from a snapshot it took before begin.
        void finish();

        // The items (a shape's last node, a layer's or group's node) being transformed.
        std::vector<NodeRef> items() const;
        std::size_t skipped() const { return skipped_; }
        bool changed() const { return changed_; }
        // The last begin() found no unlocked item (as opposed to refusing one).
        bool foundNothing() const { return foundNothing_; }
        const std::string& message() const { return message_; }

    private:
        bool refuse(const std::string& text);

        SketchDocument& document_;
        std::optional<jitnodes::GraphSnapshot> before_;
        std::vector<SketchDocument::ItemTarget> targets_;
        std::size_t skipped_ = 0;
        bool changed_ = false;
        bool foundNothing_ = false;
        bool scaleShapeSize_ = false;
        std::string message_;
    };

}
