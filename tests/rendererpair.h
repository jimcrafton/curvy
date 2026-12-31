#pragma once

// The document's picture from both renderers, 8-bit and float, and how far they are apart in 8 bits.

#include "curvy/document/rendernode.h"
#include "curvy/document/sketchdocument.h"

#include <jitnodes/geo/floatImage.h>
#include <jitnodes/geo/raster.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace rendererpair {

    struct Difference {
        std::size_t pixels = 0;
        std::size_t inside = 0;   // more than 2 levels off where the picture is even
        std::size_t edges = 0;    // more than 2 levels off beside an edge
        int worst = 0;            // of the inside ones
        int worstEdge = 0;
        double mean = 0.0;        // levels, over every channel
    };

    inline int channel(std::uint32_t px, int c) { return int((px >> (8 * c)) & 255u); }

    inline int apart(std::uint32_t a, std::uint32_t b) {
        int most = 0;
        for (int c = 0; c < 4; ++c) {
            most = (std::max)(most, std::abs(channel(a, c) - channel(b, c)));
        }
        return most;
    }

    // A pixel is beside an edge when one of its neighbours in either picture is more than 2 levels from it: both renderers put the same outline
    // there but work out how much of the pixel it covers in their own way.
    inline Difference compare(const jitnodes::Image& a, const jitnodes::Image& b) {
        Difference out;
        out.pixels = a.pixels.size();
        if (a.width != b.width || a.height != b.height || a.pixels.size() != b.pixels.size()) {
            ADD_FAILURE() << a.width << " x " << a.height << " and " << b.width << " x " << b.height;
            return out;
        }
        const auto at = [](const jitnodes::Image& image, int x, int y) { return image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)]; };
        double sum = 0.0;
        for (int y = 0; y < a.height; ++y) {
            for (int x = 0; x < a.width; ++x) {
                const std::uint32_t one = at(a, x, y), two = at(b, x, y);
                for (int c = 0; c < 4; ++c) {
                    sum += std::abs(channel(one, c) - channel(two, c));
                }
                const int off = apart(one, two);
                if (off <= 2) {
                    continue;
                }
                bool edge = false;
                for (int dy = -1; dy <= 1 && !edge; ++dy) {
                    for (int dx = -1; dx <= 1 && !edge; ++dx) {
                        const int nx = std::clamp(x + dx, 0, a.width - 1), ny = std::clamp(y + dy, 0, a.height - 1);
                        edge = apart(at(a, nx, ny), one) > 2 || apart(at(b, nx, ny), two) > 2;
                    }
                }
                ++(edge ? out.edges : out.inside);
                (edge ? out.worstEdge : out.worst) = (std::max)(edge ? out.worstEdge : out.worst, off);
            }
        }
        out.mean = sum / double((std::max)(out.pixels, std::size_t(1)) * 4u);
        return out;
    }

    inline curvy::RenderNode& renderNodeOf(curvy::SketchDocument& document) {
        return dynamic_cast<curvy::RenderNode&>(document.network().node(document.rendererNode()));
    }

    // What a render to disk gets at the document's time, with the node's `renderer` as asked.
    inline jitnodes::ImageHandle drawn(curvy::SketchDocument& document, curvy::RenderPixels pixels, jitnodes::NodeId node = jitnodes::invalidNodeId) {
        document.network().node(document.rendererNode()).setFloat("renderer", pixels == curvy::RenderPixels::Float ? 1.0f : 0.0f);
        document.network().markDirty(document.rendererNode());
        return document.network().cookImage(node != jitnodes::invalidNodeId ? node : document.rendererNode());
    }

    inline jitnodes::Image bytes(const jitnodes::ImageHandle& picture) {
        jitnodes::Image out;
        EXPECT_TRUE(picture != nullptr && picture->readPixels(out));
        return out;
    }

    inline jitnodes::FloatImage light(const jitnodes::ImageHandle& picture) {
        jitnodes::FloatImage out;
        EXPECT_TRUE(picture != nullptr && picture->readFloatPixels(out));
        out.convert(true);
        return out;
    }

    inline Difference difference(curvy::SketchDocument& document, jitnodes::NodeId node = jitnodes::invalidNodeId) {
        const jitnodes::Image eight = bytes(drawn(document, curvy::RenderPixels::Bits8, node));
        return compare(eight, bytes(drawn(document, curvy::RenderPixels::Float, node)));
    }

}
