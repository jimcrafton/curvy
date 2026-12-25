#include "curvy/document/artworkpainter.h"

#include "curvy/document/blendmodes.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/raster.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace curvy {

    namespace {

        void collectEffects(const jitnodes::Network& network, ArtworkPainter::EffectMap& out) {
            for (const jitnodes::NodeId id : network.nodeIds()) {
                const jitnodes::Node& node = network.node(id);
                if (node.typeName() == objectNodeType) {
                    ArtworkPainter::Effect effect;
                    effect.uid = node.uid();
                    effect.opacity = std::clamp(node.getFloat("opacity"), 0.0f, 1.0f);
                    effect.blend = int(node.getFloat("blend") + 0.5f);
                    if (effect.opacity < 1.0f || effect.blend != 0) {
                        out[effect.uid] = effect;
                    }
                }
                if (const jitnodes::Network* child = node.childNetwork()) {
                    collectEffects(*child, out);
                }
            }
        }

        void drawShapes(BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, const BLRect& page,
                        double originX, double originY, double scale, const ArtworkPainter::EffectMap& effectMap,
                        const std::function<bool(const std::string&)>& dimmed, const BLBox* visible);
        void drawSplats(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale);

    }

    ArtworkPainter::EffectMap ArtworkPainter::effectsOf(const jitnodes::Network& root) {
        EffectMap effects;
        collectEffects(root, effects);
        return effects;
    }

    void ArtworkPainter::paint(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale,
                               const EffectMap& effectMap, const std::function<bool(const std::string&)>& dimmed, const BLBox* visible) {
        drawShapes(ctx, geo, geo.shapes(), page, originX, originY, scale, effectMap, dimmed, visible);
        drawSplats(ctx, geo, page, originX, originY, scale);
    }

    void ArtworkPainter::paintShapes(BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, const BLRect& page,
                                     double originX, double originY, double scale, const EffectMap& effectMap,
                                     const std::function<bool(const std::string&)>& dimmed) {
        drawShapes(ctx, geo, shapes, page, originX, originY, scale, effectMap, dimmed, nullptr);
    }

    std::optional<BLBox> ArtworkPainter::boundsOf(const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, double originX,
                                                  double originY, double scale) {
        if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
            return std::nullopt;
        }
        const jitnodes::AttribArray* widths = geo.findAttrib(jitnodes::AttribClass::primitive, "stroke.width");
        const ShapeGeometry shapeGeometry(geo);
        std::optional<BLBox> box;
        for (const jitnodes::ShapeRange& shape : shapes) {
            const BLPath path = shapeGeometry.path(shape, originX, originY, scale);
            BLBox one;
            if (path.is_empty() || path.get_bounding_box(&one) != BL_SUCCESS) {
                continue;
            }
            const double grow = widths != nullptr ? double((std::max)(widths->floats()[shape.first], 0.0f)) * scale : 0.0;
            one = BLBox(one.x0 - grow, one.y0 - grow, one.x1 + grow, one.y1 + grow);
            box = box ? BLBox((std::min)(box->x0, one.x0), (std::min)(box->y0, one.y0), (std::max)(box->x1, one.x1), (std::max)(box->y1, one.y1)) : one;
        }
        return box;
    }

    std::vector<std::vector<ArtworkPainter::Effect>> ArtworkPainter::effectsAround(const std::vector<jitnodes::ShapeRange>& shapes,
                                                                                   const EffectMap& effectMap) {
        std::vector<std::vector<Effect>> effects(shapes.size());
        if (effectMap.empty()) {
            return effects;
        }
        for (std::size_t s = 0; s < shapes.size(); ++s) {
            const std::vector<std::uint32_t> uids = SketchDocument::uidsOfShapeKey(std::string(shapes[s].key));
            for (std::size_t k = 0; k + 1 < uids.size(); ++k) {   // the last uid is the generator itself
                const auto found = effectMap.find(uids[k]);
                if (found != effectMap.end()) {
                    effects[s].push_back(found->second);
                }
            }
        }
        return effects;
    }

    void ArtworkPainter::paintSplats(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale) {
        drawSplats(ctx, geo, page, originX, originY, scale);
    }

    bool ArtworkPainter::hasSplats(const jitnodes::Geometry& geo) {
        return jitnodes::hasRenderSettings(geo) && geo.findAttrib(jitnodes::AttribClass::point, "radius") != nullptr;
    }

    namespace {

    // The document's graph cooks on one thread; the sprites, hundreds of thousands at a time, are drawn on a pool of their own that every
    // renderer shares (parallelFor may be called from several threads at once).
    jitnodes::ThreadPool& splatPool() {
        static jitnodes::ThreadPool pool(std::clamp<std::size_t>(std::thread::hardware_concurrency(), 2, 8) - 1);
        return pool;
    }

    BLRect inPixels(const BLRect& page, double originX, double originY, double scale) {
        return BLRect(originX + page.x * scale, originY + page.y * scale, page.w * scale, page.h * scale);
    }

    void drawSplats(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale) {
        if (!jitnodes::hasRenderSettings(geo) || geo.findAttrib(jitnodes::AttribClass::point, "radius") == nullptr || !(scale > 0.0)) {
            return;
        }
        // The page's pixels inside the target: the sprites are drawn for those only, so a page zoomed far past the window costs nothing more.
        const BLRect sheet = inPixels(page, originX, originY, scale);
        const int x0 = int((std::max)(std::floor(sheet.x), 0.0));
        const int y0 = int((std::max)(std::floor(sheet.y), 0.0));
        const int x1 = int((std::min)(std::ceil(sheet.x + sheet.w), ctx.target_width()));
        const int y1 = int((std::min)(std::ceil(sheet.y + sheet.h), ctx.target_height()));
        if (x1 <= x0 || y1 <= y0) {
            return;
        }
        jitnodes::RenderSettings settings = jitnodes::renderSettingsFromDetails(geo, x1 - x0, y1 - y0);
        settings.minX = float((x0 - originX) / scale);
        settings.maxX = float((x1 - originX) / scale);
        settings.minY = float((y0 - originY) / scale);
        settings.maxY = float((y1 - originY) / scale);
        settings.yDown = true;
        settings.transparent = true;
        settings.fillShapes = false;   // the shapes are curvy's to draw
        settings.bloomRadius = float(double(settings.bloomRadius) * scale);   // in page points, so the glow keeps its size at every zoom
        const jitnodes::Image sprites = jitnodes::renderSplats(geo, settings, &splatPool());

        BLImage image(sprites.width, sprites.height, BL_FORMAT_PRGB32);
        BLImageData data;
        if (image.make_mutable(&data) != BL_SUCCESS) {
            return;
        }
        for (int row = 0; row < sprites.height; ++row) {
            std::memcpy(static_cast<std::uint8_t*>(data.pixel_data) + intptr_t(row) * data.stride, sprites.pixels.data() + std::size_t(row) * std::size_t(sprites.width),
                        std::size_t(sprites.width) * sizeof(std::uint32_t));
        }
        ctx.save();
        ctx.clip_to_rect(sheet);
        ctx.set_comp_op(settings.additive ? BL_COMP_OP_PLUS : BL_COMP_OP_SRC_OVER);
        ctx.blit_image(BLPointI(x0, y0), image);
        ctx.restore();
    }

    void drawShapes(BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, const BLRect& page,
                    double originX, double originY, double scale, const ArtworkPainter::EffectMap& effectMap,
                    const std::function<bool(const std::string&)>& dimmed, const BLBox* visible) {
        using Effect = ArtworkPainter::Effect;
        if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
            return;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geo.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillR = column("fill.r");
        const float* fillG = column("fill.g");
        const float* fillB = column("fill.b");
        const float* fillA = column("fill.a");
        const float* strokeR = column("stroke.r");
        const float* strokeG = column("stroke.g");
        const float* strokeB = column("stroke.b");
        const float* strokeA = column("stroke.a");
        const float* strokeW = column("stroke.width");
        const float* evenOdd = column("fill.evenOdd");

        const BLRect sheet = inPixels(page, originX, originY, scale);
        const auto packed = [](float r, float g, float b, float a) {
            const auto byte = [](float v) { return std::uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
            return BLRgba32((byte(a) << 24) | (byte(r) << 16) | (byte(g) << 8) | byte(b));
        };

        // One path per shape, so the primitives of a compound shape (a ring and its counter) fill together and leave the hole open; the shape
        // takes the look of its first primitive.
        std::vector<BLPath> paths;
        paths.reserve(shapes.size());
        const ShapeGeometry shapeGeometry(geo);
        for (const jitnodes::ShapeRange& shape : shapes) {
            paths.push_back(shapeGeometry.path(shape, originX, originY, scale));
        }

        const std::vector<std::vector<Effect>> effects = ArtworkPainter::effectsAround(shapes, effectMap);
        const bool anyEffect = std::any_of(effects.begin(), effects.end(), [](const std::vector<Effect>& around) { return !around.empty(); });

        std::vector<char> faded;
        if (dimmed) {
            faded.reserve(shapes.size());
            for (const jitnodes::ShapeRange& shape : shapes) {
                faded.push_back(dimmed(std::string(shape.key)) ? 1 : 0);
            }
        }
        constexpr double fadedAlpha = 0.3;

        const auto paintShape = [&](BLContext& target, std::size_t s) {
            const std::size_t i = shapes[s].first;
            const BLPath& path = paths[s];
            if (path.is_empty()) {
                return;
            }
            if (visible != nullptr) {
                BLBox bounds;
                if (path.get_bounding_box(&bounds) == BL_SUCCESS) {
                    const double grow = strokeW != nullptr && strokeA != nullptr && strokeA[i] > 0.0f ? double(strokeW[i]) * scale : 0.0;
                    if (bounds.x1 + grow < visible->x0 || bounds.x0 - grow > visible->x1 || bounds.y1 + grow < visible->y0 || bounds.y0 - grow > visible->y1) {
                        return;
                    }
                }
            }
            if (!faded.empty() && faded[s] != 0) {
                target.set_global_alpha(fadedAlpha);
            }
            if (fillA != nullptr && fillA[i] > 0.0f) {
                target.set_fill_rule(evenOdd != nullptr && evenOdd[i] != 0.0f ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO);
                target.fill_path(path, packed(fillR[i], fillG[i], fillB[i], fillA[i]));
            }
            if (strokeA != nullptr && strokeA[i] > 0.0f && strokeW[i] > 0.0f) {
                target.set_stroke_width(double(strokeW[i]) * scale);
                target.stroke_path(path, packed(strokeR[i], strokeG[i], strokeB[i], strokeA[i]));
            }
            target.set_global_alpha(1.0);
        };

        // Paints shapes [first, last) at `depth` into `target`, whose pixel (0, 0) is (offsetX, offsetY) of the page-space the paths are in.
        // A run of consecutive shapes in one effect object is painted into a layer of its own (the run's bounds, inside `limit`) and
        // composited with the object's opacity and blend, so the object fades and blends as one.
        const std::function<void(BLContext&, std::size_t, std::size_t, std::size_t, const BLBox&)> paintRange =
            [&](BLContext& target, std::size_t first, std::size_t last, std::size_t depth, const BLBox& limit) {
                std::size_t s = first;
                while (s < last) {
                    if (effects[s].size() <= depth) {
                        paintShape(target, s);
                        ++s;
                        continue;
                    }
                    const Effect& effect = effects[s][depth];
                    std::size_t end = s + 1;
                    while (end < last && effects[end].size() > depth && effects[end][depth].uid == effect.uid) {
                        ++end;
                    }
                    BLBox box(1e30, 1e30, -1e30, -1e30);
                    for (std::size_t k = s; k < end; ++k) {
                        BLBox one;
                        if (!paths[k].is_empty() && paths[k].get_bounding_box(&one) == BL_SUCCESS) {
                            const double grow = strokeW != nullptr && strokeA != nullptr && strokeA[shapes[k].first] > 0.0f ? double(strokeW[shapes[k].first]) * scale : 0.0;
                            box.x0 = (std::min)(box.x0, one.x0 - grow);
                            box.y0 = (std::min)(box.y0, one.y0 - grow);
                            box.x1 = (std::max)(box.x1, one.x1 + grow);
                            box.y1 = (std::max)(box.y1, one.y1 + grow);
                        }
                    }
                    box.x0 = (std::max)(std::floor(box.x0), limit.x0);
                    box.y0 = (std::max)(std::floor(box.y0), limit.y0);
                    box.x1 = (std::min)(std::ceil(box.x1), limit.x1);
                    box.y1 = (std::min)(std::ceil(box.y1), limit.y1);
                    if (box.x1 > box.x0 && box.y1 > box.y0) {
                        BLImage layer(int(box.x1 - box.x0), int(box.y1 - box.y0), BL_FORMAT_PRGB32);
                        BLContext inner(layer);
                        inner.clear_all();
                        inner.translate(-box.x0, -box.y0);
                        paintRange(inner, s, end, depth + 1, box);
                        inner.end();
                        target.set_comp_op(blendmodes::compOp(effect.blend));
                        target.set_global_alpha(double(effect.opacity));
                        target.blit_image(BLPointI(int(box.x0), int(box.y0)), layer);
                        target.set_global_alpha(1.0);
                        target.set_comp_op(BL_COMP_OP_SRC_OVER);
                    }
                    s = end;
                }
            };

        ctx.save();
        ctx.clip_to_rect(sheet);
        if (!anyEffect) {
            for (std::size_t s = 0; s < shapes.size(); ++s) {
                paintShape(ctx, s);
            }
        } else {
            // Layers are kept inside the page, which is what the clip shows anyway, on whole pixels so each lands where it was drawn.
            paintRange(ctx, 0, shapes.size(), 0,
                       BLBox(std::floor(sheet.x), std::floor(sheet.y), std::ceil(sheet.x + sheet.w), std::ceil(sheet.y + sheet.h)));
        }
        ctx.restore();
    }

    }

}
