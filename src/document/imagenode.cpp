#include "curvy/document/imagenode.h"

#include <jitnodes/graph/network.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <utility>

namespace curvy {

    namespace {

        const char* const kName = "picture";
        const char* const kOpacity = "picture.opacity";
        const char* const kSmooth = "picture.smooth";
        const char* const kPart[] = {"picture.u0", "picture.v0", "picture.u1", "picture.v1"};

    }

    ImageNode::ImageNode() : Node(imageNodeType, 0) {
        declareString("picture", "");
        declareString("file", "");
        for (const char* place : {"x", "y"}) {
            declareFloat(place, 0.0f);
            tagParam(place, "quantity:length");
        }
        for (const char* side : {"width", "height"}) {
            declareFloat(side, 100.0f);
            tagParam(side, "quantity:length");
            tagParam(side, "min:0");
        }
        declareFloat("opacity", 1.0f);
        tagParam("opacity", "unit:0.01");
        tagParam("opacity", "min:0");
        tagParam("opacity", "max:1");
        declareFloat("smoothing", 1.0f);
        tagParam("smoothing", "choices:Off,On");
        for (const char* crop : {"cropLeft", "cropTop", "cropRight", "cropBottom"}) {
            declareFloat(crop, 0.0f);
            tagParam(crop, "unit:0.001");
            tagParam(crop, "min:0");
            tagParam(crop, "max:1");
        }
    }

    std::string ImageNode::wantedKey() const {
        const std::string& linked = file();
        return linked.empty() ? getString("picture") : pictures::linkKey(linked);
    }

    void ImageNode::stringChanged(const std::string& name) {
        if (name == "picture" || name == "file") {
            const std::string key = wantedKey();
            picture_ = key.empty() ? nullptr : pictures::find(key);
            tried_.clear();
        }
    }

    void ImageNode::setPicture(const PictureHandle& picture) {
        setString("file", picture != nullptr ? picture->path() : std::string());
        setString("picture", picture != nullptr && picture->path().empty() ? picture->key() : std::string());
        if (picture_ != picture) {   // the same file, read again
            picture_ = picture;
            cookedStateChanged();
        }
    }

    bool ImageNode::resolve() {
        const std::string key = wantedKey();
        if (picture_ == nullptr && !key.empty() && key != tried_) {
            picture_ = file().empty() ? pictures::find(key) : pictures::link(file());
            tried_ = picture_ == nullptr ? key : std::string();
        }
        return picture_ != nullptr;
    }

    std::size_t ImageNode::ownStateBytes(const jitnodes::Node* other) const {
        const auto* there = dynamic_cast<const ImageNode*>(other);
        if (picture_ == nullptr || (there != nullptr && there->picture_ == picture_)) {
            return 0;
        }
        // Each holder counts its share, so that together they never count more than there is.
        return picture_->bytes().size() / std::size_t((std::max)(picture_.use_count(), 1L));
    }

    jitnodes::GeometryHandle ImageNode::cook(jitnodes::CookContext& context, const std::vector<jitnodes::GeometryHandle>&) {
        resolve();
        auto geometry = std::make_shared<jitnodes::Geometry>();
        const auto share = [this](const char* name) { return std::clamp(double(getFloat(name)), 0.0, 1.0); };
        const double width = (std::max)(double(getFloat("width")), 0.0), height = (std::max)(double(getFloat("height")), 0.0);
        const BLBox part(share("cropLeft"), share("cropTop"), 1.0 - share("cropRight"), 1.0 - share("cropBottom"));
        if (!(width > 0.0) || !(height > 0.0) || !(part.x1 > part.x0) || !(part.y1 > part.y0)) {
            return geometry;
        }
        const double x = double(getFloat("x")), y = double(getFloat("y"));
        const BLBox box(x + part.x0 * width, y + part.y0 * height, x + part.x1 * width, y + part.y1 * height);
        geometry->resizePoints(4);
        const double xs[] = {box.x0, box.x1, box.x1, box.x0}, ys[] = {box.y0, box.y0, box.y1, box.y1};
        for (std::size_t i = 0; i < 4; ++i) {
            geometry->x()[i] = float(xs[i]);
            geometry->y()[i] = float(ys[i]);
        }
        geometry->addShapePrimitive({0, 4, true}, context.shapeKey());
        const std::string key = wantedKey();
        jitnodes::AttribArray& names = geometry->attrib(jitnodes::AttribClass::primitive, kName, jitnodes::AttribType::string);
        const std::int32_t id = names.intern(key.empty() ? "none" : key);
        names.ints()[0] = id;
        const auto put = [&geometry](const char* name, double value) { geometry->attrib(jitnodes::AttribClass::primitive, name).floats()[0] = float(value); };
        put(kOpacity, share("opacity"));
        put(kSmooth, getFloat("smoothing") >= 0.5f ? 1.0 : 0.0);
        const double parts[] = {part.x0, part.y0, part.x1, part.y1};
        for (std::size_t i = 0; i < 4; ++i) {
            put(kPart[i], parts[i]);
        }
        return geometry;
    }

    PictureColumns::PictureColumns(const jitnodes::Geometry& geometry) : geometry_(geometry) {
        const jitnodes::AttribArray* found = geometry.findAttrib(jitnodes::AttribClass::primitive, kName);
        names_ = found != nullptr && found->type() == jitnodes::AttribType::string ? found : nullptr;
    }

    PictureColumns::Fill PictureColumns::at(std::uint32_t primitive) const {
        const auto value = [&](const char* name, double fallback) {
            const jitnodes::AttribArray* array = geometry_.findAttrib(jitnodes::AttribClass::primitive, name);
            return array != nullptr ? double(array->at(primitive)) : fallback;
        };
        Fill fill;
        fill.key = names_->stringAt(primitive);
        fill.opacity = std::clamp(value(kOpacity, 1.0), 0.0, 1.0);
        fill.smooth = value(kSmooth, 1.0) >= 0.5;
        fill.part = BLBox(value(kPart[0], 0.0), value(kPart[1], 0.0), value(kPart[2], 1.0), value(kPart[3], 1.0));
        return fill;
    }

    std::optional<BLMatrix2D> PictureColumns::placeOf(std::uint32_t primitive, double width, double height) const {
        const jitnodes::PrimPoints box = geometry_.primPoints(geometry_.primitives()[primitive]);
        const BLBox part = at(primitive).part;
        const double across = (part.x1 - part.x0) * width, down = (part.y1 - part.y0) * height;
        if (box.size() != 4 || !(across > 0.0) || !(down > 0.0)) {
            return std::nullopt;
        }
        const auto corner = [&](std::uint32_t i) { return BLPoint(double(geometry_.x()[box[i]]), double(geometry_.y()[box[i]])); };
        const BLPoint origin = corner(0), right = corner(1), bottom = corner(3);
        const double xx = (right.x - origin.x) / across, xy = (right.y - origin.y) / across;
        const double yx = (bottom.x - origin.x) / down, yy = (bottom.y - origin.y) / down;
        const double u = part.x0 * width, v = part.y0 * height;
        const BLMatrix2D place(xx, xy, yx, yy, origin.x - u * xx - v * yx, origin.y - u * xy - v * yy);
        const double area = xx * yy - xy * yx;
        return std::isfinite(area) && std::fabs(area) > 1e-12 ? std::optional<BLMatrix2D>(place) : std::nullopt;
    }

    double PictureColumns::alphaAt(std::uint32_t primitive, const BLPoint& at) const {
        const PictureHandle picture = pictures::find(names_->stringAt(primitive));
        const BLImage image = picture != nullptr ? picture->pixels() : BLImage();
        const std::optional<BLMatrix2D> place = image.is_empty() ? std::nullopt : placeOf(primitive, image.width(), image.height());
        BLMatrix2D back = place.value_or(BLMatrix2D::make_identity());
        BLImageData data;
        if (!place || back.invert() != BL_SUCCESS || image.get_data(&data) != BL_SUCCESS) {
            return 1.0;
        }
        const BLPoint pixel = back.map_point(at);
        const int x = std::clamp(int(std::floor(pixel.x)), 0, data.size.w - 1), y = std::clamp(int(std::floor(pixel.y)), 0, data.size.h - 1);
        const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::intptr_t(y) * data.stride);
        return double(row[x] >> 24) / 255.0;
    }

    void registerImageNode() {
        static std::once_flag once;
        std::call_once(once, [] {
            jitnodes::NodeTypeInfo info;
            info.description = "A picture (PNG, JPEG, WebP, TIFF, BMP) in a box: its place, size, opacity, smoothing and crop";
            info.author = "curvy";
            info.tags = {"image", "picture", "photo"};
            jitnodes::NodeRegistry::instance().registerType(imageNodeType, [] { return std::make_unique<ImageNode>(); }, std::move(info));
        });
    }

}
