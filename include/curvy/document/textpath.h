#pragma once

#include <blend2d/blend2d.h>

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/node.h>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // One contour measured along its length (docs/text-plan.md, TX-15). Open, it goes on straight past both of its ends; closed, it goes round.
    // @reflect ignore=true
    class MeasuredCurve {
    public:
        // The first contour of `geometry` that has a length, its points through `m` first; nothing when there is none.
        static std::optional<MeasuredCurve> of(const jitnodes::Geometry& geometry, const jitnodes::Matrix2D& m);

        // A place on it and the way it runs there (a unit vector).
        struct Place {
            BLPoint at;
            BLPoint along;
        };

        double length() const { return length_; }
        bool closed() const { return closed_; }
        Place at(double distance) const;
        // The distance along it of the place nearest to a point, on the straight parts past its ends too unless `within`.
        double nearest(const BLPoint& point, bool within = false) const;
        // The same curve run the other way.
        MeasuredCurve reversed() const;
        void addTo(BLPath& path, const jitnodes::Matrix2D& view) const;
        // Its points through `m`; nothing when that leaves no length.
        std::optional<MeasuredCurve> through(const jitnodes::Matrix2D& m) const;

    private:
        // Two per straight piece, its start and its end.
        struct Sample {
            double distance = 0.0;
            BLPoint at;
            BLPoint along;
        };
        std::vector<Sample> samples_;
        double length_ = 0.0;
        bool closed_ = false;
    };

    // Bends a text laid out on a straight line onto a curve: the layout's x runs along the curve from `start`, its y across it.
    // @reflect ignore=true
    struct TextBend {
        MeasuredCurve curve;
        double start = 0.0;    // where along the curve the layout's x = 0 goes
        double drop = 0.0;     // how far the first baseline is off the curve, to the right of the way it runs
        double align = 0.0;    // TextStyle::align

        BLPoint apply(double x, double y) const;
        // The layout's point that goes there; on a closed curve, the one a text of this alignment reaches first.
        BLPoint back(const BLPoint& point) const;
    };

    // Where a text's layout is on the page: bent or not, then a matrix.
    // @reflect ignore=true
    struct TextPlace {
        std::optional<TextBend> bend;
        jitnodes::Matrix2D matrix;

        bool usable() const { return matrix.invertible(); }
        BLPoint apply(double x, double y) const;
        // Where a point of something that stays straight goes, such as a letter: placed on the curve by `middle`, the layout's x of its middle.
        BLPoint applyRigid(double middle, double x, double y) const;
        BLPoint back(const BLPoint& point) const;
        // How much longer a short line of the layout is on the page.
        double scale() const;
        // A line and a box of the layout; the parts that run along the text are bent with it.
        void addLine(BLPath& path, const BLPoint& from, const BLPoint& to, const jitnodes::Matrix2D& view = jitnodes::Matrix2D()) const;
        void addBox(BLPath& path, const BLBox& box, const jitnodes::Matrix2D& view = jitnodes::Matrix2D()) const;
    };

    namespace textpaths {

        // What an object draws along, before any fill, stroke or brush: the contour of its generator with the transforms after it, measured in the
        // space around the object's network turned into the page's. Reads the graph without cooking it, so a node may ask while others cook.
        // Nothing for a text, for a node that is neither a shape object nor inside one, and for one whose nodes cannot be cooked on their own.
        std::optional<MeasuredCurve> onPage(const jitnodes::Network& network, jitnodes::NodeId object, double time);

        // From the space inside a network to the page's.
        jitnodes::Matrix2D pageOf(const jitnodes::Network& network, double time);

        // Makes a Text node run along the curve of a shape object of the same document; its other values stay.
        void follow(jitnodes::Network& network, jitnodes::NodeId text, const jitnodes::Network& around, jitnodes::NodeId curve);

        // The bend of a Text node of kind Path; `ascent` is its layout's. Nothing when it has no curve to follow now.
        std::optional<TextBend> bendOf(const jitnodes::Network& network, jitnodes::NodeId text, double ascent, double time);

    }

}
