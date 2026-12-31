#pragma once

#include "curvy/document/artworksnaps.h"
#include "curvy/document/noderef.h"
#include "curvy/document/snapoptions.h"
#include "curvy/document/tracelayer.h"

#include <blend2d/blend2d.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    class SketchDocument;

    // Where a point landed when it was snapped.
    // @reflect ignore=true
    struct SnapResult {
        enum class Kind { None, Corner, Midpoint, Center, Intersection, Edge, Guide, Align, Anchor, Path, Baseline, Grid };

        BLPoint point;
        Kind kind = Kind::None;
        // For Align: the snap points this one lines up with (one when it lines up on one axis, two on both), painted as dotted lines to them; a
        // smart guide, for those of the artwork, runs on across both.
        BLPoint reference;
        BLPoint reference2;
        int references = 0;
        // Where the two lines end: the point, or of a shape being moved the point of it that lines up.
        BLPoint end;
        BLPoint end2;
        bool smart = false;
        bool smart2 = false;
        // Axes already fixed by an edge or a guide, so a line-up may only take the others. An artboard's edge fixes only the axis it is square to.
        bool heldX = false;
        bool heldY = false;
        // Which snap of a moved shape's points wins: 2 a point, 1 a midpoint of the artwork, 0 a place along something.
        int strength = 0;
        bool snapped() const { return kind != Kind::None; }
        // "none", "corner", "midpoint", "center", "intersection", "edge", "guide", "align", "anchor", "path", "baseline" or "grid": what
        // scripts see.
        static const char* kindName(Kind kind);
        // The kind of that name; none for "none" and any other text.
        static std::optional<Kind> kindFromName(const std::string& name);
        // What the label at the point says: "on path", "aligned"; empty for None.
        static const char* labelOf(Kind kind);
        static constexpr unsigned bit(Kind kind) { return 1u << unsigned(kind); }
    };

    // Pulls a point (or a set of moving points) onto the document's guide geometry: the shapes of the trace layer (their corners, edge midpoints
    // and centres, then the nearest point of an edge), the artboards (the same points and edges of their rectangles) and the ruler guides; and,
    // given an ArtworkSnaps, onto the artwork. It only reads the document, so any tool can make one and ask. Nothing hidden snaps: a hidden
    // trace layer or hidden guides are skipped.
    //
    // Order: a point target (corner, midpoint, centre, or the crossing of two shapes' edges) within reach wins outright, the nearest one first. Otherwise the point goes onto the
    // nearest edge, and then onto a guide on each axis (a vertical guide sets x, a horizontal one sets y; a guide wins over an edge on its own
    // axis). Reach is kPixels on screen, so it is kPixels / zoom document points.
    //
    // The grid's lines count as guides do, on an axis no guide within reach sets.
    //
    // The artwork: a guide goes before it; then its anchors, corners, centres and ends of baselines (over a point target when nearer), then its
    // midpoints, then an edge or a place on one of its paths, whichever is nearer.
    // @reflect ignore=true
    class Snapper {
    public:
        static constexpr double kPixels = 8.0;

        // `options` is read at every query (not copied), so a toggle takes effect at once; null means everything on.
        explicit Snapper(const SketchDocument& document, const SnapOptions* options = nullptr, ArtworkSnaps* artwork = nullptr)
            : document_(document), options_(options), artwork_(artwork) {}

        // An artboard that does not attract, from now on: the one being moved or resized. The grid stays where it is now, though it counts from
        // the active artboard. An invalid reference: all of them attract, and the grid is where it shows.
        void leaveOutArtboard(const NodeRef& artboard);
        // The kinds (SnapResult::bit) snap() and the line-ups look for; all of them at first.
        void setKinds(unsigned kinds) { kinds_ = kinds; }

        // `exclude` names trace shapes that do not attract (the ones being moved).
        // `useRig` false leaves the perspective rig out (horizon, vanishing points, fan), for dragging the rig's own points.
        SnapResult snap(const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude = {}, bool useRig = true) const;

        // Lines a free point up with the x and/or y of the corners, midpoints and centres of the visible trace shapes and the artboards (and of
        // `extra`, such as the start of the line being drawn), and of the artwork's anchors, corners and centres, within reach: Align when either
        // axis matched, else None. For a point nothing else snapped.
        SnapResult align(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra = {}, const std::vector<std::size_t>& exclude = {}) const;

        // snap(), then line-up on whichever axis is still free (a guide fixes only one axis, so the other can still line up with a shape).
        SnapResult snapAligned(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra = {}, const std::vector<std::size_t>& exclude = {}) const;

        // For a point of which only the x (`vertical`) or the y counts, such as a guide or a side of a box: what snap() finds when it sets that one,
        // else a line-up on it.
        SnapResult snapAxis(const BLPoint& point, double zoom, bool vertical) const;

        // For a point that is held on a ray (a line locked square to an edge): `point` is where the pointer put it on the ray from `origin` in
        // unit direction `direction`. It is pulled to where the ray crosses an edge of a trace shape or an artboard, a path of the artwork, or a
        // ruler guide, ahead of the origin, when that is within reach of `point`; Intersection for an edge or a path, Guide for a guide. It also
        // lines up with the x or y of any corner, midpoint or centre of a trace shape or an artboard, and of the artwork as align() does (Align,
        // with `reference` set): the spot on the ray at that point's x or that point's y. The result stays on the ray; not snapped returns `point`.
        SnapResult snapOnRay(const BLPoint& origin, const BLPoint& direction, const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude = {}) const;

        // For the end of a handle being dragged: snapAligned at `end`, or (`onRay`) snapOnRay on the line from `anchor` to it. Never onto the
        // anchor itself, where the handle would be gone.
        SnapResult snapHandle(const BLPoint& anchor, const BLPoint& end, bool onRay, double zoom, const std::vector<BLPoint>& extra = {}) const;

        // A point dragged from `origin` that heads within kRayDegrees of a vanishing point locks onto the line to it (either way along it) and
        // stacks the ray snaps of snapOnRay. `point` is the final place (the snap, or the nearest spot on the ray), `snap` the ray snap that
        // was taken (not snapped when none) and `direction` the ray locked onto. Nothing (no lock) when the perspective snap is off, the layer is
        // hidden, there is no vanishing point in line or the drag is under 4 pixels.
        static constexpr double kRayDegrees = 3.0;
        struct RayLock {
            BLPoint point;
            SnapResult snap;
            BLPoint direction;
        };
        std::optional<RayLock> perspectiveLock(const BLPoint& origin, const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude = {}) const;

        // For a shape that is being dragged: `points` are its snap points where it started, `delta` how far it has been dragged. Returns the
        // delta corrected by the pull of one of the points (the delta itself when none feels any), and where that point landed. A point that
        // lands on a corner, midpoint or centre beats one that only slides onto an edge or a guide; among equals the smallest pull wins.
        struct MoveResult {
            BLPoint delta;
            SnapResult hit;
        };
        MoveResult snapMove(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude = {}) const;
        // The same question answered by line-up (see align): on each axis the moved point that has to be pulled least to line up with another
        // shape's point decides. For a drag that snapMove left alone.
        MoveResult alignMove(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude = {}) const;
        // What a dragged shape does: snapMove, else alignMove, and only then a place on a path of the artwork.
        MoveResult move(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude = {}) const;

        // A small mark at the snapped point (nothing for None): a square on a corner or an anchor, a diamond on a midpoint, a ring on a centre, a
        // cross on an edge, a path, a baseline or a guide. `origin` is the page's top left in the context's pixels.
        static void paintMarker(BLContext& ctx, const SnapResult& result, const BLPoint& origin, double zoom);

    private:
        // What a point lines up with, on each axis.
        struct Lines {
            struct Line {
                BLPoint target;
                double distance = 0.0;
                bool smart = false;
            };
            std::optional<Line> x;
            std::optional<Line> y;
        };

        SnapOptions on() const { return options_ != nullptr ? *options_ : SnapOptions(); }
        bool wants(SnapResult::Kind kind) const { return (kinds_ & SnapResult::bit(kind)) != 0; }
        // The artwork's targets as they are now; null without any.
        const ArtworkSnaps* artworkNow() const;
        unsigned artworkKinds() const;
        // The distance between the grid's lines; 0 while it does not snap.
        double gridStep() const;
        BLPoint gridZero() const;
        // The artboards as rectangles, for their snap points and edges; none while snapping to them is off.
        std::vector<TraceItem> artboardOutlines() const;
        // `paths` false leaves out places along the artwork's paths.
        SnapResult snapTo(const BLPoint& point, double zoom, const std::vector<std::size_t>& exclude, bool useRig, bool paths) const;
        MoveResult pull(const std::vector<BLPoint>& points, const BLPoint& delta, double zoom, const std::vector<std::size_t>& exclude, bool paths) const;
        Lines linesOf(const BLPoint& point, double zoom, const std::vector<BLPoint>& extra, const std::vector<std::size_t>& exclude) const;
        static void lineUp(SnapResult& result, const Lines& lines);

        const SketchDocument& document_;
        const SnapOptions* options_ = nullptr;
        ArtworkSnaps* artwork_ = nullptr;
        unsigned kinds_ = ~0u;
        NodeRef leftOut_;
        std::optional<BLPoint> heldZero_;   // the grid's origin while an artboard is left out
    };

}
