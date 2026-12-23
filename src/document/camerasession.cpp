#include "curvy/document/camerasession.h"

#include <stdexcept>

namespace curvy {

    bool CameraSession::refuse(const std::string& text) {
        message_ = text;
        return false;
    }

    bool CameraSession::begin(const NodeRef& camera) {
        cancel();
        message_.clear();
        try {
            document_.requireUnlocked();
            start_ = document_.camera(camera);
        } catch (const std::runtime_error& problem) {
            return refuse(problem.what());
        }
        camera_ = camera;
        framing_ = Framing{start_.centre, start_.zoom, start_.rotation};
        before_ = document_.snapshotGraph();
        return true;
    }

    bool CameraSession::preview(const Framing& framing) {
        if (!active()) {
            return refuse("no camera edit has begun");
        }
        if (const std::string why = document_.refuseCameraFraming(camera_, framing.centre, framing.zoom, framing.rotation); !why.empty()) {
            return refuse(why);
        }
        document_.writeCameraFraming(camera_, framing.centre, framing.zoom, framing.rotation);
        framing_ = framing;
        document_.graphChanged();
        return true;
    }

    bool CameraSession::commit(const std::string& description) {
        if (!active()) {
            return false;
        }
        const bool same = framing_.centre.x == start_.centre.x && framing_.centre.y == start_.centre.y && framing_.zoom == start_.zoom &&
                          framing_.rotation == start_.rotation;
        if (same) {
            cancel();
            return false;
        }
        const jitnodes::GraphSnapshot before = *before_;
        before_.reset();
        document_.commitGraphEdit(before, description);
        return true;
    }

    void CameraSession::cancel() {
        if (!active()) {
            return;
        }
        document_.restoreGraph(*before_);
        before_.reset();
    }

}
