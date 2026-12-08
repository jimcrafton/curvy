#include "curvy/document/traceimage.h"

#include "curvy/document/tracelayer.h"

#include <algorithm>
#include <cmath>

namespace curvy {

    namespace {

        bool positiveFinite(double value) {
            return std::isfinite(value) && value > 0.0;
        }

    }

    bool TraceImage::load(const std::string& path, TraceImage& out, std::string* error) {
        const auto fail = [error](const std::string& message) {
            if (error != nullptr) {
                *error = message;
            }
            return false;
        };
        auto image = std::make_shared<BLImage>();
        if (image->read_from_file(path.c_str()) != BL_SUCCESS) {
            return fail("the file is not an image this program can read");
        }
        if (image->width() <= 0 || image->height() <= 0) {
            return fail("the image is empty");
        }
        if (image->format() != BL_FORMAT_PRGB32 && image->convert(BL_FORMAT_PRGB32) != BL_SUCCESS) {
            return fail("the image could not be converted");
        }
        out = TraceImage();
        out.path = path;
        out.pixelWidth = image->width();
        out.pixelHeight = image->height();
        out.width = double(out.pixelWidth);
        out.height = double(out.pixelHeight);
        out.pixels = std::move(image);
        return true;
    }

    bool TraceImage::reload() {
        TraceImage fresh;
        if (!load(path, fresh)) {
            return false;
        }
        pixels = fresh.pixels;
        pixelWidth = fresh.pixelWidth;
        pixelHeight = fresh.pixelHeight;
        return true;
    }

    bool TraceImage::valid() const {
        return std::isfinite(x) && std::isfinite(y) && positiveFinite(width) && positiveFinite(height) && std::isfinite(opacity) && opacity >= 0.0 &&
               opacity <= 1.0;
    }

    BLBox TraceImage::bounds() const {
        return BLBox(x, y, x + width, y + height);
    }

    bool TraceImage::contains(const BLPoint& point) const {
        return point.x >= x && point.x <= x + width && point.y >= y && point.y <= y + height;
    }

    BLPoint TraceImage::corner(Corner which) const {
        switch (which) {
            case Corner::TopLeft:
                return BLPoint(x, y);
            case Corner::TopRight:
                return BLPoint(x + width, y);
            case Corner::BottomRight:
                return BLPoint(x + width, y + height);
            case Corner::BottomLeft:
                break;
        }
        return BLPoint(x, y + height);
    }

    TraceImage TraceImage::translated(double dx, double dy) const {
        TraceImage moved = *this;
        moved.x += dx;
        moved.y += dy;
        return moved;
    }

    TraceImage TraceImage::withSize(double newWidth, double newHeight) const {
        if (!positiveFinite(newWidth) || !positiveFinite(newHeight)) {
            return *this;
        }
        TraceImage resized = *this;
        resized.width = (std::max)(newWidth, kMinSize);
        resized.height = (std::max)(newHeight, kMinSize);
        return resized;
    }

    TraceImage TraceImage::withCornerAt(Corner which, const BLPoint& to) const {
        if (width <= 0.0 || height <= 0.0 || !std::isfinite(to.x) || !std::isfinite(to.y)) {
            return *this;
        }
        const Corner opposite = which == Corner::TopLeft ? Corner::BottomRight
                                : which == Corner::TopRight ? Corner::BottomLeft
                                : which == Corner::BottomRight ? Corner::TopLeft
                                : Corner::TopRight;
        const BLPoint fixed = corner(opposite);
        const BLPoint moving = corner(which);
        const double sideX = moving.x >= fixed.x ? 1.0 : -1.0;
        const double sideY = moving.y >= fixed.y ? 1.0 : -1.0;
        double factor = (std::max)((to.x - fixed.x) * sideX / width, (to.y - fixed.y) * sideY / height);
        factor = (std::max)(factor, (std::max)(kMinSize / width, kMinSize / height));
        TraceImage resized = *this;
        resized.width = width * factor;
        resized.height = height * factor;
        resized.x = sideX > 0.0 ? fixed.x : fixed.x - resized.width;
        resized.y = sideY > 0.0 ? fixed.y : fixed.y - resized.height;
        return resized;
    }

    void TraceImage::paint(BLContext& ctx, const BLPoint& origin, double zoom) const {
        if (!visible) {
            return;
        }
        const BLRect box(origin.x + x * zoom, origin.y + y * zoom, width * zoom, height * zoom);
        if (pixels != nullptr) {
            ctx.set_global_alpha(opacity);
            ctx.blit_image(box, *pixels);
            ctx.set_global_alpha(1.0);
            return;
        }
        const TraceLook& look = TraceLook::current();
        const BLRgba32 color(look.lineArgb());
        ctx.set_fill_style(BLRgba32(look.lineArgb(0.125)));
        ctx.fill_rect(box);
        ctx.set_stroke_width(TraceLayer::kWidth);
        ctx.set_stroke_style(color);
        ctx.stroke_rect(box);
        ctx.stroke_line(BLPoint(box.x, box.y), BLPoint(box.x + box.w, box.y + box.h));
        ctx.stroke_line(BLPoint(box.x + box.w, box.y), BLPoint(box.x, box.y + box.h));
    }

    bool TraceImage::operator==(const TraceImage& other) const {
        return path == other.path && x == other.x && y == other.y && width == other.width && height == other.height && opacity == other.opacity &&
               visible == other.visible;
    }

}
