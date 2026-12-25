#include "curvy/document/planecompositor.h"

#include <jitnodes/core/threadPool.h>
#include <jitnodes/graph/renderer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>

namespace curvy {

    using jitnodes::FloatImage;

    namespace {

        // A part of the camera's picture in linear float, its pixel (0, 0) at (x, y).
        struct Part {
            FloatImage pixels;
            int x = 0, y = 0;
        };

        void forRows(int first, int last, jitnodes::ThreadPool* pool, const std::function<void(int)>& row) {
            if (last <= first) {
                return;
            }
            if (pool != nullptr) {
                pool->parallelFor(std::size_t(last - first), [&](std::size_t i) { row(first + int(i)); });
                return;
            }
            for (int y = first; y < last; ++y) {
                row(y);
            }
        }

        FloatImage cleared(int width, int height) {
            FloatImage picture;
            picture.width = width;
            picture.height = height;
            picture.linear = true;
            picture.rgba.assign(std::size_t(width) * std::size_t(height) * 4u, 0.0f);
            return picture;
        }

        void light(FloatImage& picture, const RenderedPlane& plane, double distance, const CameraHaze& haze, jitnodes::ThreadPool* pool) {
            const float gain = std::exp2(plane.brightness);
            const float amount = plane.background && !haze.fill ? 0.0f : float(haze.amountAt(distance + plane.depth));
            if (gain == 1.0f && amount <= 0.0f) {
                return;
            }
            const std::array<float, 3> tone = {FloatImage::srgbToLinear(haze.colour.r), FloatImage::srgbToLinear(haze.colour.g),
                                               FloatImage::srgbToLinear(haze.colour.b)};
            const int width = picture.width;
            forRows(0, picture.height, pool, [&](int y) {
                float* px = picture.rgba.data() + std::size_t(y) * std::size_t(width) * 4u;
                for (const float* end = px + std::ptrdiff_t(width) * 4; px != end; px += 4) {
                    // Haze covers a background whole; of light that is added it only takes away.
                    const float cover = plane.background ? 1.0f : plane.additive ? 0.0f : px[3];
                    for (std::size_t c = 0; c < 3; ++c) {
                        px[c] = px[c] * gain * (1.0f - amount) + tone[c] * cover * amount;
                    }
                    if (plane.background) {
                        px[3] += (1.0f - px[3]) * amount;
                    }
                }
            });
        }

        void putOn(Part& below, const Part& part, const RenderedPlane& plane, jitnodes::ThreadPool* pool) {
            const float opacity = std::clamp(plane.opacity, 0.0f, 1.0f);
            if (part.pixels.empty() || below.pixels.empty() || opacity <= 0.0f) {
                return;
            }
            const int left = (std::max)(below.x, part.x), right = (std::min)(below.x + below.pixels.width, part.x + part.pixels.width);
            const int top = (std::max)(below.y, part.y), bottom = (std::min)(below.y + below.pixels.height, part.y + part.pixels.height);
            const bool plain = plane.blend == 0 && !plane.additive;
            const auto at = [](const FloatImage& image, int x, int y) { return (std::size_t(y) * std::size_t(image.width) + std::size_t(x)) * 4u; };
            forRows(top, bottom, pool, [&](int y) {
                if (right <= left) {
                    return;
                }
                const float* from = part.pixels.rgba.data() + at(part.pixels, left - part.x, y - part.y);
                float* to = below.pixels.rgba.data() + at(below.pixels, left - below.x, y - below.y);
                for (int x = left; x < right; ++x, from += 4, to += 4) {
                    const float alpha = from[3] * opacity;
                    if (alpha <= 0.0f) {
                        continue;
                    }
                    if (plain) {
                        for (std::size_t c = 0; c < 4; ++c) {
                            to[c] = from[c] * opacity + to[c] * (1.0f - alpha);
                        }
                        continue;
                    }
                    const float behind = to[3];
                    const float both = plane.additive ? (std::min)(alpha + behind, 1.0f) : alpha + behind - alpha * behind;
                    for (std::size_t c = 0; c < 3; ++c) {
                        const float source = FloatImage::linearToSrgb((std::max)(from[c] / from[3], 0.0f));
                        const float backdrop = behind > 0.0f ? FloatImage::linearToSrgb((std::max)(to[c] / behind, 0.0f)) : 0.0f;
                        const float mixed = plane.additive
                                                ? alpha * source + behind * backdrop
                                                : alpha * (1.0f - behind) * source + behind * (1.0f - alpha) * backdrop +
                                                      alpha * behind * planecompositor::blended(plane.blend, backdrop, source);
                        to[c] = FloatImage::srgbToLinear(mixed / both) * both;
                    }
                    to[3] = both;
                }
            });
        }

        // The box of the camera's picture that a plane covers: left, top, right, bottom.
        std::array<int, 4> boxOf(const RenderedPlane& plane) {
            if (plane.picture != nullptr) {
                const jitnodes::RenderView& view = plane.picture->drawnAt();
                const int reach = plane.aperture.reach();
                return {plane.x - reach, plane.y - reach, plane.x + view.width + reach, plane.y + view.height + reach};
            }
            std::array<int, 4> box = {0, 0, 0, 0};
            bool first = true;
            for (const RenderedPlane& each : plane.inside) {
                const std::array<int, 4> one = boxOf(each);
                box = first ? one
                            : std::array<int, 4>{(std::min)(box[0], one[0]), (std::min)(box[1], one[1]), (std::max)(box[2], one[2]), (std::max)(box[3], one[3])};
                first = false;
            }
            return box;
        }

        void putAll(Part& below, const std::vector<RenderedPlane>& planes, double distance, const CameraHaze& haze, jitnodes::ThreadPool* pool) {
            for (const RenderedPlane& plane : planes) {
                Part part;
                const std::array<int, 4> box = boxOf(plane);
                const int left = (std::max)(box[0], below.x), top = (std::max)(box[1], below.y);
                const int right = (std::min)(box[2], below.x + below.pixels.width), bottom = (std::min)(box[3], below.y + below.pixels.height);
                if (right <= left || bottom <= top) {
                    continue;
                }
                if (plane.picture != nullptr) {
                    part.x = plane.x;
                    part.y = plane.y;
                    if (!plane.picture->readFloatPixels(part.pixels)) {
                        continue;
                    }
                    part.pixels.convert(true, pool);
                    light(part.pixels, plane, distance, haze, pool);
                    if (plane.aperture.reach() > 0) {
                        part.pixels = jitnodes::imageFilters::apertureBlur(part.pixels, plane.aperture, left - plane.x, top - plane.y, right - left,
                                                                           bottom - top, pool);
                        part.x = left;
                        part.y = top;
                    }
                } else {
                    part.x = left;
                    part.y = top;
                    part.pixels = cleared(right - left, bottom - top);
                    putAll(part, plane.inside, distance, haze, pool);
                }
                putOn(below, part, plane, pool);
            }
        }

    }

    FloatImage planecompositor::putTogether(const std::vector<RenderedPlane>& planes, int width, int height, double distance, const CameraHaze& haze,
                                            jitnodes::ThreadPool* pool) {
        Part whole;
        whole.pixels = cleared((std::max)(width, 0), (std::max)(height, 0));
        putAll(whole, planes, distance, haze, pool);
        return std::move(whole.pixels);
    }

    float planecompositor::blended(int mode, float backdrop, float source) {
        const float b = (std::min)(backdrop, 1.0f), s = (std::min)(source, 1.0f);
        const float above = backdrop - b;   // the light above white, which most modes have no place for
        const auto hardLight = [](float under, float over) {
            return over <= 0.5f ? 2.0f * under * over : 1.0f - 2.0f * (1.0f - under) * (1.0f - over);
        };
        switch (mode) {
            case 1:   // Multiply
                return backdrop * source;
            case 2:   // Screen
                return 1.0f - (1.0f - b) * (1.0f - s) + (std::max)(above, source - s);
            case 3:   // Overlay
                return hardLight(s, b) + above;
            case 4:   // Darken
                return (std::min)(backdrop, source);
            case 5:   // Lighten
                return (std::max)(backdrop, source);
            case 6:   // ColorDodge
                return (b <= 0.0f ? 0.0f : s >= 1.0f ? 1.0f : (std::min)(1.0f, b / (1.0f - s))) + above;
            case 7:   // ColorBurn
                return (b >= 1.0f ? 1.0f : s <= 0.0f ? 0.0f : 1.0f - (std::min)(1.0f, (1.0f - b) / s)) + above;
            case 8:   // HardLight
                return hardLight(b, s) + above;
            case 9: {   // SoftLight
                if (s <= 0.5f) {
                    return b - (1.0f - 2.0f * s) * b * (1.0f - b) + above;
                }
                const float raised = b <= 0.25f ? ((16.0f * b - 12.0f) * b + 4.0f) * b : std::sqrt(b);
                return b + (2.0f * s - 1.0f) * (raised - b) + above;
            }
            case 10:   // Difference
                return std::fabs(backdrop - source);
            case 11:   // Exclusion
                return b + s - 2.0f * b * s + above;
            default:
                return source;
        }
    }

}
