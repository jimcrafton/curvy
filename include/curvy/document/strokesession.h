#pragma once

#include "curvy/document/cookthrottle.h"
#include "curvy/document/inputattributes.h"
#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/strokerecorder.h"

#include <jitnodes/graph/network.h>

#include <memory>
#include <string>

namespace curvy {

    // One stroke drawn with an input asset, from pen down to pen up. It records the samples, keeps a private copy of the chain
    // (geometry -> input asset -> look) that it cooks, throttled, so the tool can show the processed stroke while the pen moves, and at the end
    // adds the real chain to the document in one undo step (SketchDocument::addStroke). The document is untouched until finish(), so cancel()
    // has nothing to undo. Tools hold a session and never touch nodes.
    // @reflect ignore=true
    class StrokeSession {
    public:
        StrokeSession(SketchDocument& document, SketchDocument::PathLook look);

        // The least distance between recorded samples, in document units.
        void setMinDistance(double distance) { recorder_.setMinDistance(distance); }
        CookThrottle& throttle() { return throttle_; }
        // Whether the preview chain includes the brush (the `calligraphy` node). A tool that paints its own stand-in while the pen is down turns it
        // off: the preview is then the path as the input asset left it (its points and `w`), cheap to cook and with nothing fitted. The stroke that
        // finish() adds is the same either way. Set before begin().
        void setBrushInPreview(bool on) { brushInPreview_ = on; }

        void begin(const ToolEvent& event);
        // Records the sample and cooks the preview when the throttle allows (`now` is in seconds, the clock of ToolEvent::time).
        void update(const ToolEvent& event, double now);
        // Records the last sample and adds the stroke to `object`; returns the last node, or an invalid ref (nothing added) for a stroke of fewer
        // than two samples. Throws like SketchDocument::addStroke.
        NodeRef finish(const ToolEvent& event, const NodeRef& object, const std::string& name = "");
        void cancel();

        bool active() const { return recorder_.recording(); }
        const StrokeData& data() const { return recorder_.data(); }
        // The last successfully cooked preview (null before the first); `previewError()` is the text of the last failed cook ("" when fine).
        const jitnodes::GeometryHandle& preview() const { return preview_; }
        const std::string& previewError() const { return previewError_; }
        // Cooks the preview now whatever the throttle says. Returns false when the cook failed.
        bool cookPreview();

    private:
        SketchDocument& document_;
        SketchDocument::PathLook look_;
        StrokeRecorder recorder_;
        InputAttributePipeline pipeline_ = InputAttributePipeline::standard();
        CookThrottle throttle_;
        bool brushInPreview_ = true;
        std::unique_ptr<jitnodes::Network> network_;
        jitnodes::NodeId geometryId_ = jitnodes::invalidNodeId;
        jitnodes::NodeId lastId_ = jitnodes::invalidNodeId;
        jitnodes::GeometryHandle preview_;
        std::string previewError_;
    };

}
