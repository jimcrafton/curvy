#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <blend2d/blend2d.h>

#include <optional>
#include <string>

namespace curvy {

    // EX-25: a pan, zoom or turn of a camera as a live session, for a drag. The values are written as any edit's are: a keyed one gets a key
    // at the current time, and with auto-key every changed one does.
    // @reflect ignore=true
    class CameraSession {
    public:
        // @reflect ignore=true
        struct Framing {
            BLPoint centre = BLPoint(0.0, 0.0);
            double zoom = 1.0;
            double rotation = 0.0;
        };

        explicit CameraSession(SketchDocument& document) : document_(document) {}

        bool active() const { return before_.has_value(); }
        // False, and nothing changed, when it is refused; the reason is in message().
        bool begin(const NodeRef& camera);
        // Gives the camera this framing, with no undo step. False when refused (message()); the last preview stays then.
        bool preview(const Framing& framing);
        // Records the previews as one undo step; cancels when the camera is as it was. True when a step was made.
        bool commit(const std::string& description);
        void cancel();

        const Camera& start() const { return start_; }   // the camera as begin() found it
        const Framing& framing() const { return framing_; }
        const std::string& message() const { return message_; }

    private:
        bool refuse(const std::string& text);

        SketchDocument& document_;
        std::optional<jitnodes::GraphSnapshot> before_;
        NodeRef camera_;
        Camera start_;
        Framing framing_;
        std::string message_;
    };

}
