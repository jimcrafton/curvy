#pragma once

#include <blend2d/blend2d.h>

#include <cstdint>
#include <string>

namespace curvy {

    // Where a node type's picture comes from (GD-16): an asset's own SVG text (its definition's icon), the file its NodeTypeInfo::icon names
    // (Resources/icons/nodes/<icon>.svg), its own file (Resources/icons/nodes/<type>.svg), its category's icon, else icons/nodes/node.svg.
    // The files are drawn in white on clear so they can take any colour.
    // @reflect ignore=true
    struct NodeIconSource {
        std::string source;     // a resource path, or SVG text
        bool svgText = false;
    };

    NodeIconSource nodeIconSource(const std::string& type, const std::string& categoryIcon);
    // The icon at `size` x `size` pixels in the colour `rgb` (0xRRGGBB); made once and kept. nullptr when it cannot be drawn.
    const BLImage* nodeIconImage(const NodeIconSource& source, int size, std::uint32_t rgb);
    // A node's icon tile in `box`: a rounded square of `rgb` faintly, the icon in `rgb` over it, and an amber dot on its corner for an asset.
    void paintNodeIcon(BLContext& ctx, const BLRect& box, const NodeIconSource& source, std::uint32_t rgb, bool asset);

}
