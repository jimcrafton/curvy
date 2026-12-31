#pragma once

#include "curvy/document/artboardnode.h"
#include "curvy/document/cameranode.h"

#include <jitnodes/graph/renderer.h>

#include <blend2d/blend2d.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace curvy {

    inline const char* const renderNodeType = "curvyRender";
    // On the root network's render node, the document's display node: the end of the graph, after the layers' merge.
    inline const char* const rootRenderTag = "document:render";

    // The pixels a picture is drawn into (docs/image-effects-plan.md EX-34). Float keeps colour above white (a look's `intensity`); without a
    // Blend2D that has it (RenderNode::drawsFloat) everything is drawn in 8 bits.
    enum class RenderPixels { Bits8, Float };

    // Highlight boost: when a drawn picture becomes linear light, colour above `threshold` (linear light, the brightest channel) is raised
    // by up to `gain` stops, reached at white. Off at a gain of 0.
    // @reflect ignore=true
    struct HighlightBoost {
        float threshold = 0.8f;
        float gain = 0.0f;
        bool on() const { return gain > 0.0f; }
        // What a colour whose brightest channel is `brightest` is multiplied by.
        float factorAt(float brightest) const;
        bool operator==(const HighlightBoost& other) const { return threshold == other.threshold && gain == other.gain; }
    };
    // The `highlightThreshold` and `highlightGain` of a render node at the network's time; off for another node or none.
    HighlightBoost highlightBoostOf(jitnodes::Network& network, jitnodes::NodeId render);

    // A picture a Blend2D renderer made: the BLImage itself (premultiplied sRGB, in 8 bits or in floats), shared and never changed after the
    // render, so a viewer that knows this type blits it without a copy and anything else reads the pixels.
    // @reflect ignore=true
    class BlendRenderResult : public jitnodes::RenderResult {
    public:
        // `boost` is what readFloatPixels applies; the image and readPixels stay as drawn. readPixels clamps a float picture to 8 bits.
        BlendRenderResult(jitnodes::RenderView view, BLImage image, HighlightBoost boost = {}, std::vector<jitnodes::SceneLight> lights = {})
            : view_(view), image_(std::move(image)), boost_(boost), lights_(std::move(lights)) {}

        const jitnodes::RenderView& drawnAt() const override { return view_; }
        const std::vector<jitnodes::SceneLight>& lights() const override { return lights_; }
        bool readPixels(jitnodes::Image& out) const override;
        bool holdsFloat() const override { return boost_.on() || pixels() == RenderPixels::Float; }
        RenderPixels pixels() const { return image_.format() == BL_FORMAT_PRGB32 ? RenderPixels::Bits8 : RenderPixels::Float; }
        bool readFloatPixels(jitnodes::FloatImage& out) const override;
        // The same as readFloatPixels, always in linear light.
        bool readLinearPixels(jitnodes::FloatImage& out, jitnodes::ThreadPool* pool = nullptr) const;
        const BLImage& image() const { return image_; }

    private:
        // A float picture as drawn.
        bool copyFloats(jitnodes::FloatImage& out, jitnodes::ThreadPool* pool = nullptr) const;

        jitnodes::RenderView view_;
        BLImage image_;
        HighlightBoost boost_;
        std::vector<jitnodes::SceneLight> lights_;
    };

    // The document's renderer: geometry in, a picture out. It draws an artboard of the graph (its rectangle filled with its background colour,
    // transparent when its alpha is 0) and, clipped to it, the shapes of the geometry wired in, each from its fill.* and stroke.* attributes,
    // with the opacity and blend of the layers and groups they lie in (read from the object nodes by uid, so nothing is stamped on the geometry).
    // On a view (the canvas) it draws the background of every artboard, in page order, and the artwork everywhere, clipped to nothing but the
    // picture, which is as big as the render view says. A node whose view was never set (a render to disk, on a copy of the graph) draws its
    // `source`: the artboard (whole, at `outputScale` pixels per point) or the camera (renderCamera, at outputSizeOf) of that node name, or when
    // it is empty (Auto) the active camera, else the active artboard. It reads the artboards and cameras by name (readNodes), so an edit, a key
    // or a rename of one reaches it.
    //
    // The transform of the view must only move and scale (the canvas never turns the page).
    // @reflect ignore=true
    class RenderNode : public jitnodes::RendererNode {
    public:
        RenderNode();

        // Whether this build can draw in floats (NEWUI_BLEND2D_FLOAT). Where it cannot, the `renderer` parameter is kept but does nothing, and the
        // editor does not show it.
        static bool drawsFloat();
        // What a render to disk is drawn in: the `renderer` parameter. The canvas is always drawn in 8 bits.
        RenderPixels pixels() const;

        jitnodes::Value cookValue(jitnodes::CookContext& context, const std::vector<jitnodes::Value>& inputs) override;

        // The layer or group shown on its own: the shapes outside it are drawn faded (Illustrator's isolation mode). 0 shows everything.
        // View state like the render view, so it is never saved, makes no undo step and only drops the cached picture when it changes.
        void setIsolated(std::uint32_t uid);
        std::uint32_t isolated() const { return isolated_.load(); }

        // Geometry to draw instead of what is wired in: how the canvas shows a node the user chose to display (Display Node on a layer) through the
        // document's renderer. View state like the above; null draws the wired-in geometry again. The picture is dropped when the handle changes.
        void setPreview(const jitnodes::GeometryHandle& geometry);

        // The document's artboards by node name: the active one (what the page is; empty, or a name no artboard has, is the first) and all of
        // them in page order, and the active camera's (empty: there is none). View state like the above; SketchDocument keeps it up to date.
        void setSheets(const std::string& active, const std::vector<std::string>& all, const std::string& camera);

        // A picture to hand on instead of drawing one: the averaged picture of a frame with motion blur (motionblur::expose). View state like
        // the above, set on the copy a render works on; null draws again.
        void setExposure(const jitnodes::ImageHandle& picture);
        // The camera a node whose view was never set draws in `root`: its `source`, or the active camera; invalidNodeId when it draws an artboard.
        jitnodes::NodeId cameraIn(const jitnodes::Network& root) const;

        // Draws `geometry` (null draws the empty page) as this node would at `view`, clipped to one artboard (`page`; null is the active one) and
        // in the node's kind (full or proxy), and
        // returns the picture without touching the node's cooked result or cache: how something with a transform of its own (the graph view's
        // page preview) asks the renderer for a picture, the second render view of decision D. The view maps document points to pixels, so an
        // artboard's top-left lands where the view puts it. `root` is the root network the artboard and the object nodes (for
        // opacity and blend) are looked up in; `isolated` is the uid of the group shown on its own, or 0. Throws std::runtime_error for a view
        // that is empty, too big or turned.
        // Drawn in 8 bits unless `pixels` says otherwise; the same for renderCamera.
        std::shared_ptr<const BlendRenderResult> renderAt(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                          const jitnodes::Network* root, std::uint32_t isolated = 0, const Artboard* page = nullptr,
                                                          RenderPixels pixels = RenderPixels::Bits8) const;

        // Draws what `camera` sees into a picture of width x height pixels, as renderAt does otherwise: how a render, the camera view and
        // the camera preview get it. In one pass (a BlendRenderResult) unless the camera's haze or focus or a brightness changes a plane: then plane by
        // plane, put together in float (planecompositor). Neighbouring planes that nothing changes are drawn together. Without `boosted` the
        // highlight boost is left out. The result has the lights the camera sees, and how much of each is covered (SceneLights); so has a picture of
        // one artboard. A light never makes it draw plane by plane.
        jitnodes::ImageHandle renderCamera(const jitnodes::GeometryHandle& geometry, const Camera& camera, int width, int height,
                                           const jitnodes::Network* root, std::uint32_t isolated = 0, bool boosted = true,
                                           RenderPixels pixels = RenderPixels::Bits8) const;

    protected:
        RenderNode(const char* typeName);

        // Draws the geometry clipped to `clip` (document points), the document's origin at pixel (originX, originY). The full renderer fills and
        // strokes each shape with the effects of the objects it lies in.
        virtual void paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& clip, double originX, double originY,
                                  double scale, const jitnodes::Network* root, std::uint32_t isolated) const;
        // False for a renderer that always draws in one pass.
        virtual bool drawsPlanes() const { return true; }

        void readNodes(std::set<std::string>& names) const override;
        void readNodeRenamed(const std::string& from, const std::string& to) override;
        void stringChanged(const std::string& name) override;

    private:
        HighlightBoost boost() const { return {getFloat("highlightThreshold"), getFloat("highlightGain")}; }
        std::string activeArtboardName() const;
        std::string activeCameraName() const;
        void checkSize(int width, int height) const;
        Artboard activeArtboardIn(const jitnodes::Network* root) const;
        // Draws the backgrounds of `pages` and the geometry over them, clipped to `clip` (document points; null: the whole picture).
        std::shared_ptr<const BlendRenderResult> draw(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                      const std::vector<Artboard>& pages, const BLRect* clip, const jitnodes::Network* root,
                                                      std::uint32_t isolated, RenderPixels pixels) const;

        std::atomic<std::uint32_t> isolated_{0};
        mutable std::mutex viewStateMutex_;
        jitnodes::GeometryHandle preview_;
        jitnodes::ImageHandle exposure_;
        std::string activeArtboard_;
        std::vector<std::string> artboards_;
        std::string activeCamera_;
    };

    // The size in pixels of the picture a render node makes through a camera on `artboard`: its `outputWidth` and `outputHeight`. One that is 0
    // follows from the other by the artboard's aspect; both 0: the artboard's size at `outputScale`.
    BLSizeI outputSizeOf(const jitnodes::Node& render, const Artboard& artboard);

    inline const char* const proxyRenderNodeType = "curvyProxyRender";

    // A renderer that only draws the outline of every shape as a hairline, in the shape's own stroke (else fill) colour: no fills, no opacity or
    // blend, no fading. It cooks in a fraction of the time on a heavy document, and works the same way for the canvas and its tools.
    // @reflect ignore=true
    class ProxyRenderNode : public RenderNode {
    public:
        ProxyRenderNode();

    protected:
        void paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY, double scale,
                          const jitnodes::Network* root, std::uint32_t isolated) const override;
        bool drawsPlanes() const override { return false; }
    };

    void registerRenderNode();

}
