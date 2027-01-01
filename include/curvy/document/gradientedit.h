#pragma once

#include "curvy/document/gradient.h"
#include "curvy/document/noderef.h"
#include "curvy/document/paintcolumns.h"
#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>
#include <newui/models.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // Which gradient of the selection is being edited, shared by the Gradient tool, the fill and stroke card and the scrubs: the fill's or the
    // stroke's, the chosen stop, and whether several shapes share one gradient across them. Not saved.
    // @reflect ignore=true
    class GradientFocusModel : public newui::Model {
    public:
        SketchDocument::LookKind part() const { return part_; }
        std::size_t stop() const { return stop_; }
        bool across() const { return across_; }
        void setPart(SketchDocument::LookKind part);
        void setStop(std::size_t stop);
        void setAcross(bool across);

    private:
        SketchDocument::LookKind part_ = SketchDocument::LookKind::Fill;
        std::size_t stop_ = 0;
        bool across_ = false;
    };

    // One change, with its preview, of the gradients of the fills or strokes of some shapes: begin, any number of changes, then finish (one
    // undo step) or cancel. The first shape leads: the others get its stops and numbers. Points are in the artwork's units.
    // @reflect ignore=true
    class GradientEdit {
    public:
        using LookKind = SketchDocument::LookKind;
        using Placed = PaintColumns::Placed;

        explicit GradientEdit(SketchDocument& document) : document_(document) {}

        // Where the gradient of a shape's fill or stroke is in cooked artwork; nothing for a solid one, one along a stroke, or a shape that is
        // not there.
        static std::optional<Placed> placedIn(const jitnodes::Geometry& artwork, SketchDocument& document, const NodeRef& shape, LookKind part);
        // A handle's place for a radial one's size across its axis.
        static BLPoint aspectHandle(const Placed& placed);

        // Starts on these shapes, and makes a solid paint `kind` with its colour fading to white. False when a layer refused or there is nothing.
        bool begin(const std::vector<NodeRef>& shapes, LookKind part, Gradient::Kind kind = Gradient::Kind::Linear);
        // Where the gradients are now; after begin, when the artwork was cooked with them. False when the first shape is not in it.
        bool place(const jitnodes::Geometry& artwork);
        bool active() const { return before_.has_value(); }
        const Gradient& gradient() const { return lead_; }

        // The ends of the axis. Each shape keeps it in its own box, at the first one's fractions, or with `across` all share this one line.
        void setAxis(const BLPoint& start, const BLPoint& end, bool across);
        // The size across the axis that puts the handle at this point.
        void setAspect(const BLPoint& handle);
        void setStops(const Gradient::Stops& stops);
        // Any but solid; the axis and the places of points stay.
        void setKind(Gradient::Kind kind);
        void reverse();
        // One gradient across the shapes, along the first one's direction over the box around them all, or again each its own, over its own box at
        // the first one's angle.
        void share(bool across);

        // True when it became an undo step.
        bool finish(const std::string& description);
        void cancel();

    private:
        struct Target {
            NodeRef shape;
            std::optional<Placed> placed;
        };
        // Lets `change` change the gradient of each shape, and writes those it returns true for.
        void write(const std::function<bool(const Target& target, Gradient& gradient)>& change);

        SketchDocument& document_;
        LookKind part_ = LookKind::Fill;
        std::vector<Target> targets_;
        Gradient lead_;
        std::optional<jitnodes::GraphSnapshot> before_;
        bool made_ = false;      // begin made a gradient
        bool changed_ = false;
    };

}
