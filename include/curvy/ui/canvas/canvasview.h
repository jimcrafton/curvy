#pragma once

#include "curvy/document/guides.h"
#include "curvy/base/rulers.h"
#include "curvy/document/camerapicture.h"
#include "curvy/ui/canvas/cameraframe.h"
#include "curvy/ui/canvas/rulerview.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"

#include <newui/subview.h>

#include <cstdint>
#include <functional>
#include <newui/cursor.h>

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // A light as the canvas shows it.
    // @reflect ignore=true
    struct ShownLight {
        std::string key;        // of its shape
        BLPoint at;             // in view pixels
        newui::Color colour;
        double depth = 0.0;
    };

    // The drawing surface. It paints the pasteboard, every artboard (its background, outline, name and bleed; the active one's outline is the
    // accent colour) and the document's cooked artwork, on the artboards and beside them, at its zoom and pan (the wheel pans, Ctrl+wheel zooms
    // at the pointer); the hooks let the workspace see presses and keys first.
    // @reflect category=basic
    class CanvasView : public newui::SubView {
    public:
        // Declared (not implicit) so reflectgen registers it - a .newui load builds one through it.
        CanvasView();
        ~CanvasView() override = default;

        // The document whose page is painted; null paints the pasteboard only. Not owned. The owner registers the canvas with the
        // document (Model::addView) so edits repaint it.
        // @reflect ignore=true
        void setDocument(SketchDocument* document);
        // @reflect ignore=true
        const SketchDocument* document() const { return document_; }

        // Where the document's 0, 0 sits in the view, in pixels from the view's own top-left, and how big a document unit (a point) is on
        // screen. Until the first pan or zoom by hand what was fitted last (the active artboard before that) stays centred as the view is
        // resized.
        float zoom() const { return zoom_; }
        void setZoom(float zoom);
        float panX() const { return panX_; }
        float panY() const { return panY_; }
        void setPan(float x, float y);
        void panBy(float dx, float dy) { setPan(panX_ + dx, panY_ + dy); }
        // True until the first pan or zoom by hand (or after a fit): what was fitted is centred, so there is no pan worth remembering.
        bool centered() const { return centered_; }
        // Sets zoom so the document point under view point `anchor` stays put (wheel zoom).
        // @reflect ignore=true
        void zoomAt(const newui::Point& anchor, float newZoom);
        // Zoom so the whole active artboard fits with a margin (no bigger than `largest`), and centre it. It stays the one centred when another
        // becomes active.
        void zoomToFit(float largest = kMaxZoom);
        // The same for the box around every artboard.
        void zoomToFitAll(float largest = kMaxZoom);
        // Moves the view so that `box` (document points) is in its middle, zoomed out when it is larger than the view. Nothing when all of it shows.
        // @reflect ignore=true
        void showBox(const BLBox& box);
        // The part of the document the view shows, in document points.
        // @reflect ignore=true
        BLRect visibleRect() const;
        // The document's artwork, with outlines for the texts in the view and as far again around it (SketchDocument::artworkIn): what is drawn
        // and picked from. Null when there is none.
        // @reflect ignore=true
        std::shared_ptr<const jitnodes::Geometry> artwork() const;

        // View pixels <-> document units (points), for the current zoom and pan.
        // @reflect ignore=true
        BLPoint toDocument(const newui::Point& viewPoint) const;
        // @reflect ignore=true
        BLPoint toView(const BLPoint& documentPoint) const;

        // A light under the view point, else the topmost shape of the cooked artwork there: inside its fill, or within `tolerancePx` screen pixels of its stroke.
        // The key in the hit names the node that made the shape (see GraphDocument::nodeForShapeKey).
        // @reflect ignore=true
        std::optional<ShapeHit> shapeAt(const newui::Point& viewPoint, float tolerancePx = 3.0f) const;
        // Every light where it is shown now: in place in the normal view (with parallax where the camera sees it), and as the camera sees it in Camera
        // view, in its picture or beside it.
        // @reflect ignore=true
        std::vector<ShownLight> shownLights() const;
        // The light whose sun is under a view point, the nearest one.
        // @reflect ignore=true
        std::optional<ShownLight> lightAt(const newui::Point& viewPoint) const;
        // Which part of the hit shape lies under the view point (ShapeGeometry::partAt, with the tolerance in screen pixels).
        // @reflect ignore=true
        ShapePart partAt(const ShapeHit& hit, const newui::Point& viewPoint, float tolerancePx = 4.0f) const;

        // The artboard whose name, drawn above its frame, is under the view point; the one drawn last where names overlap.
        // @reflect ignore=true
        std::optional<NodeRef> artboardNameAt(const newui::Point& viewPoint) const;

        // Every camera's frame at the current time, in view pixels, the active camera's first.
        // @reflect ignore=true
        std::vector<CameraFrame> cameraFrames() const;
        // The first of them whose edge or name is under the view point; the edge gives way to an artboard's name.
        // @reflect ignore=true
        std::optional<CameraFrame> cameraAt(const newui::Point& viewPoint) const;

        // Camera view: the active camera's picture fitted into the view, with nothing over it, in place of the document. It shows while it is
        // asked for and the document has a camera.
        void setCameraView(bool shown);
        // Whether Camera view sends the picture through the document's image effects; on by default, not saved. The normal view never does.
        void setEffectsShown(bool shown);
        bool effectsShown() const { return effectsShown_; }
        // Whether the camera's picture goes through image effects or a lens out of focus, and so is drawn at half size while the time moves.
        bool isSlowPicture() const;
        // Camera view draws such a picture at half size.
        void setEffectsDraft(bool draft);
        bool effectsDraft() const { return effectsDraft_; }
        // What Camera view draws its picture in; the document itself is always drawn in 8 bits.
        void setCameraPixels(RenderPixels pixels);
        // @reflect ignore=true
        RenderPixels cameraPixels() const { return cameraPixels_; }
        // A picture of the camera with motion blur, which Camera view shows (with the effects, when they are shown) in place of the one it
        // draws, until it is taken away with null. `isolated` is the uid it was drawn with: while another is isolated it does not show.
        // @reflect ignore=true
        void setExposure(const jitnodes::ImageHandle& picture, std::uint32_t isolated = 0);
        // @reflect ignore=true
        const jitnodes::ImageHandle& exposure() const { return exposure_; }
        bool cameraViewAsked() const { return cameraView_; }
        bool isCameraView() const { return cameraView_ && document_ != nullptr && document_->activeCamera().valid(); }
        // Where the picture goes, in whole view pixels.
        // @reflect ignore=true
        BLRectI cameraViewBox() const;

        // Parallax: the normal view with each layer where the active camera sees it at the current time (cameras::parallax). The artwork is
        // then not where it is drawn from, so shapeAt finds none. It shows while it is asked for, the document has a camera and Camera view
        // is off.
        void setParallax(bool shown);
        bool parallaxAsked() const { return parallax_; }
        bool isParallax() const { return parallax_ && !isCameraView() && document_ != nullptr && document_->activeCamera().valid(); }
        // False in Camera view and while the parallax shows.
        bool canEditArtwork() const { return !isCameraView() && !isParallax(); }
        // The document's artwork as the normal view draws it; null when there is none.
        // @reflect ignore=true
        jitnodes::GeometryHandle shownArtwork() const;

        // The rulers along the top and left edge (in the document's unit, zero at SketchDocument::rulerZero) and the document's guides, painted over
        // the artwork. Visible rulers cover a strip of rulers::kThickness pixels of the view.
        bool rulersVisible() const { return rulersVisible_; }
        void setRulersVisible(bool visible);
        // Settings::pickThroughClear, for hitTest.
        void setPickThroughClear(bool on) { pickThroughClear_ = on; }
        // The pointer's place on the canvas (its own pixels), shown as a marker on both rulers; only the rulers repaint. The cursor is
        // `toolCursor` when given (the current tool's), else a guide's resize cursor over a guide, else the arrow.
        // @reflect ignore=true
        void setPointer(const newui::Point& viewPoint, std::optional<newui::CursorKind> toolCursor = std::nullopt);
        // The last place setPointer was given; none before the first.
        // @reflect ignore=true
        std::optional<newui::Point> pointer() const { return pointer_; }
        // @reflect ignore=true
        rulers::Region rulerAt(const newui::Point& viewPoint) const;
        // The guide near a view point (within `tolerancePx`; the rulers' own strips never hit one): the nearest, the last added on a tie. None
        // when there are no guides, they are hidden, or no document is open.
        // @reflect ignore=true
        std::optional<std::size_t> guideAt(const newui::Point& viewPoint, float tolerancePx = 4.0f) const;
        // A coordinate (points; an x when `vertical`) pulled onto the nearest guide of that axis when one lies within `tolerancePx` on screen,
        // else returned as it is. The one entry point that snapping goes through; hidden guides do not snap.
        // @reflect ignore=true
        double snap(double value, bool vertical, float tolerancePx = 6.0f) const;
        // A guide being dragged, drawn in place of guide `replaces` (or as an extra when it is empty) without touching the document, so a drag
        // is one undo step when it ends. Cleared by passing nothing.
        struct GuidePreview {
            std::optional<std::size_t> replaces;
            Guide guide;
        };
        // @reflect ignore=true
        void setGuidePreview(const std::optional<GuidePreview>& preview);
        // The crosshair shown while the ruler origin is dragged out of the corner (document points); nothing clears it.
        // @reflect ignore=true
        void setOriginPreview(const std::optional<BLPoint>& at);

        static constexpr float kMinZoom = 0.05f;
        static constexpr float kMaxZoom = 64.0f;
        // Fired whenever zoom() changes.
        typedef newui::Delegate<CanvasView> ViewChangedDelegate;
        ViewChangedDelegate onZoomChanged;
        // Fired when Camera view is asked for or left.
        ViewChangedDelegate onCameraViewChanged;
        // Fired when the effects are shown or hidden in Camera view.
        ViewChangedDelegate onEffectsShownChanged;
        // Fired when Camera view shows a picture with motion blur, or no longer does.
        ViewChangedDelegate onExposureChanged;
        // Fired when the parallax is asked for or turned off.
        ViewChangedDelegate onParallaxChanged;

        // A press or double click (point, buttons, keys); a listener that used it returns Handled.
        newui::Delegate<CanvasView, const newui::Point&, std::uint32_t, std::uint32_t> onPressFilter;
        newui::Delegate<CanvasView, const newui::Point&, std::uint32_t, std::uint32_t> onDoubleClickFilter;
        // Call onPressFilter / onDoubleClickFilter; true when a listener used it.
        bool filterPress(const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        bool filterDoubleClick(const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        // A listener that used the key returns Handled.
        newui::Delegate<CanvasView, std::uint32_t, std::uint32_t> onKeyFilter;
        // Painted over everything the canvas draws.
        newui::Delegate<CanvasView, BLContext&> onPaintTop;
        // The uid of the layer or group being isolated (the rest is shown faded), or 0; handed to the render node on every paint.
        newui::Delegate<CanvasView, std::uint32_t&> isolatedUid;
        // Whether the shape with this key is selected.
        newui::Delegate<CanvasView, const std::string&, bool&> shapeSelected;
        // Calls onKeyFilter; true when a listener used the key.
        bool filterKey(std::uint32_t keyMask, std::uint32_t vkCode);
        // True while the trace sheet should show although the trace layer has no shapes yet (a trace tool is the current tool).
        // Nobody answers: no.
        newui::Delegate<CanvasView, bool&> traceSheetActive;
        bool isTraceSheetActive();
        // True while the current tool paints the perspective rig itself (the Perspective tool), so the trace layer leaves it out.
        // Nobody answers: no.
        newui::Delegate<CanvasView, bool&> traceRigByTool;
        // How far apart the grid's lines are, in document points, 0 while it does not show. It counts from SketchDocument::rulerZero.
        // Nobody answers: 0.
        newui::Delegate<CanvasView, double&> gridStep;

        void paint(BLContext& ctx) override;
        // How long the last paint() took (the About card's frame time); 0 before the first.
        double lastPaintMillis() const { return lastPaintMillis_; }

        // @reflect ignore=true

    private:
        bool pickThroughClear_ = false;
        double lastPaintMillis_ = 0.0;
        // Below the artwork: an artboard's shadow, and the checkerboard of a transparent one.
        void paintSheet(BLContext& ctx, const Artboard& artboard) const;
        // Over the artwork: its outline, bleed and name.
        void paintArtboardFrame(BLContext& ctx, const Artboard& artboard, const newui::Rect& client) const;
        void paintDocument(BLContext& ctx, const newui::Rect& client);
        void paintCameraView(BLContext& ctx);
        void paintLights(BLContext& ctx);
        void paintMeshes(BLContext& ctx) const;   // as outlines: the renderer leaves them out
        void paintGuides(BLContext& ctx, const newui::Rect& client) const;
        void paintGrid(BLContext& ctx, const newui::Rect& client);
        void updateRulers();
        // Shows the picture the document's render node made: tells the node the window (the zoom and pan, the size of the view), cooks it (a pan
        // inside the region it already drew costs nothing) and places the picture under the window. Without a render node there is nothing to show,
        // so the page carries a notice with a button for making one.
        void paintRender(BLContext& ctx, const newui::Rect& client);
        void paintNoRenderer(BLContext& ctx, const newui::Rect& client);
        void paintRenderError(BLContext& ctx, const newui::Rect& client, const std::string& message) const;
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseDoubleClick(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleKeyDown(newui::View& sender, std::uint32_t keyMask, int keyChar, int repeatCount, std::uint32_t vkCode);

        void fit(float largest);
        // What a fit is for, in document points, as the artboards are now.
        BLRect fittedRect() const;
        void centre(const newui::Rect& client);
        // A rectangle of the document in view pixels.
        BLRect inView(const BLRect& rect) const;
        newui::SyncReturn handleMouseWheel(newui::View& sender, const newui::Point& pt, float delta);

        SketchDocument* document_ = nullptr;
        float zoom_ = 1.0f;
        float panX_ = 0.0f, panY_ = 0.0f;
        bool centered_ = true;
        bool fittedAll_ = false;
        NodeRef fitted_;   // the artboard fitted last; an invalid or missing one is the active artboard
        std::optional<BLRect> fittedBox_;   // fittedRect() at the last fit: the view stays there while an artboard is moved or resized
        RulerView* topRuler_ = nullptr;    // children, owned by the view tree
        RulerView* leftRuler_ = nullptr;
        bool rulersVisible_ = false;
        bool cameraView_ = false;
        bool effectsShown_ = true;
        bool effectsDraft_ = false;
        RenderPixels cameraPixels_ = RenderPixels::Bits8;
        jitnodes::ImageHandle exposure_;
        std::uint32_t exposureIsolated_ = 0;
        CameraPicture cameraPicture_;
        bool parallax_ = false;
        // The last shownArtwork() of the parallax and what it was made from.
        mutable jitnodes::GeometryHandle parallaxArtwork_;
        mutable jitnodes::GeometryHandle parallaxOf_;
        mutable Camera parallaxCamera_;
        std::optional<GuidePreview> guidePreview_;
        std::optional<newui::Point> pointer_;
        std::optional<BLPoint> originPreview_;
        // The buttons of the "no render node" notice, in view pixels; empty while a renderer exists.
        std::optional<BLRect> createRenderButton_;
        std::optional<BLRect> createProxyButton_;
    };

}
