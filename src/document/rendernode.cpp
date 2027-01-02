#include "curvy/document/rendernode.h"

#include "curvy/document/artworkpainter.h"
#include "curvy/document/graphdocument.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/lightnode.h"
#include "curvy/document/planecompositor.h"
#include "curvy/document/scenelights.h"
#include "curvy/document/shapegeometry.h"

#include <jitnodes/geo/raster.h>
#include <jitnodes/geo/topology.h>
#include <jitnodes/graph/network.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    namespace {

        constexpr int maxRenderSide = 16384;
        constexpr std::uint32_t pasteboardColour = 0xFF535353u;

        // Empty pixels to draw into. A Blend2D picture takes 2 GB at most, which in floats is a quarter of the pixels.
        BLImage canvasOf(int width, int height, RenderPixels pixels) {
            BLFormat format = BL_FORMAT_PRGB32;
#ifdef NEWUI_BLEND2D_FLOAT
            if (pixels == RenderPixels::Float) {
                format = BL_FORMAT_PRGB128F;
            }
#else
            (void)pixels;
#endif
            BLImage image;
            if (image.create(width, height, format) != BL_SUCCESS) {
                throw std::runtime_error("cannot make a " + std::to_string(width) + " x " + std::to_string(height) + " picture" +
                                         (format == BL_FORMAT_PRGB32 ? "" : " in floats: choose the 8-bit renderer or a smaller size"));
            }
            return image;
        }

        BLVar styleOf(const BLContext& ctx, const newui::Color& colour) { return ArtworkPainter::styleFor(ctx, colour.r, colour.g, colour.b, colour.a); }

        // `geometry` with its points turned by `turn`; its widths, radii and colours stay.
        jitnodes::GeometryHandle turned(const jitnodes::GeometryHandle& geometry, const jitnodes::Matrix2D& turn) {
            if (geometry == nullptr || geometry->pointCount() == 0 || !geometry->hasPointAttrib("x")) {
                return geometry;
            }
            auto copy = std::make_shared<jitnodes::Geometry>(*geometry);
            float* x = copy->x();
            float* y = copy->y();
            for (std::size_t i = 0; i < copy->pointCount(); ++i) {
                const auto at = turn.apply(double(x[i]), double(y[i]));
                x[i] = float(at.first);
                y[i] = float(at.second);
            }
            return copy;
        }

        // Which shapes isolating the object `uid` fades; nothing for 0.
        std::function<bool(const std::string&)> outsideOf(std::uint32_t uid) {
            if (uid == 0) {
                return {};
            }
            return [uid](const std::string& key) {
                const std::vector<std::uint32_t> uids = GraphDocument::uidsOfShapeKey(key);
                return std::find(uids.begin(), uids.end(), uid) == uids.end();
            };
        }

        // Stage 1 of docs/image-effects-plan.md 2a for a camera whose haze, or a brightness, changes some plane: the pictures of the planes, for
        // the plane compositor. The geometry is placed for the camera (cameras::parallax) and still has its planes' depths.
        class PlanePictures {
        public:
            PlanePictures(const jitnodes::Geometry& geometry, const Camera& camera, int width, int height, double originX, double originY, double scale,
                          RenderPixels pixels)
                : geometry_(geometry), camera_(camera), pixels_(pixels), width_(width), height_(height), originX_(originX), originY_(originY), scale_(scale),
                  page_(-originX / scale, -originY / scale, double(width) / scale, double(height) / scale), shapes_(lights::shapesWithout(geometry)) {
                if (const auto* depths = geometry.findPointAttrib(planeDepthAttrib)) {
                    depths_ = depths->data();
                }
                if (const auto* stops = geometry.findPointAttrib(planeBrightnessAttrib)) {
                    stops_ = stops->data();
                }
                std::set<std::size_t> lightPoints;
                for (const lights::Point& light : lights::of(geometry)) {
                    lightPoints.insert(light.point);
                }
                for (std::size_t point = 0; depths_ != nullptr && point < geometry.pointCount(); ++point) {
                    if (cameras::sees(camera, double(depths_[point])) && lightPoints.count(point) == 0) {
                        farthest_ = (std::max)(farthest_, double(depths_[point]));
                    }
                }
                // The sheet lies on the artboard's plane; without an edge to it there is nothing to blur.
                backgroundReach_ = camera.outside == CameraOutside::Background ? 0 : apertureAt(0.0).reach();
                looks_.reserve(shapes_.size());
                for (const jitnodes::ShapeRange& shape : shapes_) {
                    const jitnodes::PrimPoints first = geometry.primPoints(geometry.primitives()[shape.first]);
                    looks_.push_back(first.empty() ? Look() : lookOf(first.front()));
                }
                if (ArtworkPainter::hasSplats(geometry)) {
                    sortSplats();
                }
            }

            bool changesAny() const {
                return backgroundChanges() || std::any_of(looks_.begin(), looks_.end(), [](const Look& look) { return look.changed; }) ||
                       std::any_of(splats_.begin(), splats_.end(), [](const auto& group) { return group.first.changed; });
            }

            // Back to front. The background is drawn by `paintBackground`, with the planes that follow it as long as nothing changes them.
            std::vector<RenderedPlane> draw(const std::function<void(BLContext&)>& paintBackground, const ArtworkPainter::EffectMap& effects,
                                            const std::function<bool(const std::string&)>& dimmed, const HighlightBoost& boost) {
                effects_ = effects;
                around_ = ArtworkPainter::effectsAround(shapes_, effects);
                dimmed_ = dimmed;
                boost_ = boost;

                std::size_t unchanged = 0;
                while (!backgroundChanges() && unchanged < shapes_.size()) {
                    const std::size_t end = endOfObject(unchanged, shapes_.size(), 0);
                    if (std::any_of(looks_.begin() + std::ptrdiff_t(unchanged), looks_.begin() + std::ptrdiff_t(end), [](const Look& look) { return look.changed; })) {
                        break;
                    }
                    unchanged = end;
                }
                RenderedPlane background;
                background.background = true;
                background.drawing = addDrawing({0, unchanged, 0, nullptr, true});
                background.depth = farthest_;
                const int margin = backgroundReach_;
                if (margin > 0) {
                    background.aperture = apertureAt(0.0);
                }
                background.x = background.y = -margin;
                background.picture = picture(-margin, -margin, width_ + 2 * margin, height_ + 2 * margin, [&](BLContext& ctx) {
                    ctx.save();
                    ctx.translate(double(margin), double(margin));
                    paintBackground(ctx);
                    ctx.restore();
                    ArtworkPainter::paintShapes(ctx, geometry_, run(0, unchanged), pageWith(margin), originX_ + margin, originY_ + margin, scale_,
                                                effects_, dimmed_);
                });
                std::vector<RenderedPlane> planes;
                planes.push_back(std::move(background));
                split(unchanged, shapes_.size(), 0, planes);
                addSplats(planes);
                return planes;
            }

            // Puts the planes draw() made in front of the lights they hide.
            void cover(const std::vector<RenderedPlane>& planes, SceneLights& sceneLights) const {
                for (std::size_t light = 0; light < sceneLights.count(); ++light) {
                    for (const RenderedPlane& plane : planes) {
                        if (const std::optional<SceneLights::Alphas> alphas = alphasOf(plane, light, sceneLights)) {
                            sceneLights.cover(light, *alphas);
                        }
                    }
                }
            }

        private:
            // What a plane's picture shows: shapes [first, last) with the first `level` effects around them left out, or splats.
            struct Drawing {
                std::size_t first = 0, last = 0, level = 0;
                const std::vector<jitnodes::PointSample>* splats = nullptr;
                bool sheet = false;   // the artboard is in it too, which hides no light
            };

            int addDrawing(const Drawing& drawing) {
                drawings_.push_back(drawing);
                return int(drawings_.size()) - 1;
            }

            ArtworkPainter::EffectMap effectsInside(std::size_t shape, std::size_t level) const {
                ArtworkPainter::EffectMap inner = effects_;
                for (std::size_t outer = 0; outer < level; ++outer) {
                    inner.erase(around_[shape][outer].place);
                }
                return inner;
            }

            // How much of `plane` lies over the points around a light: from the plane's own picture when all of it is in front of the light.
            std::optional<SceneLights::Alphas> alphasOf(const RenderedPlane& plane, std::size_t light, const SceneLights& sceneLights) const {
                std::optional<SceneLights::Alphas> alphas;
                if (plane.picture == nullptr) {
                    for (const RenderedPlane& part : plane.inside) {
                        const std::optional<SceneLights::Alphas> one = alphasOf(part, light, sceneLights);
                        if (one && !alphas) {
                            alphas = one;
                        } else if (one) {
                            for (std::size_t i = 0; i < alphas->size(); ++i) {
                                (*alphas)[i] = 1.0f - (1.0f - (*alphas)[i]) * (1.0f - (*one)[i]);
                            }
                        }
                    }
                } else if (!plane.additive) {
                    const Drawing& drawing = drawings_[std::size_t(plane.drawing)];
                    bool any = drawing.splats != nullptr, all = !any && !drawing.sheet;
                    for (std::size_t s = drawing.first; s < drawing.last; ++s) {
                        const bool hides = sceneLights.hides(light, double(looks_[s].depth), s);
                        any = any || hides;
                        all = all && hides;
                    }
                    if (!any) {
                        return std::nullopt;
                    }
                    const double blur = double(plane.aperture.radius);
                    const auto* drawn = dynamic_cast<const BlendRenderResult*>(plane.picture.get());
                    if (all && drawn != nullptr && sceneLights.within(light)) {
                        alphas = sceneLights.alphasOf(light, drawn->image(), plane.x, plane.y, blur);
                    } else {
                        const ArtworkPainter::EffectMap inner = drawing.first < drawing.last ? effectsInside(drawing.first, drawing.level) : effects_;
                        alphas = sceneLights.alphasDrawn(light, drawing.first, drawing.last, drawing.splats, blur, inner, dimmed_);
                    }
                }
                for (std::size_t i = 0; alphas && i < alphas->size(); ++i) {
                    (*alphas)[i] *= plane.opacity;
                }
                return alphas;
            }

            // What sets a plane apart.
            struct Look {
                float depth = 0.0f, stops = 0.0f;
                bool changed = false;   // by haze, its brightness or being out of focus
                bool sameAs(const Look& other) const {
                    return changed == other.changed && (!changed || (depth == other.depth && stops == other.stops));
                }
            };

            Look lookOf(std::size_t point) const {
                Look look;
                look.depth = depths_ != nullptr ? depths_[point] : 0.0f;
                look.stops = stops_ != nullptr ? stops_[point] : 0.0f;
                look.changed = look.stops != 0.0f || camera_.haze.amountAt(camera_.distance + double(look.depth)) > 0.0 ||
                               apertureAt(double(look.depth)).reach() > 0;
                return look;
            }

            bool backgroundChanges() const {
                return backgroundReach_ > 0 || (camera_.haze.fill && camera_.haze.amountAt(camera_.distance + farthest_) > 0.0);
            }

            // How far out of focus a plane at `depth` is, in pixels; at most half the longer side of the picture.
            jitnodes::imageFilters::Aperture apertureAt(double depth) const {
                jitnodes::imageFilters::Aperture aperture;
                aperture.radius = float((std::min)(camera_.focus.blurAt(camera_.distance + depth) * scale_, 0.5 * double((std::max)(width_, height_))));
                aperture.blades = camera_.focus.blades;
                aperture.rotation = float(camera_.focus.bladeRotation);
                return aperture;
            }

            // The document's part in the picture and `margin` pixels around it.
            BLRect pageWith(int margin) const {
                const double more = double(margin) / scale_;
                return BLRect(page_.x - more, page_.y - more, page_.w + 2.0 * more, page_.h + 2.0 * more);
            }

            std::vector<jitnodes::ShapeRange> run(std::size_t first, std::size_t last) const {
                return std::vector<jitnodes::ShapeRange>(shapes_.begin() + std::ptrdiff_t(first), shapes_.begin() + std::ptrdiff_t(last));
            }

            // Past the last shape that shares the object with an effect which `first` lies in at `level`; the next shape when it is in none.
            std::size_t endOfObject(std::size_t first, std::size_t last, std::size_t level) const {
                std::size_t end = first + 1;
                if (around_[first].size() > level) {
                    while (end < last && around_[end].size() > level && around_[end][level].place == around_[first][level].place) {
                        ++end;
                    }
                }
                return end;
            }

            jitnodes::ImageHandle picture(int x, int y, int width, int height, const std::function<void(BLContext&)>& paint) const {
                BLImage image = canvasOf(width, height, pixels_);
                const bool threads = pixels_ == RenderPixels::Float && std::int64_t(width) * height > 65536;
                BLContext ctx(image, threads ? ArtworkPainter::contextFor(geometry_, true) : BLContextCreateInfo{});
                ctx.clear_all();
                paint(ctx);
                ctx.end();
                jitnodes::RenderView view;
                view.transform = jitnodes::Matrix2D::scaling(scale_).then(jitnodes::Matrix2D::translation(originX_ - x, originY_ - y));
                view.width = width;
                view.height = height;
                view.transparentPage = true;
                return std::make_shared<BlendRenderResult>(view, std::move(image), boost_);
            }

            // Shapes [first, last) in one picture, no bigger than they are; the first `level` effects around them are the compositor's to apply.
            // Not drawn when they do not reach the picture, blurred as they are.
            bool drawn(std::size_t first, std::size_t last, std::size_t level, RenderedPlane& plane) {
                const std::vector<jitnodes::ShapeRange> shapes = run(first, last);
                const std::optional<BLBox> box = ArtworkPainter::boundsOf(geometry_, shapes, originX_, originY_, scale_);
                if (!box) {
                    return false;
                }
                plane.aperture = apertureAt(double(looks_[first].depth));
                const int margin = plane.aperture.reach();
                const auto pixel = [&](double value, int most) { return int(std::clamp(value, -double(margin), double(most + margin))); };
                const int x0 = pixel(std::floor(box->x0) - 1.0, width_), x1 = pixel(std::ceil(box->x1) + 1.0, width_);
                const int y0 = pixel(std::floor(box->y0) - 1.0, height_), y1 = pixel(std::ceil(box->y1) + 1.0, height_);
                if (x1 <= x0 || y1 <= y0) {
                    return false;
                }
                const ArtworkPainter::EffectMap inner = effectsInside(first, level);
                plane.drawing = addDrawing({first, last, level, nullptr, false});
                plane.x = x0;
                plane.y = y0;
                plane.depth = double(looks_[first].depth);
                plane.brightness = looks_[first].stops;
                plane.picture = picture(x0, y0, x1 - x0, y1 - y0, [&](BLContext& ctx) {
                    ArtworkPainter::paintShapes(ctx, geometry_, shapes, pageWith(margin), originX_ - x0, originY_ - y0, scale_, inner, dimmed_);
                });
                return true;
            }

            // Adds shapes [first, last), all inside the same `level` effects, as planes: neighbours with one look share a picture, an object with a
            // blend mode goes on by itself, and one that fades but holds several looks is put together first.
            void split(std::size_t first, std::size_t last, std::size_t level, std::vector<RenderedPlane>& planes) {
                std::size_t from = first;   // of the run not drawn yet, which ends at `s`
                const auto flush = [&](std::size_t to) {
                    RenderedPlane plane;
                    if (from < to && drawn(from, to, level, plane)) {
                        planes.push_back(std::move(plane));
                    }
                };
                for (std::size_t s = first; s < last;) {
                    const std::size_t end = endOfObject(s, last, level);
                    const bool alike = std::all_of(looks_.begin() + std::ptrdiff_t(s), looks_.begin() + std::ptrdiff_t(end),
                                                   [&](const Look& look) { return look.sameAs(looks_[s]); });
                    const bool inEffect = around_[s].size() > level;
                    if (inEffect && (!alike || around_[s][level].blend != 0)) {
                        flush(s);
                        RenderedPlane object;
                        if (alike ? drawn(s, end, level + 1, object) : (split(s, end, level + 1, object.inside), !object.inside.empty())) {
                            object.opacity = around_[s][level].opacity;
                            object.blend = around_[s][level].blend;
                            planes.push_back(std::move(object));
                        }
                        from = end;
                    } else if (from < s && !looks_[from].sameAs(looks_[s])) {
                        flush(s);
                        from = s;
                    }
                    s = end;
                }
                flush(last);
            }

            void sortSplats() {
                const auto* radii = geometry_.findPointAttrib("radius");
                for (std::size_t point = 0; radii != nullptr && point < geometry_.pointCount(); ++point) {
                    if ((*radii)[point] <= 0.0f) {
                        continue;
                    }
                    const Look look = lookOf(point);
                    auto group = std::find_if(splats_.begin(), splats_.end(), [&](const auto& each) { return each.first.sameAs(look); });
                    if (group == splats_.end()) {
                        group = splats_.insert(splats_.end(), {look, {}});
                    }
                    group->second.push_back({std::uint32_t(point), std::uint32_t(point), 0.0f});
                }
            }

            // Over all the shapes, as in one pass.
            void addSplats(std::vector<RenderedPlane>& planes) {
                for (const auto& [look, points] : splats_) {
                    const jitnodes::Geometry sprites = jitnodes::gatherPoints(geometry_, points);
                    RenderedPlane plane;
                    plane.depth = double(look.depth);
                    plane.brightness = look.stops;
                    plane.additive = jitnodes::renderSettingsFromDetails(geometry_).additive;
                    plane.drawing = addDrawing({0, 0, 0, &points, false});
                    plane.aperture = apertureAt(plane.depth);
                    const int margin = plane.aperture.reach();
                    plane.x = plane.y = -margin;
                    plane.picture = picture(-margin, -margin, width_ + 2 * margin, height_ + 2 * margin, [&](BLContext& ctx) {
                        ArtworkPainter::paintSplats(ctx, sprites, pageWith(margin), originX_ + margin, originY_ + margin, scale_);
                    });
                    planes.push_back(std::move(plane));
                }
            }

            const jitnodes::Geometry& geometry_;
            const Camera& camera_;
            RenderPixels pixels_;
            int width_, height_;
            double originX_, originY_, scale_;
            BLRect page_;
            std::vector<jitnodes::ShapeRange> shapes_;
            const float* depths_ = nullptr;
            const float* stops_ = nullptr;
            int backgroundReach_ = 0;   // pixels the edge of the artboard is blurred over
            double farthest_ = 0.0;   // the depth of the farthest plane, at least the artboard's
            std::vector<Look> looks_;
            std::vector<std::pair<Look, std::vector<jitnodes::PointSample>>> splats_;
            ArtworkPainter::EffectMap effects_;
            std::vector<std::vector<ArtworkPainter::Effect>> around_;
            std::function<bool(const std::string&)> dimmed_;
            HighlightBoost boost_;
            std::vector<Drawing> drawings_;
        };

    }

    BLSizeI outputSizeOf(const jitnodes::Node& render, const Artboard& artboard) {
        double width = std::round(double(render.getFloat("outputWidth")));
        double height = std::round(double(render.getFloat("outputHeight")));
        if (width < 1.0 && height < 1.0) {
            const double scale = std::clamp(double(render.getFloat("outputScale")), 0.01, 64.0);
            width = std::ceil(artboard.rect.w * scale - 1e-6);
            height = std::ceil(artboard.rect.h * scale - 1e-6);
        } else if (width < 1.0) {
            width = std::round(height * artboard.rect.w / artboard.rect.h);
        } else if (height < 1.0) {
            height = std::round(width * artboard.rect.h / artboard.rect.w);
        }
        return BLSizeI(int(std::clamp(width, 1.0, 1e6)), int(std::clamp(height, 1.0, 1e6)));
    }

    float HighlightBoost::factorAt(float brightest) const {
        const float start = std::clamp(threshold, 0.0f, 0.99f);
        return std::exp2(gain * std::clamp((brightest - start) / (1.0f - start), 0.0f, 1.0f));
    }

    HighlightBoost highlightBoostOf(jitnodes::Network& network, jitnodes::NodeId render) {
        if (render == jitnodes::invalidNodeId || !network.hasNode(render) || !network.node(render).hasFloat("highlightGain")) {
            return HighlightBoost();
        }
        return {network.paramValue(render, "highlightThreshold"), network.paramValue(render, "highlightGain")};
    }

    bool BlendRenderResult::readFloatPixels(jitnodes::FloatImage& out) const {
        if (boost_.on()) {
            return readLinearPixels(out);
        }
        return pixels() == RenderPixels::Float ? copyFloats(out) : RenderResult::readFloatPixels(out);
    }

    bool BlendRenderResult::copyFloats(jitnodes::FloatImage& out, jitnodes::ThreadPool* pool) const {
        BLImageData data;
        if (image_.get_data(&data) != BL_SUCCESS || data.pixel_data == nullptr) {
            return false;
        }
        out.width = data.size.w;
        out.height = data.size.h;
        out.linear = false;
        const std::size_t across = std::size_t(out.width) * 4u;
        out.rgba.resize(across * std::size_t(out.height));
        const auto copyRow = [&](std::size_t y) {
            const auto* row = reinterpret_cast<const float*>(static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
            std::copy(row, row + across, out.rgba.begin() + std::ptrdiff_t(y * across));
        };
        if (pool != nullptr) {
            pool->parallelFor(std::size_t(out.height), copyRow);
            return true;
        }
        for (std::size_t y = 0; y < std::size_t(out.height); ++y) {
            copyRow(y);
        }
        return true;
    }

    bool BlendRenderResult::readLinearPixels(jitnodes::FloatImage& out, jitnodes::ThreadPool* pool) const {
        if (pixels() == RenderPixels::Float) {
            if (!copyFloats(out, pool)) {
                return false;
            }
            out.convert(true, pool);
            for (std::size_t i = 0; boost_.on() && i < out.rgba.size(); i += 4) {
                float* to = out.rgba.data() + i;
                if (to[3] > 0.0f) {
                    const float factor = boost_.factorAt((std::max)({to[0], to[1], to[2]}) / to[3]);
                    std::transform(to, to + 3, to, [factor](float v) { return v * factor; });
                }
            }
            return true;
        }
        jitnodes::Image pixels;
        if (!readPixels(pixels)) {
            return false;
        }
        std::array<float, 256> light{}, raised{};   // of a level of an opaque pixel
        for (std::size_t i = 0; i < light.size(); ++i) {
            light[i] = jitnodes::FloatImage::srgbToLinear(float(i) / 255.0f);
            raised[i] = boost_.factorAt(light[i]);
        }
        out.width = pixels.width;
        out.height = pixels.height;
        out.linear = true;
        out.rgba.assign(pixels.pixels.size() * 4u, 0.0f);
        const auto convert = [&](std::size_t i) {
            const std::uint32_t px = pixels.pixels[i], alpha = px >> 24;
            const std::array<std::uint32_t, 3> bytes = {(px >> 16) & 255u, (px >> 8) & 255u, px & 255u};
            float* to = out.rgba.data() + i * 4u;
            if (alpha == 0u) {
                return;
            }
            to[3] = float(alpha) / 255.0f;
            if (alpha == 255u) {
                const float factor = raised[(std::max)({bytes[0], bytes[1], bytes[2]})];
                for (std::size_t c = 0; c < 3; ++c) {
                    to[c] = light[bytes[c]] * factor;
                }
                return;
            }
            for (std::size_t c = 0; c < 3; ++c) {
                to[c] = jitnodes::FloatImage::srgbToLinear(float(bytes[c]) / float(alpha));
            }
            const float factor = boost_.factorAt((std::max)({to[0], to[1], to[2]})) * to[3];
            for (std::size_t c = 0; c < 3; ++c) {
                to[c] *= factor;
            }
        };
        const std::size_t across = std::size_t(pixels.width);
        const auto row = [&](std::size_t y) {
            for (std::size_t i = y * across; i < (y + 1) * across; ++i) {
                convert(i);
            }
        };
        if (pool != nullptr) {
            pool->parallelFor(std::size_t(pixels.height), row);
            return true;
        }
        for (std::size_t y = 0; y < std::size_t(pixels.height); ++y) {
            row(y);
        }
        return true;
    }

    bool BlendRenderResult::readPixels(jitnodes::Image& out) const {
        if (pixels() == RenderPixels::Float) {
            jitnodes::FloatImage floats;
            if (!copyFloats(floats)) {
                return false;
            }
            out = floats.toArgb8();
            return true;
        }
        BLImageData data;
        if (image_.get_data(&data) != BL_SUCCESS || data.pixel_data == nullptr) {
            return false;
        }
        out.width = data.size.w;
        out.height = data.size.h;
        out.pixels.resize(std::size_t(out.width) * std::size_t(out.height));
        for (int y = 0; y < out.height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride);
            std::copy(row, row + out.width, out.pixels.begin() + std::ptrdiff_t(y) * out.width);
        }
        return true;
    }

    RenderNode::RenderNode() : RenderNode(renderNodeType) {}

    RenderNode::RenderNode(const char* typeName) : RendererNode(typeName, 1) {
        declareString("source", "");
        declareFloat("outputScale", 1.0f);
        tagParam("outputScale", "min:0.01");
        tagParam("outputScale", "max:64");
        for (const char* side : {"outputWidth", "outputHeight"}) {
            declareFloat(side, 0.0f);
            tagParam(side, "min:0");
            tagParam(side, "max:" + std::to_string(maxRenderSide));
        }
        const HighlightBoost usual;
        declareFloat("highlightThreshold", usual.threshold);
        tagParam("highlightThreshold", "min:0");
        tagParam("highlightThreshold", "max:0.99");
        tagParam("highlightThreshold", "unit:0.01");
        declareFloat("highlightGain", usual.gain);
        tagParam("highlightGain", "min:0");
        tagParam("highlightGain", "max:10");
        tagParam("highlightGain", "unit:0.01");
        declareFloat("renderer", 1.0f);
        tagParam("renderer", "choices:8-bit,Float");
    }

    bool RenderNode::drawsFloat() {
#ifdef NEWUI_BLEND2D_FLOAT
        return true;
#else
        return false;
#endif
    }

    RenderPixels RenderNode::pixels() const {
        return drawsFloat() && getFloat("renderer") >= 0.5f ? RenderPixels::Float : RenderPixels::Bits8;
    }

    void RenderNode::setIsolated(std::uint32_t uid) {
        if (isolated_.exchange(uid) != uid) {
            invalidateCook();
        }
    }

    void RenderNode::setPreview(const jitnodes::GeometryHandle& geometry) {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            changed = preview_ != geometry;
            preview_ = geometry;
        }
        if (changed) {
            invalidateCook();
        }
    }

    void RenderNode::setExposure(const jitnodes::ImageHandle& picture) {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            changed = exposure_ != picture;
            exposure_ = picture;
        }
        if (changed) {
            invalidateCook();
        }
    }

    jitnodes::NodeId RenderNode::cameraIn(const jitnodes::Network& root) const {
        const std::string& wanted = getString("source");
        const jitnodes::NodeId source = root.findNode(wanted.empty() ? activeCameraName() : wanted);
        return cameras::isCamera(root, source) ? source : jitnodes::invalidNodeId;
    }

    void RenderNode::setSheets(const std::string& active, const std::vector<std::string>& all, const std::string& camera) {
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            if (activeArtboard_ == active && artboards_ == all && activeCamera_ == camera) {
                return;
            }
            activeArtboard_ = active;
            artboards_ = all;
            activeCamera_ = camera;
        }
        readNodesChanged();
        invalidateCook();
    }

    std::string RenderNode::activeArtboardName() const {
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        return activeArtboard_;
    }

    std::string RenderNode::activeCameraName() const {
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        return activeCamera_;
    }

    void RenderNode::readNodes(std::set<std::string>& names) const {
        for (const std::string& name : {activeArtboardName(), activeCameraName(), getString("source")}) {
            if (!name.empty()) {
                names.insert(name);
            }
        }
        std::lock_guard<std::mutex> lock(viewStateMutex_);
        names.insert(artboards_.begin(), artboards_.end());
    }

    void RenderNode::readNodeRenamed(const std::string& from, const std::string& to) {
        std::string active;
        std::string camera;
        std::vector<std::string> all;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            active = activeArtboard_ == from ? to : activeArtboard_;
            camera = activeCamera_ == from ? to : activeCamera_;
            all = artboards_;
        }
        std::replace(all.begin(), all.end(), from, to);
        setSheets(active, all, camera);
        if (getString("source") == from) {
            setString("source", to);
        }
    }

    void RenderNode::stringChanged(const std::string& name) {
        if (name == "source") {
            readNodesChanged();
        }
    }

    Artboard RenderNode::activeArtboardIn(const jitnodes::Network* root) const {
        if (root == nullptr) {
            return Artboard();
        }
        const jitnodes::NodeId active = root->findNode(activeArtboardName());
        if (artboards::isArtboard(*root, active)) {
            return artboards::read(*root, active);
        }
        const std::vector<jitnodes::NodeId> all = artboards::idsOf(*root);
        return all.empty() ? Artboard() : artboards::read(*root, all.front());
    }

    jitnodes::Value RenderNode::cookValue(jitnodes::CookContext& context, const std::vector<jitnodes::Value>& inputs) {
        jitnodes::GeometryHandle geometry = inputs.empty() ? nullptr : inputs.front().geometry;
        jitnodes::Value exposed;
        {
            std::lock_guard<std::mutex> lock(viewStateMutex_);
            if (preview_ != nullptr) {
                geometry = preview_;
            }
            exposed.image = exposure_;
        }
        if (exposed.image != nullptr) {
            setResult(exposed.image);
            return exposed;
        }
        const jitnodes::Network* root = context.network;
        while (root != nullptr && root->parent() != nullptr) {
            root = root->parent();
        }

        const jitnodes::RenderView window = renderView();
        jitnodes::Value value;
        if (window.valid()) {
            std::vector<Artboard> pages;
            for (const jitnodes::NodeId id : root != nullptr ? artboards::idsOf(*root) : std::vector<jitnodes::NodeId>()) {
                pages.push_back(artboards::read(*root, id));
            }
            if (pages.empty()) {
                pages.push_back(Artboard());
            }
            value.image = draw(geometry, viewToRender(window), pages, nullptr, root, isolated(), RenderPixels::Bits8);
        } else {
            if (const jitnodes::NodeId seenBy = root != nullptr ? cameraIn(*root) : jitnodes::invalidNodeId; seenBy != jitnodes::invalidNodeId) {
                const Camera camera = cameras::read(*root, seenBy);
                const BLSizeI size = outputSizeOf(*this, camera.artboard);
                value.image = renderCamera(geometry, camera, size.w, size.h, root, isolated(), true, pixels());
                setResult(value.image);
                return value;
            }
            Artboard page = activeArtboardIn(root);
            if (const std::string& wanted = getString("source"); !wanted.empty()) {
                const jitnodes::NodeId source = root != nullptr ? root->findNode(wanted) : jitnodes::invalidNodeId;
                if (root == nullptr || !artboards::isArtboard(*root, source)) {
                    throw std::runtime_error(name() + ": there is no artboard or camera named '" + wanted + "'");
                }
                page = artboards::read(*root, source);
            }
            const double scale = std::clamp(double(getFloat("outputScale")), 0.01, 64.0);
            jitnodes::RenderView view;
            view.transform = jitnodes::Matrix2D::translation(-page.rect.x, -page.rect.y).then(jitnodes::Matrix2D::scaling(scale));
            view.width = int(std::ceil(page.rect.w * scale - 1e-6));
            view.height = int(std::ceil(page.rect.h * scale - 1e-6));
            view.transparentPage = page.transparent();
            value.image = draw(geometry, view, {page}, &page.rect, root, isolated(), pixels());
        }
        setResult(value.image);
        return value;
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::renderAt(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                                  const jitnodes::Network* root, std::uint32_t isolated, const Artboard* page,
                                                                  RenderPixels pixels) const {
        const Artboard drawn = page != nullptr ? *page : activeArtboardIn(root);
        return draw(geometry, view, {drawn}, &drawn.rect, root, isolated, pixels);
    }

    void RenderNode::checkSize(int width, int height) const {
        if (width <= 0 || height <= 0 || width > maxRenderSide || height > maxRenderSide) {
            throw std::runtime_error(name() + ": cannot render a " + std::to_string(width) + " x " + std::to_string(height) + " picture");
        }
    }

    jitnodes::ImageHandle RenderNode::renderCamera(const jitnodes::GeometryHandle& geometry, const Camera& camera, int width, int height,
                                                   const jitnodes::Network* root, std::uint32_t isolated, bool boosted, RenderPixels pixels) const {
        checkSize(width, height);
        jitnodes::RenderView view;
        view.transform = cameras::view(camera, double(width), double(height));
        view.width = width;
        view.height = height;
        view.transparentPage = camera.artboard.transparent() || camera.outside == CameraOutside::Transparent;

        const Artboard& board = camera.artboard;
        const auto paintBackground = [&](BLContext& ctx) {
            const BLVar background = styleOf(ctx, board.background);
            if (camera.outside == CameraOutside::Background) {
                ctx.fill_all(background);
                return;
            }
            const jitnodes::Matrix2D& m = view.transform;
            const auto corner = [&](double x, double y) {
                const auto at = m.apply(x, y);
                return BLPoint(at.first, at.second);
            };
            const BLRect& r = board.rect;
            const BLPoint sheet[4] = {corner(r.x, r.y), corner(r.x + r.w, r.y), corner(r.x + r.w, r.y + r.h), corner(r.x, r.y + r.h)};
            if (camera.outside == CameraOutside::Pasteboard) {
                ctx.fill_all(BLRgba32(pasteboardColour));
            }
            ctx.fill_polygon(sheet, 4, background);
        };

        const HighlightBoost boost = boosted ? this->boost() : HighlightBoost();
        const jitnodes::GeometryHandle artwork = geometry != nullptr ? geometry : std::make_shared<const jitnodes::Geometry>();
        const bool planes = drawsPlanes() && (camera.haze.on || camera.focus.on() || artwork->findPointAttrib(planeBrightnessAttrib) != nullptr);
        // The painters only move and scale, so a turn goes into the points and the rest of the view into the origin and the scale.
        const double scale = view.transform.scaleX();
        const jitnodes::Matrix2D& m = view.transform;
        const jitnodes::Matrix2D turn{m.a / scale, m.b / scale, m.c / scale, m.d / scale, 0.0, 0.0};
        const jitnodes::GeometryHandle placed = cameras::parallax(artwork, camera, planes || lights::any(*artwork));
        const jitnodes::GeometryHandle drawn = turn.isTranslateScale(1e-12) ? placed : turned(placed, turn);
        SceneLights sceneLights(*drawn, width, height, m.e, m.f, scale, &camera);
        const ArtworkPainter::EffectMap effects =
            root != nullptr && (planes || sceneLights.count() > 0) ? ArtworkPainter::effectsOf(*root) : ArtworkPainter::EffectMap();
        if (planes) {
            PlanePictures pictures(*drawn, camera, width, height, m.e, m.f, scale, pixels);
            if (pictures.changesAny()) {
                const std::vector<RenderedPlane> drawnPlanes = pictures.draw(paintBackground, effects, outsideOf(isolated), boost);
                pictures.cover(drawnPlanes, sceneLights);
                return std::make_shared<jitnodes::FloatImageResult>(
                    view, planecompositor::putTogether(drawnPlanes, width, height, camera.distance, camera.haze, root != nullptr ? root->pool() : nullptr),
                    sceneLights.result(root));
            }
        }

        BLImage image = canvasOf(width, height, pixels);
        BLContext ctx(image, ArtworkPainter::contextFor(*drawn, pixels == RenderPixels::Float));
        ctx.clear_all();
        paintBackground(ctx);
        const BLRect whole(-m.e / scale, -m.f / scale, double(width) / scale, double(height) / scale);
        paintArtwork(ctx, *drawn, whole, m.e, m.f, scale, root, isolated);
        ctx.end();
        sceneLights.coverAll(effects, outsideOf(isolated));
        return std::make_shared<BlendRenderResult>(view, std::move(image), boost, sceneLights.result(root));
    }

    std::shared_ptr<const BlendRenderResult> RenderNode::draw(const jitnodes::GeometryHandle& geometry, const jitnodes::RenderView& view,
                                                              const std::vector<Artboard>& pages, const BLRect* clip, const jitnodes::Network* root,
                                                              std::uint32_t isolated, RenderPixels pixels) const {
        checkSize(view.width, view.height);
        if (!view.transform.isTranslateScale(1e-6)) {
            throw std::runtime_error(name() + ": the render view may only move and scale");
        }

        BLImage image = canvasOf(view.width, view.height, pixels);
        BLContext ctx(image, geometry != nullptr ? ArtworkPainter::contextFor(*geometry, pixels == RenderPixels::Float) : BLContextCreateInfo{});
        ctx.clear_all();
        const double scale = view.transform.a;
        const double originX = view.transform.e, originY = view.transform.f;
        for (const Artboard& page : pages) {
            if (!page.transparent()) {
                ctx.fill_rect(BLRect(originX + page.rect.x * scale, originY + page.rect.y * scale, page.rect.w * scale, page.rect.h * scale),
                              styleOf(ctx, page.background));
            }
        }
        if (geometry != nullptr) {
            const BLRect whole(-originX / scale, -originY / scale, double(view.width) / scale, double(view.height) / scale);
            paintArtwork(ctx, *geometry, clip != nullptr ? *clip : whole, originX, originY, scale, root, isolated);
        }
        ctx.end();
        std::vector<jitnodes::SceneLight> seen;
        if (clip != nullptr && geometry != nullptr && lights::any(*geometry)) {
            SceneLights sceneLights(*geometry, view.width, view.height, originX, originY, scale, nullptr);
            sceneLights.coverAll(root != nullptr ? ArtworkPainter::effectsOf(*root) : ArtworkPainter::EffectMap(), outsideOf(isolated));
            seen = sceneLights.result(root);
        }
        return std::make_shared<BlendRenderResult>(view, std::move(image), boost(), std::move(seen));
    }

    void RenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY,
                                  double scale, const jitnodes::Network* root, std::uint32_t isolated) const {
        ArtworkPainter::paint(ctx, geometry, page, originX, originY, scale, root, outsideOf(isolated));
    }

    ProxyRenderNode::ProxyRenderNode() : RenderNode(proxyRenderNodeType) {}

    void ProxyRenderNode::paintArtwork(BLContext& ctx, const jitnodes::Geometry& geometry, const BLRect& page, double originX, double originY,
                                       double scale, const jitnodes::Network*, std::uint32_t) const {
        if (geometry.primitiveCount() == 0 || !geometry.hasPointAttrib("x")) {
            return;
        }
        const auto column = [&](const char* name) -> const float* {
            const jitnodes::AttribArray* a = geometry.findAttrib(jitnodes::AttribClass::primitive, name);
            return a != nullptr ? a->floats().data() : nullptr;
        };
        const float* fillRgba[4] = {column("fill.r"), column("fill.g"), column("fill.b"), column("fill.a")};
        const float* strokeRgba[4] = {column("stroke.r"), column("stroke.g"), column("stroke.b"), column("stroke.a")};
        const auto colourOf = [](const float* const (&channels)[4], std::size_t i, float& r, float& g, float& b) {
            if (channels[0] == nullptr || channels[1] == nullptr || channels[2] == nullptr || channels[3] == nullptr || channels[3][i] <= 0.0f) {
                return false;
            }
            r = channels[0][i];
            g = channels[1][i];
            b = channels[2][i];
            return true;
        };

        ctx.save();
        ctx.clip_to_rect(BLRect(originX + page.x * scale, originY + page.y * scale, page.w * scale, page.h * scale));
        ctx.set_stroke_width(1.0);
        const ShapeGeometry shapeGeometry(geometry);
        for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
            const BLPath path = shapeGeometry.path(shape, originX, originY, scale);
            if (path.is_empty()) {
                continue;
            }
            float r = 0.35f, g = 0.35f, b = 0.35f;
            if (!colourOf(strokeRgba, shape.first, r, g, b)) {
                colourOf(fillRgba, shape.first, r, g, b);
            }
            ctx.stroke_path(path, ArtworkPainter::styleFor(ctx, r, g, b, 1.0f));
        }
        ctx.restore();
    }

    void registerRenderNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            const auto info = [](const char* description) {
                jitnodes::NodeTypeInfo result;
                result.description = description;
                result.author = "curvy";
                return result;
            };
            jitnodes::NodeRegistry::instance().registerType(renderNodeType, [] { return std::make_unique<RenderNode>(); },
                                                            info("Draw the shapes with their fills, strokes, opacity and blend into a picture"));
            jitnodes::NodeRegistry::instance().registerType(proxyRenderNodeType, [] { return std::make_unique<ProxyRenderNode>(); },
                                                            info("Draw every shape as a hairline outline, for fast previews"));
        });
    }

}
