#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/pathediting.h"

#include <blend2d/blend2d.h>
#include <jitnodes/geo/geometry.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace curvy {

    class SketchDocument;

    // What the artwork offers to snap to (docs/pen-plan.md, PI-28), found quickly: the anchors, segments and boxes of its shapes and the
    // baselines of its texts, where they are drawn. It is read again when it is asked after the artwork, the area or a lock changed. While held
    // (a drag) it stays as it was at the start, without what is being moved.
    // @reflect ignore=true
    class ArtworkSnaps {
    public:
        enum class Kind { Anchor, Corner, Center, Baseline, Midpoint, Path };
        static constexpr unsigned bit(Kind kind) { return 1u << unsigned(kind); }
        static constexpr unsigned everyKind = ~0u;

        struct Target {
            BLPoint at;
            Kind kind = Kind::Anchor;
        };
        // A segment of a path, or a baseline.
        struct Segment {
            BLPoint curve[4];
            bool straight = false;
            Kind kind = Kind::Path;
        };
        struct Hit {
            BLPoint at;
            Kind kind = Kind::Anchor;
            double distance = 0.0;
        };
        // A path some of whose anchors are moved: the others, and the segments between them, stay targets.
        struct Moving {
            PathShape shape;
            std::set<std::size_t> anchors;
        };

        explicit ArtworkSnaps(SketchDocument& document) : document_(document) {}
        virtual ~ArtworkSnaps() = default;
        ArtworkSnaps(const ArtworkSnaps&) = delete;
        ArtworkSnaps& operator=(const ArtworkSnaps&) = delete;

        // Called before each question; one that knows where the artwork shows calls look().
        virtual void refresh() {}
        // The artwork to snap to and the part of it that counts (all of it without one); `locked`: that of locked objects too.
        void look(const jitnodes::GeometryHandle& artwork, const std::optional<BLRect>& area, bool locked);
        // From now until release() the targets are those there are now, without `items` (shapes, groups and layers) and with what stays of `paths`.
        void hold(const std::vector<NodeRef>& items, const std::vector<Moving>& paths = {});
        void release();
        bool held() const { return held_; }

        // The nearest anchor, corner, centre or end of a baseline within `reach`, else the nearest midpoint.
        std::optional<Hit> pointNear(const BLPoint& at, double reach, unsigned kinds = everyKind) const;
        // The nearest place on a segment or a baseline.
        std::optional<Hit> pathNear(const BLPoint& at, double reach, unsigned kinds = everyKind) const;
        // The anchor, corner or centre whose x (`vertical`) or y is nearest to that of `at`; of several in line the nearest one.
        std::optional<Hit> lineNear(const BLPoint& at, double reach, bool vertical, unsigned kinds = everyKind) const;
        // Where the line through `from` in unit direction `direction` crosses segments within `reach` of `at`.
        std::vector<BLPoint> crossings(const BLPoint& from, const BLPoint& direction, const BLPoint& at, double reach) const;

        // What there is to find.
        const std::vector<Target>& targets() const { return targets_; }
        const std::vector<Segment>& segments() const { return segments_; }
        // The point of a segment nearest to `at`.
        static BLPoint nearestOn(const Segment& segment, const BLPoint& at);
        static bool linesUp(Kind kind) { return kind == Kind::Anchor || kind == Kind::Corner || kind == Kind::Center; }

    private:
        // Which entries lie in each cell of a grid over the targets.
        struct Buckets {
            std::vector<std::uint32_t> starts;
            std::vector<std::uint32_t> entries;
        };
        struct Cells {
            int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
        };

        void build(const std::set<std::uint32_t>& without, const std::vector<Moving>& paths);
        void addShapes(const std::set<std::uint32_t>& without);
        void addPath(const Moving& path);
        void addTarget(const BLPoint& at, Kind kind);
        void addSegment(const Segment& segment);
        void addText(const NodeRef& text);
        void addBox(const BLBox& box, std::size_t anchorsFrom);
        bool objectLocked(std::uint32_t uid);
        void index();
        Cells cellsOf(const BLBox& box) const;
        void cover(const BLPoint curve[4], int depth, std::uint32_t entry, std::vector<std::pair<std::uint32_t, std::uint32_t>>& covered) const;
        static Buckets sorted(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& covered, std::size_t cells);

        SketchDocument& document_;
        jitnodes::GeometryHandle artwork_;
        std::optional<BLRect> area_;
        std::uint64_t revision_ = 0;
        bool withLocked_ = false;
        bool looked_ = false;
        bool holding_ = false;   // hold() is reading: look() does not build what hold() is about to
        bool held_ = false;

        std::vector<Target> targets_;
        std::vector<Segment> segments_;
        std::unordered_map<std::uint32_t, bool> locked_;
        BLBox bounds_ = BLBox(0.0, 0.0, 0.0, 0.0);
        int columns_ = 0;
        int rows_ = 0;
        Buckets targetCells_;
        Buckets segmentCells_;
        std::vector<std::uint32_t> byX_;   // targets that line up, by x and then y
        std::vector<std::uint32_t> byY_;
    };

    // Holds the targets for a drag, until it goes.
    // @reflect ignore=true
    class SnapHold {
    public:
        SnapHold(ArtworkSnaps* snaps, const std::vector<NodeRef>& items, const std::vector<ArtworkSnaps::Moving>& paths = {}) : snaps_(snaps) {
            if (snaps_ != nullptr) {
                snaps_->hold(items, paths);
            }
        }
        ~SnapHold() {
            if (snaps_ != nullptr) {
                snaps_->release();
            }
        }
        SnapHold(const SnapHold&) = delete;
        SnapHold& operator=(const SnapHold&) = delete;

    private:
        ArtworkSnaps* snaps_;
    };

}
