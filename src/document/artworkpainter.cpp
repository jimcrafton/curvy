#include "curvy/document/artworkpainter.h"

#include "curvy/document/blendmodes.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/paintcolumns.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/floatImage.h>
#include <jitnodes/geo/raster.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>

namespace curvy {

    namespace {

        // The document's graph cooks on one thread; what is done for thousands of shapes, or hundreds of thousands of sprites, is done on a pool
        // that every renderer shares (parallelFor may be called from several threads at once).
        jitnodes::ThreadPool& painterPool() {
            static jitnodes::ThreadPool pool(std::clamp<std::size_t>(std::thread::hardware_concurrency(), 2, 8) - 1);
            return pool;
        }

        constexpr std::size_t kRun = 256;

        std::size_t runsOf(std::size_t count) { return (count + kRun - 1) / kRun; }

        // Calls work(run, first, last) for runs of kRun of `count` things, on several threads when there is more than one run.
        void inRuns(std::size_t count, const std::function<void(std::size_t, std::size_t, std::size_t)>& work) {
            const auto one = [&](std::size_t run) { work(run, run * kRun, (std::min)(count, (run + 1) * kRun)); };
            if (runsOf(count) > 1) {
                painterPool().parallelFor(runsOf(count), one);
            } else if (count > 0) {
                one(0);
            }
        }

        struct Level {
            const jitnodes::Network* network = nullptr;
            std::uint64_t around = 0;   // the place of what holds the network
        };

        void collectLevel(const Level& level, const std::unordered_set<std::uint32_t>* only, std::vector<ArtworkPainter::Effect>& found,
                          std::vector<Level>& inside) {
            for (const jitnodes::NodeId id : level.network->nodeIds()) {
                const jitnodes::Node& node = level.network->node(id);
                const jitnodes::Network* child = node.childNetwork();
                const bool object = node.typeName() == objectNodeType;
                if ((child == nullptr && !object) || (only != nullptr && only->count(node.uid()) == 0)) {
                    continue;
                }
                const std::uint64_t place = ArtworkPainter::placeIn(level.around, node.uid());
                if (object) {
                    ArtworkPainter::Effect effect;
                    effect.uid = node.uid();
                    effect.place = place;
                    effect.opacity = std::clamp(node.getFloat("opacity"), 0.0f, 1.0f);
                    effect.blend = int(node.getFloat("blend") + 0.5f);
                    if (effect.opacity < 1.0f || effect.blend != 0) {
                        found.push_back(effect);
                    }
                }
                if (child != nullptr) {
                    inside.push_back({child, place});
                }
            }
        }

        // Of every object in `root`, or only of those with these uids and what is around them.
        ArtworkPainter::EffectMap collectEffects(const jitnodes::Network& root, const std::unordered_set<std::uint32_t>* only) {
            ArtworkPainter::EffectMap out;
            std::vector<Level> levels = {{&root, ArtworkPainter::kRootPlace}};
            while (!levels.empty()) {
                std::vector<std::vector<ArtworkPainter::Effect>> found(runsOf(levels.size()));
                std::vector<std::vector<Level>> inside(found.size());
                inRuns(levels.size(), [&](std::size_t run, std::size_t first, std::size_t last) {
                    for (std::size_t i = first; i < last; ++i) {
                        collectLevel(levels[i], only, found[run], inside[run]);
                    }
                });
                levels.clear();
                for (std::size_t run = 0; run < found.size(); ++run) {
                    for (const ArtworkPainter::Effect& effect : found[run]) {
                        out[effect.place] = effect;
                    }
                    levels.insert(levels.end(), inside[run].begin(), inside[run].end());
                }
            }
            return out;
        }

        // The uids of the objects around the shapes, which their keys start with.
        std::unordered_set<std::uint32_t> uidsAround(const std::vector<jitnodes::ShapeRange>& shapes) {
            std::vector<std::vector<std::uint32_t>> found(runsOf(shapes.size()));
            inRuns(shapes.size(), [&](std::size_t run, std::size_t first, std::size_t last) {
                std::string_view before;
                for (std::size_t s = first; s < last; ++s) {
                    const std::string_view key = shapes[s].key;
                    const std::size_t end = key.rfind('/');
                    const std::string_view around = end == std::string_view::npos ? std::string_view() : key.substr(0, end);
                    if (!around.empty() && around != before) {
                        const std::vector<std::uint32_t> uids = SketchDocument::uidsOfShapeKey(std::string(around));
                        found[run].insert(found[run].end(), uids.begin(), uids.end());
                        before = around;
                    }
                }
                std::sort(found[run].begin(), found[run].end());
                found[run].erase(std::unique(found[run].begin(), found[run].end()), found[run].end());
            });
            std::unordered_set<std::uint32_t> uids;
            for (const std::vector<std::uint32_t>& run : found) {
                uids.insert(run.begin(), run.end());
            }
            return uids;
        }

        std::vector<jitnodes::ShapeRange> shownShapes(const BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& all,
                                                      const BLRect& page, double originX, double originY, double scale, const BLBox* visible);

        void drawShapes(BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& shapes, const BLRect& page,
                        double originX, double originY, double scale, const ArtworkPainter::EffectMap& effectMap,
                        const std::function<bool(const std::string&)>& dimmed, const BLBox* visible);
        void drawSplats(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale);

    }

    BLFormat ArtworkPainter::formatOf(const BLContext& ctx) {
        const BLImage* target = ctx.target_image();
        return target != nullptr ? target->format() : BL_FORMAT_PRGB32;
    }

    float ArtworkPainter::brightened(float channel, float stops) {
        return stops == 0.0f ? channel : jitnodes::FloatImage::linearToSrgb(jitnodes::FloatImage::srgbToLinear(channel) * std::exp2(stops));
    }

    BLVar ArtworkPainter::styleFor(const BLContext& ctx, float r, float g, float b, float a, float stops) {
        r = brightened(r, stops);
        g = brightened(g, stops);
        b = brightened(b, stops);
#ifdef NEWUI_BLEND2D_FLOAT
        if (formatOf(ctx) == BL_FORMAT_PRGB128F) {
            return BLVar(BLRgba(r, g, b, std::clamp(a, 0.0f, 1.0f)));
        }
#else
        (void)ctx;
#endif
        const auto byte = [](float v) { return std::uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return BLVar(BLRgba32((byte(a) << 24) | (byte(r) << 16) | (byte(g) << 8) | byte(b)));
    }

    ArtworkPainter::EffectMap ArtworkPainter::effectsOf(const jitnodes::Network& root) {
        return collectEffects(root, nullptr);
    }

    void ArtworkPainter::paint(BLContext& ctx, const jitnodes::Geometry& geo, const BLRect& page, double originX, double originY, double scale,
                               const jitnodes::Network* root, const std::function<bool(const std::string&)>& dimmed) {
        const std::vector<jitnodes::ShapeRange> shapes = shownShapes(ctx, geo, geo.shapes(), page, originX, originY, scale, nullptr);
        EffectMap effects;
        if (root != nullptr && !shapes.empty()) {
            const std::unordered_set<std::uint32_t> uids = uidsAround(shapes);
            effects = collectEffects(*root, &uids);
        }
        drawShapes(ctx, geo, shapes, page, originX, originY, scale, effects, dimmed, nullptr);
        drawSplats(ctx, geo, page, originX, originY, scale);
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
            effects[s] = effectsOfKey(std::string(shapes[s].key), effectMap);
        }
        return effects;
    }

    BLContextCreateInfo ArtworkPainter::contextFor(const jitnodes::Geometry& geo, bool floats) {
        BLContextCreateInfo info{};
        info.thread_count = floats || geo.primitiveCount() > 1000 ? std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u) : 0u;
        return info;
    }

    std::vector<ArtworkPainter::Effect> ArtworkPainter::effectsOfKey(const std::string& key, const EffectMap& effectMap) {
        std::vector<Effect> effects;
        const std::vector<std::uint32_t> uids = SketchDocument::uidsOfShapeKey(key);
        std::uint64_t place = ArtworkPainter::kRootPlace;
        for (std::size_t k = 0; k + 1 < uids.size(); ++k) {   // the last uid is the generator itself
            place = ArtworkPainter::placeIn(place, uids[k]);
            const auto found = effectMap.find(place);
            if (found != effectMap.end()) {
                effects.push_back(found->second);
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

        const BLFormat format = ArtworkPainter::formatOf(ctx);
        BLImage image(settings.width, settings.height, format);
        BLImageData data;
        if (image.make_mutable(&data) != BL_SUCCESS) {
            return;
        }
        const auto copyRows = [&](const auto* pixels, std::size_t across) {
            for (int row = 0; row < settings.height; ++row) {
                std::memcpy(static_cast<std::uint8_t*>(data.pixel_data) + intptr_t(row) * data.stride, pixels + std::size_t(row) * across, across * sizeof(*pixels));
            }
        };
        if (format == BL_FORMAT_PRGB32) {
            copyRows(jitnodes::renderSplats(geo, settings, &painterPool()).pixels.data(), std::size_t(settings.width));
        } else {
            copyRows(jitnodes::renderSplatsFloat(geo, settings, &painterPool()).rgba.data(), std::size_t(settings.width) * 4u);
        }
        ctx.save();
        ctx.clip_to_rect(sheet);
        ctx.set_comp_op(settings.additive ? BL_COMP_OP_PLUS : BL_COMP_OP_SRC_OVER);
        ctx.blit_image(BLPointI(x0, y0), image);
        ctx.restore();
    }

    // The part of `sheet` that the target of `ctx` has, in the coordinates it is drawn in.
    BLBox shownOf(const BLContext& ctx, const BLRect& sheet) {
        BLBox box(sheet.x, sheet.y, sheet.x + sheet.w, sheet.y + sheet.h);
        const BLMatrix2D m = ctx.final_transform();
        if (m.m00 == 1.0 && m.m01 == 0.0 && m.m10 == 0.0 && m.m11 == 1.0) {
            box.x0 = (std::max)(box.x0, -m.m20);
            box.y0 = (std::max)(box.y0, -m.m21);
            box.x1 = (std::min)(box.x1, ctx.target_width() - m.m20);
            box.y1 = (std::min)(box.y1, ctx.target_height() - m.m21);
        }
        return box;
    }

    // Those of `all` that reach the page, the target of `ctx` and `visible`. Goes by the points alone, handles included, which the outline
    // stays within; a miter reaches further than half the width.
    std::vector<jitnodes::ShapeRange> shownShapes(const BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& all,
                                                  const BLRect& page, double originX, double originY, double scale, const BLBox* visible) {
        std::vector<jitnodes::ShapeRange> shapes;
        if (geo.primitiveCount() == 0 || !geo.hasPointAttrib("x")) {
            return shapes;
        }
        BLBox shown = shownOf(ctx, inPixels(page, originX, originY, scale));
        if (visible != nullptr) {
            shown = BLBox((std::max)(shown.x0, visible->x0), (std::max)(shown.y0, visible->y0), (std::min)(shown.x1, visible->x1), (std::min)(shown.y1, visible->y1));
        }
        const jitnodes::AttribArray* widths = geo.findAttrib(jitnodes::AttribClass::primitive, "stroke.width");
        const float* strokeW = widths != nullptr ? widths->floats().data() : nullptr;
        const float* px = geo.x();
        const float* py = geo.y();
        for (const jitnodes::ShapeRange& shape : all) {
            float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
            for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                const jitnodes::Primitive& prim = geo.primitives()[p];
                for (std::uint32_t k = prim.start; k < prim.start + prim.count; ++k) {
                    x0 = (std::min)(x0, px[k]);
                    y0 = (std::min)(y0, py[k]);
                    x1 = (std::max)(x1, px[k]);
                    y1 = (std::max)(y1, py[k]);
                }
            }
            const double grow = 1.0 + (strokeW != nullptr ? 2.5 * (std::max)(double(strokeW[shape.first]), 0.0) * scale : 0.0);
            if (originX + double(x1) * scale + grow >= shown.x0 && originX + double(x0) * scale - grow <= shown.x1 &&
                originY + double(y1) * scale + grow >= shown.y0 && originY + double(y0) * scale - grow <= shown.y1) {
                shapes.push_back(shape);
            }
        }
        return shapes;
    }

    // Calls `draw` with a context whose pixels are added to `target` in the end, for the part of `reach` it shows; with float pixels their
    // colours are then multiplied by `brighter`.
    void drawInLayer(BLContext& target, const BLBox& reach, float brighter, const std::function<void(BLContext&)>& draw) {
        const BLBox shown = shownOf(target, BLRect(reach.x0, reach.y0, reach.x1 - reach.x0, reach.y1 - reach.y0));
        const double x0 = std::floor(shown.x0), y0 = std::floor(shown.y0), x1 = std::ceil(shown.x1), y1 = std::ceil(shown.y1);
        if (!(x1 > x0) || !(y1 > y0)) {
            return;
        }
        BLImage layer(int(x1 - x0), int(y1 - y0), ArtworkPainter::formatOf(target));
        BLContext inner(layer);
        inner.clear_all();
        inner.translate(-x0, -y0);
        draw(inner);
        inner.end();
#ifdef NEWUI_BLEND2D_FLOAT
        BLImageData data;
        if (brighter != 1.0f && layer.format() == BL_FORMAT_PRGB128F && layer.make_mutable(&data) == BL_SUCCESS) {
            for (int y = 0; y < data.size.h; ++y) {
                float* pixel = reinterpret_cast<float*>(static_cast<std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
                for (int x = 0; x < data.size.w; ++x, pixel += 4) {
                    pixel[0] *= brighter;
                    pixel[1] *= brighter;
                    pixel[2] *= brighter;
                }
            }
        }
#else
        (void)brighter;
#endif
        target.blit_image(BLPointI(int(x0), int(y0)), layer);
    }

    // A path filled or stroked with a gradient; `width` is the stroke's in pixels, 0 for a fill, and `toPixels` leads from the geometry's units.
    // `stops` is the paint's intensity.
    void drawGradient(BLContext& target, const BLPath& path, const PaintColumns::Placed& placed, const BLMatrix2D& toPixels, float alpha, float stops,
                      double width, BLFillRule rule) {
        const bool floats = ArtworkPainter::formatOf(target) != BL_FORMAT_PRGB32;
        BLBox reach;
        if (path.get_bounding_box(&reach) != BL_SUCCESS) {
            return;
        }
        reach = BLBox(reach.x0 - 1.0 - width * 2.0, reach.y0 - 1.0 - width * 2.0, reach.x1 + 1.0 + width * 2.0, reach.y1 + 1.0 + width * 2.0);
        const auto solid = [&](BLContext& ctx, const GradientStop& color) { return ArtworkPainter::styleFor(ctx, color.r, color.g, color.b, color.a * alpha); };

        if (width > 0.0 && placed.gradient.alongStroke) {
            const auto pieces = [&](BLContext& ctx) {
                ctx.set_stroke_width(width);
                for (const Gradient::Piece& piece : placed.gradient.piecesAlong(path, 0.5, 0.35, stops)) {
                    if (piece.disc) {
                        ctx.fill_circle(BLCircle(piece.from.x, piece.from.y, width * 0.5), solid(ctx, piece.color));
                    } else {
                        ctx.stroke_line(piece.from, piece.to, solid(ctx, piece.color));
                    }
                }
            };
            const Gradient::Stops& colors = placed.gradient.stops;
            if (alpha >= 1.0f && std::all_of(colors.begin(), colors.end(), [](const GradientStop& stop) { return stop.a >= 1.0f; })) {
                pieces(target);
            } else {
                // Each piece replaces what it covers of the one before it, or the overlaps would show.
                drawInLayer(target, reach, 1.0f, [&](BLContext& ctx) {
                    ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
                    pieces(ctx);
                });
            }
            return;
        }

        const auto draw = [&](BLContext& ctx, const auto& style) {
            if (width > 0.0) {
                ctx.set_stroke_width(width);
                ctx.stroke_path(path, style);
            } else {
                ctx.set_fill_rule(rule);
                ctx.fill_path(path, style);
            }
        };
        const bool function = placed.gradient.kind == Gradient::Kind::Function;
        if (function || (placed.gradient.kind == Gradient::Kind::Points && !placed.flat)) {
            BLMatrix2D place = placed.toPage;
            place.post_transform(toPixels);
            const double density = std::sqrt(std::fabs(place.m00 * place.m11 - place.m01 * place.m10));
            if (!(density > 0.0)) {
                return;
            }
            // A function larger than a picture can be is drawn where the target shows it.
            const BLBox& box = placed.box;
            std::optional<BLBox> shown;
            if (BLMatrix2D back = place; function && (std::max)(box.x1 - box.x0, box.y1 - box.y0) * density > 2000.0 && back.invert() == BL_SUCCESS) {
                const BLSize size = target.target_size();
                const double x0 = (std::max)(reach.x0, -1.0), y0 = (std::max)(reach.y0, -1.0), x1 = (std::min)(reach.x1, size.w + 1.0), y1 = (std::min)(reach.y1, size.h + 1.0);
                if (x0 >= x1 || y0 >= y1) {
                    return;
                }
                shown = BLBox(1e300, 1e300, -1e300, -1e300);
                for (const BLPoint corner : {BLPoint(x0, y0), BLPoint(x1, y0), BLPoint(x0, y1), BLPoint(x1, y1)}) {
                    const BLPoint p = back.map_point(corner);
                    *shown = BLBox((std::min)(shown->x0, p.x), (std::min)(shown->y0, p.y), (std::max)(shown->x1, p.x), (std::max)(shown->y1, p.y));
                }
            }
            const Gradient::DrawnPicture picture = placed.gradient.drawnPicture(box, width * 2.0 / density, density, false, stops, ArtworkPainter::formatOf(target),
                                                                                shown ? &*shown : nullptr);
            BLMatrix2D whole = picture.place();
            whole.post_transform(place);
            target.save();
            target.set_global_alpha(target.global_alpha() * alpha);
            target.set_hint(BL_CONTEXT_HINT_PATTERN_QUALITY, BL_PATTERN_QUALITY_BILINEAR);
            draw(target, BLPattern(picture.image, BL_EXTEND_MODE_PAD, whole));
            target.restore();
            return;
        }
        const Gradient::Stops colors = placed.gradient.drawnStops(stops);
        if (placed.flat) {
            draw(target, solid(target, colors.back()));
            return;
        }
        // A gradient's own stops go no higher than white: a brighter one is drawn darker and made brighter afterwards.
        float peak = 1.0f;
        for (const GradientStop& color : colors) {
            peak = floats ? (std::max)({peak, color.r, color.g, color.b}) : peak;
        }
        BLGradient style;
        if (placed.gradient.kind == Gradient::Kind::Radial) {
            const double radius = std::hypot(placed.end.x - placed.start.x, placed.end.y - placed.start.y);
            style.create(BLRadialGradientValues(placed.start.x, placed.start.y, placed.focus().x, placed.focus().y, radius));
        } else if (placed.gradient.kind == Gradient::Kind::Conic) {
            style.create(BLConicGradientValues(placed.start.x, placed.start.y, std::atan2(placed.end.y - placed.start.y, placed.end.x - placed.start.x)));
        } else {
            style.create(BLLinearGradientValues(placed.start.x, placed.start.y, placed.end.x, placed.end.y));
        }
        const BLExtendMode modes[] = {BL_EXTEND_MODE_PAD, BL_EXTEND_MODE_REPEAT, BL_EXTEND_MODE_REFLECT};
        style.set_extend_mode(modes[int(placed.gradient.spread)]);
        // Of several stops at 1 Blend2D goes on with the first; what is past the end has the last one's colour.
        constexpr double kBeforeEnd = 1.0 - 1e-4;
        for (const GradientStop& color : colors) {
            const auto part = [](float value) { return std::uint32_t(std::clamp(value, 0.0f, 1.0f) * 65535.0f + 0.5f); };
            style.add_stop(&color == &colors.back() ? color.offset : (std::min)(color.offset, kBeforeEnd), BLRgba64(part(color.r / peak), part(color.g / peak), part(color.b / peak), part(color.a * alpha)));
        }
        BLMatrix2D place = placed.place();
        place.post_transform(toPixels);
        style.set_transform(place);
        if (peak > 1.0f) {
            drawInLayer(target, reach, peak, [&](BLContext& ctx) { draw(ctx, style); });
        } else {
            draw(target, style);
        }
    }

    // A picture in its box: `path` is the box's outline in the target's pixels.
    void drawPicture(BLContext& ctx, const PictureColumns& pictures, std::uint32_t primitive, const BLPath& path, double originX, double originY, double scale,
                     double alpha) {
        const PictureColumns::Fill fill = pictures.at(primitive);
        const PictureHandle picture = pictures::find(fill.key);
        const auto placedAt = [&](double width, double height) {
            std::optional<BLMatrix2D> place = pictures.placeOf(primitive, width, height);
            if (place) {
                place->post_scale(scale);
                place->post_translate(originX, originY);
            }
            return place;
        };
        if (picture != nullptr) {
            const std::optional<BLMatrix2D> whole = placedAt(picture->width(), picture->height());
            if (!whole) {
                return;
            }
            // The level with at least as many pixels as the target has for it; without smoothing the pixels themselves.
            const double shown = (std::max)(std::hypot(whole->m00, whole->m01), std::hypot(whole->m10, whole->m11));
            const int level = fill.smooth && shown > 0.0 && shown < 1.0 ? int(std::floor(std::log2(1.0 / shown))) : 0;
            const BLImage image = picture->pixels(level);
            const std::optional<BLMatrix2D> place = image.is_empty() ? std::nullopt : placedAt(image.width(), image.height());
            if (place) {
                ctx.save();
                ctx.set_global_alpha(alpha * fill.opacity);
                ctx.set_hint(BL_CONTEXT_HINT_PATTERN_QUALITY, fill.smooth ? BL_PATTERN_QUALITY_BILINEAR : BL_PATTERN_QUALITY_NEAREST);
                ctx.set_fill_rule(BL_FILL_RULE_NON_ZERO);
                ctx.fill_path(path, BLPattern(image, BL_EXTEND_MODE_PAD, *place));
                ctx.restore();
                return;
            }
        }
        // Missing: its box, crossed out.
        ctx.save();
        ctx.set_global_alpha(alpha);
        ctx.fill_path(path, BLRgba32(0x40808080u));
        ctx.set_stroke_width(1.0);
        ctx.stroke_path(path, BLRgba32(0xFFC0392Bu));
        if (path.size() >= 4) {
            const BLPoint* corner = path.vertex_data();
            ctx.stroke_line(corner[0], corner[2], BLRgba32(0xFFC0392Bu));
            ctx.stroke_line(corner[1], corner[3], BLRgba32(0xFFC0392Bu));
        }
        ctx.restore();
    }

    void drawShapes(BLContext& ctx, const jitnodes::Geometry& geo, const std::vector<jitnodes::ShapeRange>& all, const BLRect& page,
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
        const float* fillStops = column("fill.intensity");
        const float* strokeStops = column("stroke.intensity");

        const BLRect sheet = inPixels(page, originX, originY, scale);
        const auto fillStyle = [&](std::size_t i) {
            return ArtworkPainter::styleFor(ctx, fillR[i], fillG[i], fillB[i], fillA[i], fillStops != nullptr ? fillStops[i] : 0.0f);
        };
        const auto strokeStyle = [&](std::size_t i) {
            return ArtworkPainter::styleFor(ctx, strokeR[i], strokeG[i], strokeB[i], strokeA[i], strokeStops != nullptr ? strokeStops[i] : 0.0f);
        };

        const std::vector<jitnodes::ShapeRange> shapes = shownShapes(ctx, geo, all, page, originX, originY, scale, visible);
        if (shapes.empty()) {
            return;
        }

        // One path per shape, so the primitives of a compound shape (a ring and its counter) fill together and leave the hole open; the shape
        // takes the look of its first primitive.
        std::vector<BLPath> paths(shapes.size());
        const ShapeGeometry shapeGeometry(geo);
        inRuns(shapes.size(), [&](std::size_t, std::size_t first, std::size_t last) {
            for (std::size_t s = first; s < last; ++s) {
                paths[s] = shapeGeometry.path(shapes[s], originX, originY, scale);
            }
        });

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
        const PictureColumns pictureColumns(geo);
        PaintColumns fillPaints(geo, "fill"), strokePaints(geo, "stroke");
        const BLMatrix2D toPixels(scale, 0.0, 0.0, scale, originX, originY);

        const auto paintShape = [&](BLContext& target, std::size_t s) {
            const std::size_t i = shapes[s].first;
            const BLPath& path = paths[s];
            if (path.is_empty()) {
                return;
            }
            if (!faded.empty() && faded[s] != 0) {
                target.set_global_alpha(fadedAlpha);
            }
            if (fillA != nullptr && fillA[i] > 0.0f) {
                const BLFillRule rule = evenOdd != nullptr && evenOdd[i] != 0.0f ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO;
                if (fillPaints.on(std::uint32_t(i))) {
                    drawGradient(target, path, fillPaints.at(shapes[s]), toPixels, fillA[i], fillStops != nullptr ? fillStops[i] : 0.0f, 0.0, rule);
                } else {
                    target.set_fill_rule(rule);
                    target.fill_path(path, fillStyle(i));
                }
            }
            if (pictureColumns.on(std::uint32_t(i))) {
                drawPicture(target, pictureColumns, std::uint32_t(i), path, originX, originY, scale, !faded.empty() && faded[s] != 0 ? fadedAlpha : 1.0);
            }
            if (strokeA != nullptr && strokeA[i] > 0.0f && strokeW[i] > 0.0f) {
                const double width = double(strokeW[i]) * scale;
                if (strokePaints.on(std::uint32_t(i))) {
                    drawGradient(target, path, strokePaints.at(shapes[s]), toPixels, strokeA[i], strokeStops != nullptr ? strokeStops[i] : 0.0f, width,
                                 BL_FILL_RULE_NON_ZERO);
                } else {
                    target.set_stroke_width(width);
                    target.stroke_path(path, strokeStyle(i));
                }
            }
            target.set_global_alpha(1.0);
        };

        // How many shapes from `s` on are letters of one text with one opaque fill and nothing else, which can be filled together.
        const auto lettersFrom = [&](std::size_t s, std::size_t last) {
            constexpr float opaque = 254.5f / 255.0f;
            const auto plain = [&](std::size_t k) {
                const std::size_t i = shapes[k].first;
                return fillA != nullptr && fillA[i] >= opaque && (strokeA == nullptr || strokeA[i] <= 0.0f || strokeW[i] <= 0.0f) &&
                       (evenOdd == nullptr || evenOdd[i] == 0.0f) && !fillPaints.on(std::uint32_t(i));
            };
            const auto sameFill = [&](std::size_t a, std::size_t b) {
                const std::size_t i = shapes[a].first, j = shapes[b].first;
                return fillR[i] == fillR[j] && fillG[i] == fillG[j] && fillB[i] == fillB[j] && (fillStops == nullptr || fillStops[i] == fillStops[j]);
            };
            const std::string_view text = PaintColumns::textOfLetter(shapes[s].key);
            std::size_t end = s + 1;
            if (!text.empty() && plain(s)) {
                while (end < last && PaintColumns::textOfLetter(shapes[end].key) == text && plain(end) && sameFill(s, end) && (faded.empty() || faded[end] == faded[s])) {
                    ++end;
                }
            }
            return end - s;
        };

        const auto paintShapes = [&](BLContext& target, std::size_t first, std::size_t last) {
            for (std::size_t s = first; s < last;) {
                const std::size_t letters = lettersFrom(s, last);
                if (letters == 1) {
                    paintShape(target, s);
                } else {
                    BLPath joined;
                    for (std::size_t k = s; k < s + letters; ++k) {
                        joined.add_path(paths[k]);
                    }
                    const std::size_t i = shapes[s].first;
                    target.set_global_alpha(!faded.empty() && faded[s] != 0 ? fadedAlpha : 1.0);
                    target.set_fill_rule(BL_FILL_RULE_NON_ZERO);
                    target.fill_path(joined, fillStyle(i));
                    target.set_global_alpha(1.0);
                }
                s += letters;
            }
        };

        // Paints shapes [first, last) at `depth` into `target`, whose pixel (0, 0) is (offsetX, offsetY) of the page-space the paths are in.
        // A run of consecutive shapes in one effect object is painted into a layer of its own (the run's bounds, inside `limit`) and
        // composited with the object's opacity and blend, so the object fades and blends as one.
        const std::function<void(BLContext&, std::size_t, std::size_t, std::size_t, const BLBox&)> paintRange =
            [&](BLContext& target, std::size_t first, std::size_t last, std::size_t depth, const BLBox& limit) {
                std::size_t s = first;
                while (s < last) {
                    if (effects[s].size() <= depth) {
                        std::size_t plain = s + 1;
                        while (plain < last && effects[plain].size() <= depth) {
                            ++plain;
                        }
                        paintShapes(target, s, plain);
                        s = plain;
                        continue;
                    }
                    const Effect& effect = effects[s][depth];
                    std::size_t end = s + 1;
                    while (end < last && effects[end].size() > depth && effects[end][depth].place == effect.place) {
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
                        BLImage layer(int(box.x1 - box.x0), int(box.y1 - box.y0), ArtworkPainter::formatOf(ctx));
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
            paintShapes(ctx, 0, shapes.size());
        } else {
            // Layers are kept inside the page, which is what the clip shows anyway, on whole pixels so each lands where it was drawn.
            paintRange(ctx, 0, shapes.size(), 0,
                       BLBox(std::floor(sheet.x), std::floor(sheet.y), std::ceil(sheet.x + sheet.w), std::ceil(sheet.y + sheet.h)));
        }
        ctx.restore();
    }

    }

}
