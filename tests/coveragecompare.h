#pragma once

#include "curvy/document/shapegeometry.h"

#include <jitnodes/geo/geometry.h>

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace curvytest {

    struct CoverageDifference {
        double areaA = 0.0;         // filled area in square units
        double areaB = 0.0;
        std::size_t differing = 0;  // pixels filled in one and not the other
        double worstX = 0.0;        // where that is, in the mask's own units (origin added back by the caller)
        double worstY = 0.0;
        double maxDistance = 0.0;   // the largest distance, in units, from a boundary pixel of one to the nearest boundary pixel of the other
    };

    // A filled picture of a geometry: every shape filled non-zero in one colour, so the mask is the union of what the geometry paints. Test
    // code only: it is how two versions of a brush node are compared.
    class CoverageMask {
    public:
        CoverageMask(const jitnodes::Geometry& geometry, int width, int height, double scale, double originX = 0.0, double originY = 0.0)
            : width_(width), height_(height), scale_(scale) {
            BLImage image(width, height, BL_FORMAT_A8);
            BLContext ctx(image);
            ctx.clear_all();
            ctx.set_fill_rule(BL_FILL_RULE_NON_ZERO);
            const curvy::ShapeGeometry shapes(geometry);
            for (const jitnodes::ShapeRange& shape : geometry.shapes()) {
                ctx.fill_path(shapes.path(shape, -originX * scale, -originY * scale, scale), BLRgba32(0xFFFFFFFFu));
            }
            ctx.end();
            BLImageData data;
            image.get_data(&data);
            pixels_.resize(std::size_t(width) * std::size_t(height));
            for (int y = 0; y < height; ++y) {
                const std::uint8_t* row = static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride;
                std::copy(row, row + width, pixels_.begin() + std::size_t(y) * std::size_t(width));
            }
        }

        int width() const { return width_; }
        int height() const { return height_; }
        double scale() const { return scale_; }
        std::uint8_t at(int x, int y) const { return pixels_[std::size_t(y) * std::size_t(width_) + std::size_t(x)]; }
        bool inside(int x, int y) const { return at(x, y) >= 128; }

        double area() const {
            double sum = 0.0;
            for (std::uint8_t value : pixels_) {
                sum += value / 255.0;
            }
            return sum / (scale_ * scale_);
        }

        // A filled pixel with an unfilled neighbour (the page edge counts as unfilled).
        bool boundary(int x, int y) const {
            if (!inside(x, y)) {
                return false;
            }
            return x == 0 || y == 0 || x == width_ - 1 || y == height_ - 1 || !inside(x - 1, y) || !inside(x + 1, y) || !inside(x, y - 1) || !inside(x, y + 1);
        }

        static CoverageDifference compare(const CoverageMask& a, const CoverageMask& b) {
            CoverageDifference result;
            result.areaA = a.area();
            result.areaB = b.area();
            for (int y = 0; y < a.height_; ++y) {
                for (int x = 0; x < a.width_; ++x) {
                    if (a.inside(x, y) != b.inside(x, y)) {
                        ++result.differing;
                    }
                }
            }
            const std::vector<float> toA = a.boundaryDistance();
            const std::vector<float> toB = b.boundaryDistance();
            float worst = 0.0f;
            int worstAt = 0;
            for (int y = 0; y < a.height_; ++y) {
                for (int x = 0; x < a.width_; ++x) {
                    const std::size_t i = std::size_t(y) * std::size_t(a.width_) + std::size_t(x);
                    if (a.boundary(x, y) && toB[i] > worst) {
                        worst = toB[i];
                        worstAt = int(i);
                    }
                    if (b.boundary(x, y) && toA[i] > worst) {
                        worst = toA[i];
                        worstAt = int(i);
                    }
                }
            }
            result.worstX = double(worstAt % a.width_) / a.scale_;
            result.worstY = double(worstAt / a.width_) / a.scale_;
            result.maxDistance = double(worst) / a.scale_;
            return result;
        }

    private:
        // For every pixel, the distance in pixels to the nearest boundary pixel of this mask (two-pass chamfer, 1 and sqrt 2 steps).
        std::vector<float> boundaryDistance() const {
            constexpr float kFar = 1e9f;
            constexpr float kDiagonal = 1.41421356f;
            std::vector<float> dist(pixels_.size(), kFar);
            const auto index = [&](int x, int y) { return std::size_t(y) * std::size_t(width_) + std::size_t(x); };
            for (int y = 0; y < height_; ++y) {
                for (int x = 0; x < width_; ++x) {
                    if (boundary(x, y)) {
                        dist[index(x, y)] = 0.0f;
                    }
                }
            }
            for (int y = 0; y < height_; ++y) {
                for (int x = 0; x < width_; ++x) {
                    float& d = dist[index(x, y)];
                    if (x > 0) {
                        d = std::min(d, dist[index(x - 1, y)] + 1.0f);
                    }
                    if (y > 0) {
                        d = std::min(d, dist[index(x, y - 1)] + 1.0f);
                        if (x > 0) {
                            d = std::min(d, dist[index(x - 1, y - 1)] + kDiagonal);
                        }
                        if (x < width_ - 1) {
                            d = std::min(d, dist[index(x + 1, y - 1)] + kDiagonal);
                        }
                    }
                }
            }
            for (int y = height_ - 1; y >= 0; --y) {
                for (int x = width_ - 1; x >= 0; --x) {
                    float& d = dist[index(x, y)];
                    if (x < width_ - 1) {
                        d = std::min(d, dist[index(x + 1, y)] + 1.0f);
                    }
                    if (y < height_ - 1) {
                        d = std::min(d, dist[index(x, y + 1)] + 1.0f);
                        if (x < width_ - 1) {
                            d = std::min(d, dist[index(x + 1, y + 1)] + kDiagonal);
                        }
                        if (x > 0) {
                            d = std::min(d, dist[index(x - 1, y + 1)] + kDiagonal);
                        }
                    }
                }
            }
            return dist;
        }

        int width_ = 0;
        int height_ = 0;
        double scale_ = 1.0;
        std::vector<std::uint8_t> pixels_;
    };

}
