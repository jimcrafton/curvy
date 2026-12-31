#pragma once

#include "curvy/ui/workspace/panel.h"
#include "curvy/document/camerapicture.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <blend2d/blend2d.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace curvy {

    // The page at the playhead, drawn by the document's renderer through its second render view (RenderNode::renderAt), so the canvas's
    // own picture is not touched: the whole page fitted to the view, or at 100% (panned by dragging, centred on the selection when chosen).
    // The selected shapes are outlined in the accent. A click on a shape asks for it to be selected (Shift: added).
    // EX-25: with a camera in the document it shows what the active camera sees, in the box its artboard would have.
    // @reflect ignore=true
    class PreviewView : public newui::SubView {
    public:
        // @reflect ignore=true
        enum class Zoom { Fit, Actual };
        static constexpr double kMargin = 8.0;

        PreviewView(SketchDocument& document, const SelectionModel& selection);
        void paint(BLContext& ctx) override;

        Zoom zoom() const { return zoom_; }
        // Actual centres the selection (the page without one).
        void setZoom(Zoom zoom);
        // What the picture is drawn in; 8 bits until told otherwise.
        void setPixels(RenderPixels pixels);
        // @reflect ignore=true
        RenderPixels pixels() const { return pixels_; }
        // Page points to view pixels: view = origin + point * scale. The camera's picture fills the artboard's box instead (toView).
        double scale() const;
        BLPoint origin() const;
        // Where document points show, through the camera when there is one.
        // @reflect ignore=true
        jitnodes::Matrix2D toView() const;
        // The key of the topmost shape under a point of this view, if any (as the canvas's shapeAt).
        std::optional<std::string> shapeKeyAt(const newui::Point& at) const;

        // A click on a shape (its key), and whether Shift was held; a click on no shape gives an empty key.
        newui::Delegate<PreviewView, const std::string&, bool> onShapePicked;

    private:
        // The artboard shown: the active camera's, else the active one.
        Artboard shown() const;
        // The artwork toView() goes with: with a camera, each layer where the camera sees it (cameras::parallax).
        jitnodes::GeometryHandle seenArtwork() const;
        // Its box in view pixels; whole pixels when a camera's picture fills it.
        BLRect box() const;

        SketchDocument& document_;
        const SelectionModel& selection_;
        CameraPicture cameraPicture_;
        RenderPixels pixels_ = RenderPixels::Bits8;
        Zoom zoom_ = Zoom::Fit;
        double panX_ = 0.0, panY_ = 0.0;   // Actual: where the document's origin sits, from the view's top left
        newui::Point pressAt_;
        bool pressed_ = false;
        bool panning_ = false;
        double pressPanX_ = 0.0, pressPanY_ = 0.0;
        // The last picture and what it was drawn for.
        BLImage picture_;
        std::shared_ptr<const void> pictureGeometry_;
        double pictureScale_ = 0.0;
        BLPoint pictureOrigin_;
        newui::Size pictureSize_;
        std::uint64_t pictureRevision_ = 0;
        Artboard pictureArtboard_;
    };

    // The Preview panel of the right dock (mockup docs/mockups/previewPanel.html, Resources/previewPanel.newui): a PreviewView, Fit / 100%
    // and the frame it shows. It follows the document's time and graph and the selection by itself; a click on a shape selects it (so a
    // timeline row can be picked from the picture). Onion is not built yet (disabled). Collapsed by default: the canvas is the preview
    // while it shows; the workspace opens the panel while the timeline has the canvas area (the full view).
    // @reflect ignore=true
    class PreviewPanel : public Panel {
    public:
        static constexpr float kDefaultBodyHeight = 210.0f;

        // Throws std::runtime_error when Resources/previewPanel.newui does not load.
        PreviewPanel(SketchDocument& document, SelectionModel& selection);

        PreviewView& view() { return *view_; }
        std::string frameText() const { return frame_->text(); }
        // The document's time or content moved: the frame label and the picture follow.
        void refresh();

    private:
        SketchDocument& document_;
        SelectionModel& selection_;
        newui::SubView* content_ = nullptr;
        newui::View* box_ = nullptr;
        PreviewView* view_ = nullptr;
        newui::Label* frame_ = nullptr;
    };

}
