#pragma once

#include "curvy/document/artworksnaps.h"

namespace curvy {

    class CanvasView;
    struct Settings;

    // The artwork the canvas shows, as the tools snap to it: what is in the view. None in Camera view and while the parallax shows, where the
    // artwork is not where it is drawn from. The canvas controller owns it; the tools share it through ToolContext.
    // @reflect ignore=true
    // @ui role=tool: the part of the tools that reads the canvas's artwork and view for snapping
    class CanvasSnaps : public ArtworkSnaps {
    public:
        CanvasSnaps(SketchDocument& document, const CanvasView& canvas, const Settings& settings)
            : ArtworkSnaps(document), canvas_(canvas), settings_(settings) {}

        void refresh() override;

    private:
        const CanvasView& canvas_;
        const Settings& settings_;
    };

}
