#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <optional>
#include <string>

namespace curvy {

    // One number of one node as a live session, for a drag or a scrub (a layer's depth, a camera's distance). The value is written as any
    // edit's is: a keyed one gets a key at the current time, and with auto-key every one does.
    // @reflect ignore=true
    class FloatSession {
    public:
        explicit FloatSession(SketchDocument& document) : document_(document) {}

        bool active() const { return before_.has_value(); }
        // False, and nothing changed, when it is refused (the document or the item is locked, an expression drives the number); the reason
        // is in message().
        bool begin(const NodeRef& node, const std::string& param);
        // Gives it this value, with no undo step. False when refused (message()); the last preview stays then.
        bool preview(double value);
        // Records the previews as one undo step; cancels when the value is as it was. True when a step was made.
        bool commit(const std::string& description);
        void cancel();

        double start() const { return start_; }   // the value as begin() found it
        double value() const { return value_; }
        const std::string& message() const { return message_; }

    private:
        bool refuse(const std::string& text);

        SketchDocument& document_;
        std::optional<jitnodes::GraphSnapshot> before_;
        NodeRef node_;
        std::string param_;
        double start_ = 0.0;
        double value_ = 0.0;
        std::string message_;
    };

}
