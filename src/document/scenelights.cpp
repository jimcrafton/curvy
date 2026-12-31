#include "curvy/document/scenelights.h"

#include "curvy/document/cameranode.h"
#include "curvy/document/objectnode.h"

#include <jitnodes/geo/floatImage.h>
#include <jitnodes/geo/raster.h>
#include <jitnodes/geo/topology.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace curvy {

    namespace {

        constexpr double kDisc = 0.01;        // of the picture's height
        constexpr std::size_t kPoints = 61;
        constexpr std::size_t kBlurPoints = 64;

        // Evenly spread over the unit disc, the first in its middle.
        std::vector<BLPoint> spread(std::size_t count) {
            std::vector<BLPoint> points;
            for (std::size_t i = 0; i < count; ++i) {
                const double radius = std::sqrt(double(i) / double(count)), angle = double(i) * 2.399963229728653;
                points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
            }
            return points;
        }

        const std::vector<BLPoint>& points() {
            static const std::vector<BLPoint> all = spread(kPoints);
            return all;
        }

    }

    SceneLights::SceneLights(const jitnodes::Geometry& geometry, int width, int height, double originX, double originY, double scale, const Camera* camera)
        : geometry_(geometry), width_(width), height_(height), originX_(originX), originY_(originY), scale_(scale),
          radius_((std::max)(kDisc * double(height), 1.0)) {
        for (lights::Point& point : lights::of(geometry)) {
            Seen seen;
            seen.x = originX + point.x * scale;
            seen.y = originY + point.y * scale;
            seen.through.assign(kPoints, 1.0f);
            seen.point = std::move(point);
            lights_.push_back(std::move(seen));
        }
        if (lights_.empty()) {
            return;
        }
        if (camera != nullptr) {
            blades_ = camera->focus.blades;
            bladeRotation_ = camera->focus.bladeRotation;
        }
        shapes_ = lights::shapesWithout(geometry);
        const jitnodes::AttribArray* widths = geometry.findAttrib(jitnodes::AttribClass::primitive, "stroke.width");
        const float *x = geometry.x(), *y = geometry.y();
        boxes_.reserve(shapes_.size());
        for (const jitnodes::ShapeRange& shape : shapes_) {
            BLBox box(1e30, 1e30, -1e30, -1e30);
            for (std::uint32_t p = shape.first; p < shape.first + shape.count; ++p) {
                const jitnodes::Primitive& primitive = geometry.primitives()[p];
                for (std::uint32_t i = primitive.start; i < primitive.start + primitive.count; ++i) {
                    box = BLBox((std::min)(box.x0, double(x[i])), (std::min)(box.y0, double(y[i])), (std::max)(box.x1, double(x[i])),
                                (std::max)(box.y1, double(y[i])));
                }
            }
            const double grow = widths != nullptr ? double((std::max)(widths->floats()[shape.first], 0.0f)) * 2.0 : 0.0;   // as far as a miter reaches
            boxes_.emplace_back(originX + (box.x0 - grow) * scale, originY + (box.y0 - grow) * scale, originX + (box.x1 + grow) * scale,
                                originY + (box.y1 + grow) * scale);
        }
    }

    bool SceneLights::hides(std::size_t light, double depth, std::size_t before) const {
        const lights::Point& point = lights_[light].point;
        return depth < point.depth || (depth == point.depth && before >= point.order);
    }

    bool SceneLights::within(std::size_t light) const {
        const Seen& seen = lights_[light];
        return seen.x - radius_ >= 0.0 && seen.y - radius_ >= 0.0 && seen.x + radius_ <= double(width_) && seen.y + radius_ <= double(height_);
    }

    SceneLights::Alphas SceneLights::alphasOf(std::size_t light, const BLImage& picture, int x, int y, double blur) const {
        static const std::vector<BLPoint> one(1, BLPoint(0.0, 0.0)), many = spread(kBlurPoints);
        Alphas alphas(kPoints, 0.0f);
        BLImageData data;
        if (picture.get_data(&data) != BL_SUCCESS || data.pixel_data == nullptr) {
            return alphas;
        }
        const bool floats = data.format != BL_FORMAT_PRGB32;
        const Seen& seen = lights_[light];
        const std::vector<BLPoint>& around = blur >= 0.5 ? many : one;
        for (std::size_t i = 0; i < kPoints; ++i) {
            float sum = 0.0f;
            for (const BLPoint& part : around) {
                const int column = int(std::floor(seen.x + points()[i].x * radius_ + part.x * blur)) - x;
                const int row = int(std::floor(seen.y + points()[i].y * radius_ + part.y * blur)) - y;
                if (column >= 0 && row >= 0 && column < data.size.w && row < data.size.h) {
                    const char* pixels = static_cast<const char*>(data.pixel_data) + std::ptrdiff_t(row) * data.stride;
                    sum += floats ? reinterpret_cast<const float*>(pixels)[column * 4 + 3]
                                  : float(reinterpret_cast<const std::uint32_t*>(pixels)[column] >> 24) / 255.0f;
                }
            }
            alphas[i] = sum / float(around.size());
        }
        return alphas;
    }

    std::optional<SceneLights::Alphas> SceneLights::alphasDrawn(std::size_t light, std::size_t first, std::size_t last,
                                                                const std::vector<jitnodes::PointSample>* splats, double blur,
                                                                const ArtworkPainter::EffectMap& effects,
                                                                const std::function<bool(const std::string&)>& dimmed) const {
        const Seen& seen = lights_[light];
        const double reach = radius_ + blur + 1.0;
        const int x = int(std::floor(seen.x - reach)), y = int(std::floor(seen.y - reach)), side = int(std::ceil(reach * 2.0)) + 1;
        const auto* depths = geometry_.findPointAttrib(planeDepthAttrib);

        std::vector<jitnodes::ShapeRange> hiding;
        for (std::size_t s = first; s < last; ++s) {
            const jitnodes::Primitive& primitive = geometry_.primitives()[shapes_[s].first];
            const double depth = depths != nullptr && primitive.count > 0 ? double((*depths)[primitive.start]) : 0.0;
            const BLBox& box = boxes_[s];
            if (hides(light, depth, s) && box.x0 < double(x + side) && box.y0 < double(y + side) && box.x1 > double(x) && box.y1 > double(y)) {
                hiding.push_back(shapes_[s]);
            }
        }
        std::vector<jitnodes::PointSample> sprites;
        for (const jitnodes::PointSample& splat : splats != nullptr ? *splats : std::vector<jitnodes::PointSample>()) {
            if (hides(light, depths != nullptr ? double((*depths)[splat.a]) : 0.0, shapes_.size())) {
                sprites.push_back(splat);
            }
        }
        if (hiding.empty() && sprites.empty()) {
            return std::nullopt;
        }

        BLImage patch(side, side, BL_FORMAT_PRGB32);
        BLContext ctx(patch);
        ctx.clear_all();
        const double left = originX_ - double(x), top = originY_ - double(y);
        const BLRect page(-left / scale_, -top / scale_, double(side) / scale_, double(side) / scale_);
        if (!hiding.empty()) {
            ArtworkPainter::paintShapes(ctx, geometry_, hiding, page, left, top, scale_, effects, dimmed);
        }
        if (!sprites.empty()) {
            ArtworkPainter::paintSplats(ctx, jitnodes::gatherPoints(geometry_, sprites), page, left, top, scale_);
        }
        ctx.end();
        return alphasOf(light, patch, x, y, blur);
    }

    void SceneLights::cover(std::size_t light, const Alphas& alphas) {
        std::vector<float>& through = lights_[light].through;
        for (std::size_t i = 0; i < kPoints; ++i) {
            through[i] *= 1.0f - std::clamp(alphas[i], 0.0f, 1.0f);
        }
    }

    void SceneLights::coverAll(const ArtworkPainter::EffectMap& effects, const std::function<bool(const std::string&)>& dimmed) {
        std::vector<jitnodes::PointSample> splats;
        if (!lights_.empty() && ArtworkPainter::hasSplats(geometry_) && !jitnodes::renderSettingsFromDetails(geometry_).additive) {
            const auto& radii = *geometry_.findPointAttrib("radius");
            for (std::size_t point = 0; point < geometry_.pointCount(); ++point) {
                if (radii[point] > 0.0f) {
                    splats.push_back({std::uint32_t(point), std::uint32_t(point), 0.0f});
                }
            }
        }
        for (std::size_t light = 0; light < lights_.size(); ++light) {
            if (const std::optional<Alphas> alphas = alphasDrawn(light, 0, shapes_.size(), &splats, 0.0, effects, dimmed)) {
                cover(light, *alphas);
            }
        }
    }

    std::vector<jitnodes::SceneLight> SceneLights::result(const jitnodes::Network* root) const {
        std::vector<jitnodes::SceneLight> all;
        for (const Seen& seen : lights_) {
            jitnodes::SceneLight light;
            if (const jitnodes::Node* object = root != nullptr ? lights::ownerOf(*root, seen.point.key) : nullptr) {
                light.name = object->name();
                light.label = objectLabel(*object);
            }
            light.x = float(seen.x / double(width_));
            light.y = float(seen.y / double(height_));
            light.r = jitnodes::FloatImage::srgbToLinear(seen.point.colour.r);
            light.g = jitnodes::FloatImage::srgbToLinear(seen.point.colour.g);
            light.b = jitnodes::FloatImage::srgbToLinear(seen.point.colour.b);
            light.brightness = float(seen.point.brightness);
            float through = 0.0f;
            for (const float each : seen.through) {
                through += each;
            }
            light.cover = std::clamp(1.0f - through / float(kPoints), 0.0f, 1.0f);
            const double past = (std::max)({-seen.x, seen.x - double(width_), 0.0}), over = (std::max)({-seen.y, seen.y - double(height_), 0.0});
            light.outside = float(std::hypot(past, over) / double(height_));
            light.blades = blades_;
            light.bladeRotation = float(bladeRotation_);
            all.push_back(std::move(light));
        }
        return all;
    }

}
