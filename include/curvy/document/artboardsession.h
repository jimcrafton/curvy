#pragma once

#include "curvy/document/itemtransformsession.h"
#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // EX-22: a move or resize of an artboard as a live session, for a drag; SketchDocument::moveArtboard is one step of it. The artwork given
    // to begin() goes with the artboard's top left: an item by its object transform, a shape without one by its local transform.
    // @reflect ignore=true
    class ArtboardSession {
    public:
        explicit ArtboardSession(SketchDocument& document) : document_(document), objects_(document), shapes_(document) {}

        bool active() const { return before_.has_value(); }
        // Locked items of `artwork` stay (skipped()). False, and nothing changed, when it is refused; the reason is in message().
        bool begin(const NodeRef& artboard, const std::vector<NodeRef>& artwork = {});
        // Gives the artboard `rect`, with no undo step. False when refused (message()); the last preview stays then.
        bool preview(const BLRect& rect);
        // Records the previews as one undo step; cancels when the artboard is where it began. True when a step was made.
        bool commit(const std::string& description);
        void cancel();

        const NodeRef& artboard() const { return artboard_; }
        const BLRect& start() const { return start_; }   // the rectangle begin() found
        const BLRect& rect() const { return rect_; }     // the last one previewed
        std::size_t skipped() const { return skipped_; }
        const std::string& message() const { return message_; }

    private:
        bool refuse(const std::string& text);
        bool beginItems(ItemTransformSession& session, const std::vector<NodeRef>& items, TransformMode mode);

        SketchDocument& document_;
        ItemTransformSession objects_;
        ItemTransformSession shapes_;
        std::optional<jitnodes::GraphSnapshot> before_;
        NodeRef artboard_;
        BLRect start_ = BLRect(0.0, 0.0, 0.0, 0.0);
        BLRect rect_ = BLRect(0.0, 0.0, 0.0, 0.0);
        std::size_t skipped_ = 0;
        std::string message_;
    };

}
