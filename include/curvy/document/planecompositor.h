#pragma once

#include "curvy/document/cameranode.h"

#include <jitnodes/geo/floatImage.h>
#include <jitnodes/geo/imageFilters.h>
#include <jitnodes/graph/node.h>

#include <vector>

namespace jitnodes {
    class ThreadPool;
}

namespace curvy {

    // One plane of a camera's picture, drawn: a layer or group with a depth or a brightness of its own, or planes that go on together because
    // the object around them fades or blends as one.
    // @reflect ignore=true
    struct RenderedPlane {
        // Any result with pixels, 8-bit or float; its pixel (0, 0) is (x, y) of the camera's picture. Null for a plane that holds others.
        jitnodes::ImageHandle picture;
        int x = 0, y = 0;
        double depth = 0.0;             // points behind the artboard's plane
        float brightness = 0.0f;        // stops
        float opacity = 1.0f;
        int blend = 0;                  // of blendmodes::names()
        bool additive = false;          // its light is added to what is behind it (additive splats)
        bool background = false;        // haze reaches it only with CameraHaze::fill, and then covers what is see-through in it too
        // Out of focus, in pixels of the camera's picture. The plane's own picture reaches as far past the camera's as this does, since what lies
        // there is spread into it. Not for a plane that holds others: those have their own.
        jitnodes::imageFilters::Aperture aperture;
        std::vector<RenderedPlane> inside;   // back to front: put together on their own first
        int drawing = -1;               // for whoever drew it to know it by; the compositor does not use it
    };

    // Stages 2 and 3 of docs/image-effects-plan.md 2a: the planes' pictures made linear float, brightened, hazed, blurred and put together. Nothing here
    // calls Blend2D.
    namespace planecompositor {

        // `planes` (back to front) as one picture of width x height pixels, in linear light, with what is above white kept. `distance` is the
        // camera's from the artboard's plane, `haze` its haze. Plain planes go over each other in linear light; one with a blend mode, and an
        // additive one, is put on in sRGB-encoded float, as Blend2D and the canvas do it.
        jitnodes::FloatImage putTogether(const std::vector<RenderedPlane>& planes, int width, int height, double distance, const CameraHaze& haze,
                                         jitnodes::ThreadPool* pool = nullptr);

        // Blend mode `mode` of one sRGB-encoded channel, `source` on `backdrop`, both opaque. Light above white stays above it.
        float blended(int mode, float backdrop, float source);

    }

}
