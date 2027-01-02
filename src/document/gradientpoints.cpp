#include "curvy/document/artworkpainter.h"
#include "curvy/document/functionpaint.h"
#include "curvy/document/gradient.h"

#include <jitnodes/geo/floatImage.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <list>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

// The gradients drawn into a picture (docs/gradients-plan.md): point gradients (PN-07), conic ones for SVG (PN-14), and function paints
// (PN-15).

namespace curvy {

    namespace {

        double sideOf(double from, double to) { return to - from < 1e-9 ? 1.0 : to - from; }

        // The colours of the points over a box, looked up in its units.
        class PointBlend {
        public:
            PointBlend(const Gradient& gradient, const BLBox& box) : linear_(gradient.blend == Gradient::Blend::Linear) {
                for (const GradientStop& stop : gradient.stops) {
                    const BLPoint at = Gradient::placeIn(box, stop);
                    const double near = 1.0 / Gradient::reachIn(box, stop);
                    const auto channel = [this](float value) { return double(linear_ ? jitnodes::FloatImage::srgbToLinear(value) : value); };
                    entries_.push_back({at.x, at.y, near * near, channel(stop.r), channel(stop.g), channel(stop.b), double(stop.a), 0.0});
                }
            }

            // The weights are taken from the nearest point's, or far from all of them there would be nothing left.
            GradientStop at(double x, double y) {
                double nearest = 1e300;
                for (Entry& entry : entries_) {
                    const double dx = x - entry.x, dy = y - entry.y;
                    entry.away = (dx * dx + dy * dy) * entry.scale;
                    nearest = (std::min)(nearest, entry.away);
                }
                double total = 0.0, r = 0.0, g = 0.0, b = 0.0, a = 0.0;
                for (const Entry& entry : entries_) {
                    const double weight = std::exp(-2.0 * (entry.away - nearest));
                    total += weight;
                    r += weight * entry.r;
                    g += weight * entry.g;
                    b += weight * entry.b;
                    a += weight * entry.a;
                }
                const auto channel = [this, total](double value) {
                    return linear_ ? jitnodes::FloatImage::linearToSrgb(float(value / total)) : float(value / total);
                };
                GradientStop out;
                out.r = channel(r);
                out.g = channel(g);
                out.b = channel(b);
                out.a = float(a / total);
                return out;
            }

        private:
            struct Entry {
                double x, y, scale;
                double r, g, b, a;
                double away;
            };
            std::vector<Entry> entries_;
            bool linear_;
        };

        void writePixel(void* row, int x, BLFormat format, const GradientStop& color) {
            if (format == BL_FORMAT_PRGB32) {
                const auto part = [&color](float value, float by) { return std::uint32_t(std::clamp(value, 0.0f, 1.0f) * by * 255.0f + 0.5f); };
                static_cast<std::uint32_t*>(row)[x] =
                    (part(color.a, 1.0f) << 24) | (part(color.r, color.a) << 16) | (part(color.g, color.a) << 8) | part(color.b, color.a);
            } else {
                const float values[4] = {color.r * color.a, color.g * color.a, color.b * color.a, color.a};
                std::copy(values, values + 4, static_cast<float*>(row) + 4 * x);
            }
        }

        // The program at the middle of each quarter of each pixel.
        void drawFunction(const Gradient& gradient, const BLBox& box, const BLBox& area, float intensity, BLFormat format, int across, int down, const BLImageData& data) {
            constexpr int kParts = 2;
            const std::size_t count = std::size_t(across) * kParts * kParts;
            FunctionPaint::Sampler sampler(FunctionPaint::of(gradient.function), gradient, count);
            const bool user = gradient.axis == Gradient::Axis::User;
            const double fromX = user ? 0.0 : box.x0, fromY = user ? 0.0 : box.y0;
            const double wide = user ? 1.0 : sideOf(box.x0, box.x1), high = user ? 1.0 : sideOf(box.y0, box.y1);
            const double stepX = (area.x1 - area.x0) / across, stepY = (area.y1 - area.y0) / down;
            const auto known = [](float value) { return std::isfinite(value) ? value : value > 0.0f ? 1.0f : 0.0f; };
            for (int y = 0; y < down; ++y) {
                float* const xs = sampler.x();
                float* const ys = sampler.y();
                for (std::size_t i = 0; i < count; ++i) {
                    const int part = int(i % (kParts * kParts)), x = int(i / (kParts * kParts));
                    xs[i] = float((area.x0 + (x + (part % kParts + 0.5) / kParts) * stepX - fromX) / wide);
                    ys[i] = float((area.y0 + (y + (part / kParts + 0.5) / kParts) * stepY - fromY) / high);
                }
                sampler.run(count);
                void* row = static_cast<std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride;
                for (int x = 0; x < across; ++x) {
                    float sum[3] = {0.0f, 0.0f, 0.0f}, alpha = 0.0f;
                    for (std::size_t i = std::size_t(x) * kParts * kParts; i < std::size_t(x + 1) * kParts * kParts; ++i) {
                        const float a = std::clamp(known(sampler.channel(3)[i]), 0.0f, 1.0f);
                        for (std::size_t c = 0; c < 3; ++c) {
                            const float value = ArtworkPainter::brightened((std::max)(known(sampler.channel(c)[i]), 0.0f), intensity);
                            sum[c] += a * (format == BL_FORMAT_PRGB32 ? (std::min)(value, 1.0f) : value);
                        }
                        alpha += a;
                    }
                    GradientStop color;
                    if (alpha > 0.0f) {
                        color.r = sum[0] / alpha;
                        color.g = sum[1] / alpha;
                        color.b = sum[2] / alpha;
                    }
                    color.a = alpha / float(kParts * kParts);
                    writePixel(row, x, format, color);
                }
            }
        }

        // @reflect ignore=true
        struct Kept {
            std::string key;
            Gradient::DrawnPicture picture;
            std::size_t bytes = 0;
        };
        std::mutex keptGuard;
        std::list<Kept> kept;   // the last used first
        constexpr std::size_t kMostKept = 64u << 20;

    }

    GradientStop Gradient::pointOf(GradientStop stop) {
        if (!(stop.radius > 0.0)) {
            stop.x = stop.y = 0.25 + 0.5 * stop.offset;
            stop.radius = kStartRadius;
        }
        return stop;
    }

    BLPoint Gradient::placeIn(const BLBox& box, const GradientStop& stop) {
        const GradientStop point = pointOf(stop);
        return BLPoint(box.x0 + point.x * sideOf(box.x0, box.x1), box.y0 + point.y * sideOf(box.y0, box.y1));
    }

    double Gradient::reachIn(const BLBox& box, const GradientStop& stop) {
        const double longer = (std::max)(box.x1 - box.x0, box.y1 - box.y0);
        return pointOf(stop).radius * (longer < 1e-9 ? 1.0 : longer);
    }

    GradientStop Gradient::pointAt(double x, double y, const BLBox& box) const {
        if (stops.empty()) {
            return GradientStop();
        }
        GradientStop out = PointBlend(*this, box).at(box.x0 + x * sideOf(box.x0, box.x1), box.y0 + y * sideOf(box.y0, box.y1));
        out.x = x;
        out.y = y;
        for (const GradientStop& stop : stops) {
            out.radius += pointOf(stop).radius / double(stops.size());
        }
        // Where it would be as a stop without a place, should it become one of a linear gradient.
        out.offset = std::clamp(x + y - 0.5, 0.0, 1.0);
        return out;
    }

    BLMatrix2D Gradient::DrawnPicture::place() const {
        BLMatrix2D m = BLMatrix2D::make_scaling((area.x1 - area.x0) / image.width(), (area.y1 - area.y0) / image.height());
        m.post_translate(area.x0, area.y0);
        return m;
    }

    GradientStop Gradient::DrawnPicture::mean() const {
        constexpr int kParts = 16;
        GradientStop out;
        out.a = 0.0f;
        BLImageData data;
        if (image.format() != BL_FORMAT_PRGB32 || image.get_data(&data) != BL_SUCCESS) {
            return out;
        }
        for (int i = 0; i < kParts * kParts; ++i) {
            const int x = (2 * (i % kParts) + 1) * image.width() / (2 * kParts), y = (2 * (i / kParts) + 1) * image.height() / (2 * kParts);
            const std::uint32_t pixel = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride)[x];
            out.a += float(pixel >> 24);
            out.r += float((pixel >> 16) & 255u);
            out.g += float((pixel >> 8) & 255u);
            out.b += float(pixel & 255u);
        }
        for (float* channel : {&out.r, &out.g, &out.b}) {
            *channel = out.a > 0.0f ? *channel / out.a : 0.0f;
        }
        out.a /= 255.0f * kParts * kParts;
        return out;
    }

    Gradient::DrawnPicture Gradient::drawnPicture(const BLBox& box, double margin, double density, bool exact, float intensity, BLFormat format, const BLBox* only) const {
        const double most = exact || only != nullptr ? 4096.0 : 2048.0;
        DrawnPicture out;
        double w = sideOf(box.x0, box.x1) + 2.0 * margin, h = sideOf(box.y0, box.y1) + 2.0 * margin;
        if (!exact && kind == Kind::Points) {
            // Where two points' colours meet, the share of each goes over faster the smaller their reach is: this many pixels to the unit keep a
            // straight line between two of them within half a level.
            double steepest = 0.0;
            for (const GradientStop& stop : stops) {
                const double reach = reachIn(box, stop);
                steepest = (std::max)(steepest, std::hypot(w, h) / (reach * reach));
            }
            density = (std::min)(density, (std::max)(10.0 * steepest, 16.0 / (std::max)(w, h)));
        }
        BLBox whole(box.x0 - margin, box.y0 - margin, box.x0 - margin + w, box.y0 - margin + h);
        if (only != nullptr) {
            whole = BLBox((std::max)(whole.x0, only->x0), (std::max)(whole.y0, only->y0), (std::min)(whole.x1, only->x1), (std::min)(whole.y1, only->y1));
            w = sideOf(whole.x0, whole.x1);
            h = sideOf(whole.y0, whole.y1);
        }
        density = (std::min)(density, most / (std::max)(w, h));
        // Half a pixel in from its rim a stretched picture has one colour: that is kept off the box.
        const double rim = (std::max)(0.0, 1.0 / density - margin);
        margin += rim;
        w += 2.0 * rim;
        h += 2.0 * rim;
        out.area = BLBox(whole.x0 - rim, whole.y0 - rim, whole.x0 - rim + w, whole.y0 - rim + h);
        const int across = (std::max)(1, int(std::ceil(w * density))), down = (std::max)(1, int(std::ceil(h * density)));

        std::ostringstream key;
        key.precision(9);
        key << text() << ' ' << (kind == Kind::Points ? 0.0 : box.x0) << ' ' << (kind == Kind::Points ? 0.0 : box.y0) << ' ' << box.x1 - box.x0 << ' ' << box.y1 - box.y0 << ' ' << margin << ' ' << across << ' ' << down << ' ' << intensity << ' '
            << int(format);
        if (only != nullptr) {
            key << ' ' << out.area.x0 << ' ' << out.area.y0 << ' ' << w << ' ' << h;
        }
        {
            const std::lock_guard<std::mutex> lock(keptGuard);
            const auto found = std::find_if(kept.begin(), kept.end(), [&key = key.str()](const Kept& one) { return one.key == key; });
            if (found != kept.end()) {
                kept.splice(kept.begin(), kept, found);
                out.image = kept.front().picture.image;
                return out;
            }
        }

        BLImageData data;
        if (out.image.create(across, down, format) != BL_SUCCESS || out.image.make_mutable(&data) != BL_SUCCESS) {
            out.image = BLImage(1, 1, format);
            return out;
        }
        if (kind == Kind::Function) {
            drawFunction(*this, box, out.area, intensity, format, across, down, data);
        }
        if (kind == Kind::Conic) {
            const auto [start, end] = axisOver(box);
            BLMatrix2D back = leanOf(start, end);
            back.invert();
            const Stops colors = drawnStops(intensity);
            constexpr int kParts = 2;   // across and down a pixel, for the edge where the turn closes
            for (int y = 0; y < down; ++y) {
                void* row = static_cast<std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride;
                for (int x = 0; x < across; ++x) {
                    GradientStop sum;
                    sum.a = 0.0f;
                    for (int part = 0; part < kParts * kParts; ++part) {
                        const double px = x + (part % kParts + 0.5) / kParts, py = y + (part / kParts + 0.5) / kParts;
                        const GradientStop color =
                            colorAt(colors, offsetAt(start, end, back.map_point(out.area.x0 + px * w / across, out.area.y0 + py * h / down)), Blend::Srgb);
                        sum.r += color.r * color.a;
                        sum.g += color.g * color.a;
                        sum.b += color.b * color.a;
                        sum.a += color.a;
                    }
                    if (sum.a > 0.0f) {
                        sum.r /= sum.a;
                        sum.g /= sum.a;
                        sum.b /= sum.a;
                    }
                    sum.a /= float(kParts * kParts);
                    writePixel(row, x, format, sum);
                }
            }
        }
        PointBlend colors(*this, BLBox(margin, margin, margin + box.x1 - box.x0, margin + box.y1 - box.y0));
        for (int y = 0; y < down && kind == Kind::Points; ++y) {
            void* row = static_cast<std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride;
            for (int x = 0; x < across; ++x) {
                GradientStop color = colors.at((x + 0.5) * w / across, (y + 0.5) * h / down);
                if (intensity != 0.0f) {
                    for (float* channel : {&color.r, &color.g, &color.b}) {
                        *channel = ArtworkPainter::brightened(*channel, intensity);
                    }
                }
                writePixel(row, x, format, color);
            }
        }
        const std::lock_guard<std::mutex> lock(keptGuard);
        kept.push_front({key.str(), out, std::size_t(data.stride < 0 ? -data.stride : data.stride) * std::size_t(down)});
        std::size_t bytes = 0;
        for (auto one = kept.begin(); one != kept.end();) {
            bytes += one->bytes;
            one = bytes > kMostKept && one != kept.begin() ? kept.erase(one) : std::next(one);
        }
        return out;
    }

}
