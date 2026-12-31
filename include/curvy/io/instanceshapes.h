#pragma once

#include "curvy/document/shapegeometry.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/instanceNode.h>
#include <jitnodes/graph/network.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace curvy {

    // Which shapes of a page's cooked geometry the instances of symbols drew, and which instances drew the same, for writers that store a
    // symbol once (SVG's <symbol>, a PDF form). Reads the graph the page was cooked from; both must outlive it.
    // @reflect ignore=true
    class InstanceShapes {
    public:
        InstanceShapes(const jitnodes::Network& root, const jitnodes::Geometry& geometry);

        const std::vector<jitnodes::ShapeRange>& shapes() const { return shapes_; }
        // The nodes a shape key names, from the root down: an instance has nodes of its own with the uids of its definition's. Null from the
        // first one that is not there.
        std::vector<jitnodes::Node*> nodesOf(const std::string& key) const;

        // One instance's shapes, [first, last) of shapes().
        struct Place {
            std::size_t first = 0;
            std::size_t last = 0;
            std::size_t depth = 0;           // the instance node's in nodesOf
            const jitnodes::InstanceNode* instance = nullptr;
            const jitnodes::Node* symbol = nullptr;
            jitnodes::Matrix2D toPage;       // from the symbol's own space
            double frame = 0.0;              // of the symbol
            bool ownValues = false;          // it gives exposed parameters values of its own
            // Places with the same number look the same but for where they are; one with values of its own has a number to itself.
            std::size_t drawing = 0;
            bool newDrawing = false;         // the first with its number
        };
        // The instance whose shapes start at `shape`, of the instances at nodes `depth` and deeper; the outermost when there are several.
        // `frame` is that of what is around it. Shapes from `last` on are not looked at. Ask once for each.
        std::optional<Place> placeAt(std::size_t shape, std::size_t last, std::size_t depth, double frame);

    private:
        void index(const jitnodes::Network& network);
        bool sameDrawing(const Place& a, const Place& b) const;

        const jitnodes::Network& root_;
        const jitnodes::Geometry& geometry_;
        ShapeGeometry paths_;
        std::vector<jitnodes::ShapeRange> shapes_;
        std::unordered_map<const jitnodes::Network*, std::unordered_map<std::uint32_t, jitnodes::Node*>> byUid_;
        std::map<std::pair<std::uint32_t, long long>, std::vector<Place>> drawings_;   // by the symbol's uid and the frame in thousandths
        std::size_t drawingCount_ = 0;
    };

}
