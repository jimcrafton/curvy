#pragma once

#include <newui/geometry.h>

#include <cstddef>
#include <vector>

namespace curvy {

    // The sizes of the recent documents' dock (docs/shell-plan.md S8 stage 3), in pixels: snapshots at rest, how far they magnify and over
    // what distance. The magnification follows docs/dock-bounce-effect.txt: a quarter cosine around the pointer.
    // @reflect ignore=true
    struct DockMetrics {
        float tileWidth = 44.0f;
        float tileHeight = 28.0f;
        float gap = 6.0f;
        float top = 0.0f;          // the snapshots' top edge; they grow downwards from it
        float corner = 4.0f;       // a snapshot frame's corner radius at rest; it grows with the snapshot
        float maxScale = 2.0f;     // under the pointer
        float radius = 110.0f;     // beyond this distance from the pointer a snapshot stays at rest size
    };

    // 1 at rest, maxScale under the pointer (distance 0), falling off as a quarter cosine out to the radius.
    float dockMagnification(float distance, const DockMetrics& metrics = DockMetrics());

    // The width of `count` snapshots at rest, with the gaps between them.
    float dockRestWidth(std::size_t count, const DockMetrics& metrics = DockMetrics());

    // The rectangles of `count` snapshots whose row starts at `left`, `amount` of the way (0 at rest, 1 fully) magnified around pointerX.
    // The scales come from the rest positions, so the row does not chase its own growth; the row widens about the pointer, so the snapshot
    // under the pointer stays under it.
    std::vector<newui::Rect> dockTileRects(std::size_t count, float left, float pointerX, float amount, const DockMetrics& metrics = DockMetrics());

    // The snapshot whose column (with half a gap on each side) holds x; -1 for none.
    int dockIndexAt(const std::vector<newui::Rect>& tiles, float x, const DockMetrics& metrics = DockMetrics());

    // `inner` (width / height `aspect`) fitted inside `box`, centred: the whole page shows.
    newui::Rect fitAspect(const newui::Rect& box, float aspect);
    // `inner` (width / height `aspect`) covering `box`, centred: the box is filled and the page cropped.
    newui::Rect coverAspect(const newui::Rect& box, float aspect);

    // A value springing towards its target with a little overshoot: the dock's bounce. One step per frame.
    // @reflect ignore=true
    struct DockSpring {
        float value = 0.0f;
        float velocity = 0.0f;
        float target = 0.0f;

        // False once it has settled on the target (value is then exactly the target).
        bool step();
        void jumpTo(float v) {
            value = v;
            velocity = 0.0f;
        }
    };

}
