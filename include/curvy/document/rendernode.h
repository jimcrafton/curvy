#pragma once

#include <jitnodes/graph/renderer.h>

#include <blend2d/blend2d.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace curvy {

    inline const char* const renderNodeType = "curvyRender";
    // On the root network's render node, the document's display node: the end of the graph, after the layers' merge.
    inline const char* const rootRenderTag = "document:render";

    // A picture a Blend2D renderer made: the BLImage itself (premultiplied ARGB), shared and never changed after the render, so a viewer that knows
    // this type blits it without a copy and anything else reads the pixels.
    // @reflect ignore=true
    class BlendRenderResult : public jitnodes::RenderResult {
    public:
        BlendRenderResult(jitnodes::RenderView view, BLImage image) : view_(view), image_(std::move(image)) {}

        const jitnodes::RenderView& drawnAt() const override { return view_; }
        bool readPixels(jitnodes::Image& out) const override;
        const BLImage& image() const { return image_; }

    private:
        jitnodes::RenderView view_;
        BLImage image_;
    };

    // The document's renderer: geometry in, a picture out. It draws the page (a rectangle of `pageWidth` x `pageHeight` points filled with the
    // background colour, transparent when its alpha is 0) and the shapes of the geometry wired in, each from its fill.* and stroke.* attributes,
    // with the opacity and blend of the layers and groups they lie in (read from the object nodes by uid, so nothing is stamped on the geometry).
    // The picture is as big as the render view says; a node whose view was never set (a render to disk, on a copy of the graph) draws the
    // whole page at `outputScale` pixels per point.
    //
    // The transform of the view must only move and scale (the canvas never turns the page).
    // @reflect ignore=true
    class RenderNode : public jitnodes::RendererNode {
    public:
        RenderNode();

        jitnodes::Value cookValue(jitnodes::CookContext& context, const std::vector<jitnodes::Value>& inputs) override;

        // The layer or group shown on its own: the shapes outside it are drawn faded (Illustrator's isolation mode). 0 shows everything.
        // View state like the render view, so it is never saved, makes no undo step and only drops the cached picture when it changes.
        void setIsolated(std::uint32_t uid);
        std::uint32_t isolated() const { return isolated_.load(); }

        // Geometry to draw instead of what is wired in: how the canvas shows a node the user chose to display (Display Node on a layer) through the
        // document's renderer. View state like the above; null draws the wired-in geometry again. The picture is dropped when the handle changes.
        void setPreview(const jitnodes::GeometryHandle& geometry);

        // Draws `geometry` (null draws the empty page) as this node would at `view`, with the node's page settings and kind (full or proxy), and
        // returns the picture without touching the node's cooked result or cache: how something with a transform of its own (the graph view's
        // page preview) asks the renderer for a picture, the second render view of decision D. `root` is the root network the object nodes (for
        // opacity and blend) are looked up in; `isolated` is the uid of the group shown on its own, or 0. Throws std::runtime_error for a view
        // that is empty, too big or turned.
        std::shared_ptr<const BlendRenderResult> renderAt(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                          const jitnodes::Network* root, std::uint32_t isolated = 0) const;

    protected:
        RenderNode(const char* typeName);

        // Draws the geometry into the page. The full renderer fills and strokes each shape with the effects of the objects it lies in.
        virtual void paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX,
                                  double originY, double scale, const jitnodes::Network* root, std::uint32_t isolated) const;

    private:
        std::atomic<std::uint32_t> isolated_{0};
        mutable std::mutex previewMutex_;
        jitnodes::GeometryHandle preview_;
    };

    inline const char* const proxyRenderNodeType = "curvyProxyRender";

    // A renderer that only draws the outline of every shape as a hairline, in the shape's own stroke (else fill) colour: no fills, no opacity or
    // blend, no fading. It cooks in a fraction of the time on a heavy document, and works the same way for the canvas and its tools.
    // @reflect ignore=true
    class ProxyRenderNode : public RenderNode {
    public:
        ProxyRenderNode();

    protected:
        void paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, double pageWidth, double pageHeight, double originX, double originY,
                          double scale, const jitnodes::Network* root, std::uint32_t isolated) const override;
    };

    void registerRenderNode();

}
