#include "curvy/document/strokesession.h"

#include <chrono>
#include <stdexcept>

namespace curvy {

    StrokeSession::StrokeSession(SketchDocument& document, SketchDocument::PathLook look) : document_(document), look_(std::move(look)) {}

    void StrokeSession::begin(const ToolEvent& event) {
        recorder_.begin(event);
        network_ = std::make_unique<jitnodes::Network>(1);
        geometryId_ = network_->addNode("geometry", "stroke");
        SketchDocument::PathLook previewLook = look_;
        if (!brushInPreview_) {
            previewLook.calligraphy = false;
        }
        lastId_ = SketchDocument::appendLook(*network_, geometryId_, previewLook);
        preview_.reset();
        previewError_.clear();
        throttle_.reset();
    }

    bool StrokeSession::cookPreview() {
        if (!network_ || recorder_.data().size() < 2) {
            return false;
        }
        const auto start = std::chrono::steady_clock::now();
        bool ok = true;
        try {
            network_->node(geometryId_).setGeometryParam("geometry", pipeline_.build(recorder_.data()));
            preview_ = network_->cook(lastId_);
            previewError_.clear();
        } catch (const std::exception& problem) {
            previewError_ = problem.what();
            ok = false;
        }
        throttle_.finished(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        return ok;
    }

    void StrokeSession::update(const ToolEvent& event, double now) {
        if (!recorder_.recording()) {
            return;
        }
        if (recorder_.add(event) && throttle_.ready(now)) {
            throttle_.started(now);
            cookPreview();
        }
    }

    NodeRef StrokeSession::finish(const ToolEvent& event, const NodeRef& object, const std::string& name) {
        recorder_.end(event);
        network_.reset();
        if (recorder_.data().size() < 2) {
            return NodeRef();
        }
        return document_.addStroke(object, pipeline_.build(recorder_.data()), look_, name);
    }

    void StrokeSession::cancel() {
        recorder_.cancel();
        network_.reset();
        preview_.reset();
        previewError_.clear();
    }

}
