#pragma once

#include <jitnodes/geo/geometry.h>

#include <blend2d/blend2d.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // How the two handles of an anchor go together: Corner, each on its own; Smooth, in one line; Symmetric, in one line and equally long.
    // The values are what the point attribute `ptype` holds.
    enum class PointType { Corner, Smooth, Symmetric };

    // @reflect ignore=true
    struct PathAnchor {
        BLPoint at;
        BLPoint in;                // both handles in the path's space; at the anchor itself when there is none
        BLPoint out;
        PointType type = PointType::Corner;
        std::uint32_t point = 0;   // its index in the geometry it was read from, and those of its handles (its own when it has none)
        std::uint32_t inPoint = 0;
        std::uint32_t outPoint = 0;
        bool made = false;         // added by an edit: `point` only says whose attributes it takes

        bool hasIn() const { return in.x != at.x || in.y != at.y; }
        bool hasOut() const { return out.x != at.x || out.y != at.y; }
    };

    // One primitive of a stored path.
    // @reflect ignore=true
    struct PathContour {
        bool closed = false;
        bool cubic = false;
        std::uint32_t primitive = 0;
        std::vector<PathAnchor> anchors;

        std::size_t segmentCount() const { return anchors.size() < 2 ? 0 : closed ? anchors.size() : anchors.size() - 1; }
        // The curve of segment `segment`, from anchor `segment` to the next one (round to the first in a closed contour).
        void curve(std::size_t segment, BLPoint out[4]) const;
    };

    // The anchors and handles of a stored path (docs/pen-plan.md, PI-24): read from its geometry, changed, and written back. All positions are
    // in the path's own space. An anchor is named by its number, counted through the contours in order: it stays the same when straight lines
    // become curves, which the point indices of the geometry do not. A straight segment of a cubic primitive has handles at its thirds in
    // the geometry and none here; it stays straight when its ends move.
    // Contours of indexed primitives can share points (docs/indexed-primitives-plan.md, DG-61). Each has an anchor there, and those anchors are one
    // point: what moves, converts or removes one does it to all of them, and a handle two contours share is one handle.
    // @reflect ignore=true
    class PathPoints {
    public:
        // Where an anchor is: its contour and its place in it.
        using Place = std::pair<std::size_t, std::size_t>;

        PathPoints() = default;
        explicit PathPoints(const jitnodes::Geometry& geometry);
        // The same, but anchors joined by a segment without any length are one: a generator gives a sharp corner the two anchors a rounded one
        // needs. written() then makes the geometry anew without them; moved() keeps them.
        static PathPoints welded(const jitnodes::Geometry& geometry);
        bool hasWelds() const { return !welds_.empty(); }
        // Anchors that come from no geometry (a path being made): written() takes an empty one as the source.
        explicit PathPoints(std::vector<PathContour> contours) : contours_(std::move(contours)) {}

        const std::vector<PathContour>& contours() const { return contours_; }
        const PathAnchor& anchor(const Place& place) const { return contours_[place.first].anchors[place.second]; }
        std::size_t anchorCount() const;
        bool sharesPoints() const { return !sharedAnchors_.empty() || !sharedHandles_.empty(); }
        // These anchors and those that are the same points.
        std::set<std::size_t> withShared(const std::set<std::size_t>& anchors) const;
        bool isShared(const Place& place) const { return !sharedAnchors_.empty() && samePoint(place).size() > 1; }
        // The first anchor of each point among these: as many as there are points.
        std::set<std::size_t> onePerPoint(const std::set<std::size_t>& anchors) const;
        // Replaces an anchor as it is; its point indices stay.
        void set(const Place& place, const PathAnchor& anchor);
        std::optional<Place> find(std::size_t number) const;
        std::size_t numberOf(const Place& place) const;
        // The anchors a segment joins.
        std::pair<std::size_t, std::size_t> ends(std::size_t contour, std::size_t segment) const;

        void move(const std::set<std::size_t>& anchors, double dx, double dy);
        // Moves the anchor to `at` with its handles.
        void moveTo(const Place& place, const BLPoint& at);
        // Moves the out or the in handle: the other one keeps the line of a smooth anchor, and the length too of a symmetric one. `breaks`
        // makes the anchor a corner first.
        void moveHandle(const Place& place, bool out, const BLPoint& to, bool breaks = false);
        // Gives the anchor symmetric handles, the out one ending at `to`.
        void pullHandles(const Place& place, const BLPoint& to);
        // Makes a handle this long, by the same rules; nothing for a handle that is not there.
        void setHandleLength(const Place& place, bool out, double length);
        // Sets one handle and nothing else.
        void setHandle(const Place& place, bool out, const BLPoint& to);
        // Moves the point at `t` of a segment by (dx, dy) through its two handles; the anchors stay, and the handles on the other side of
        // them follow by their type.
        void bend(std::size_t contour, std::size_t segment, double t, double dx, double dy);
        // Smooth and symmetric turn the handles into one line; an anchor without handles gets them along the line between its neighbours.
        void setType(const Place& place, PointType type);
        // Corner takes the handles away. Smooth lays them along the line between the neighbours, a third of the way to each; an anchor whose
        // handles are in one line already keeps them, and so does an end with its one handle. Symmetric makes them equally long as well.
        void convert(const Place& place, PointType type);
        // Lays the handles along the line between the neighbours, a third of the way to each, whatever they were; the anchor is smooth. Only
        // this anchor, not the others on its point.
        void smoothen(const Place& place);
        // Sets one handle; the anchor becomes the type its handles then show.
        void placeHandle(const Place& place, bool out, const BLPoint& to);
        // Adds an anchor at `t` (0 to 1) of a segment and returns where it is. The curve stays as it is: the handles beside it get shorter, so
        // a symmetric neighbour becomes smooth. The new anchor is smooth, or a corner on a straight segment. Another contour along the same
        // points keeps its segment as it was.
        Place insert(std::size_t contour, std::size_t segment, double t);
        // Adds anchors after the last anchor of an open contour, or before its first. They are in the order they were drawn, away from that
        // end: the first is next to it, and `in` is the handle towards it.
        void extend(std::size_t contour, bool last, const std::vector<PathAnchor>& anchors);
        // Joins the last anchor of an open contour to its first by a segment; with `merge` the two become one anchor between them.
        void close(std::size_t contour, bool merge = false);
        // Joins an end of one open contour to an end of another by a segment, or with `merge` makes the two ends one anchor. The first keeps
        // its place and direction; the other goes.
        void join(std::size_t contour, bool last, std::size_t other, bool otherLast, bool merge = false);
        // Takes the segment that ends at this anchor out of a closed contour, which then starts there.
        void open(std::size_t contour, std::size_t anchor);
        // Cuts a contour at these of its anchors, each of which becomes two. An open one is cut into pieces (its ends are no cuts); a closed one
        // opens at the first and is cut into pieces at the others. The contour is the first piece; the others are returned, in order.
        std::vector<PathContour> cut(std::size_t contour, const std::set<std::size_t>& anchors);
        // The contour runs the other way; it is drawn the same.
        void reverse(std::size_t contour);
        // Turned round: the first anchor becomes the last.
        static void reverse(std::vector<PathAnchor>& anchors);
        // Joins what is left; a contour with fewer than two anchors goes.
        void remove(const std::set<std::size_t>& anchors);

        // The geometry with these anchors: `source`, the one read, with the points moved, or made again when anchors are gone or a contour of
        // straight lines has got handles. Every other attribute stays with its points; `ptype` is written when a contour is cubic. Contours of
        // indexed primitives go on sharing the points they shared, where they still have them in one place. Throws std::runtime_error when it
        // would have to make geometry with a mesh anew.
        jitnodes::GeometryHandle written(const jitnodes::Geometry& source) const;

        // `source`, the geometry read, with its points where the anchors and handles are now: as many as before, for anchors that only moved. Null
        // when a contour of straight lines has got handles.
        std::shared_ptr<jitnodes::Geometry> moved(const jitnodes::Geometry& source) const;

        // How many anchors a geometry has, without reading them.
        static std::size_t anchorCount(const jitnodes::Geometry& geometry);
        // The type the handles of an anchor show: in line within a degree or so, and equally long within 1 percent.
        static PointType typeOf(const PathAnchor& anchor);
        // Writes `ptype` for a path as it is made. A path of straight lines only gets none: its anchors are corners.
        static void writeTypes(jitnodes::Geometry& geometry);

    private:
        PathAnchor& at(const Place& place) { return contours_[place.first].anchors[place.second]; }
        using Handle = std::pair<Place, bool>;   // true for the out handle

        static bool follow(PathAnchor& anchor, bool out);
        // follow() for the handle moved and for every other one that moves with it.
        void followAll(const Place& place, bool out);
        void setTypeAt(const Place& place, PointType type);
        void convertAt(const Place& place, PointType type);
        std::vector<Place> samePoint(const Place& place) const;
        // The handles that are one point with this one, itself among them; null for a handle of its own.
        const std::vector<Handle>* sameHandle(const Place& place, bool out) const;
        std::uint32_t handlePoint(const Place& place, bool out) const { return out ? anchor(place).outPoint : anchor(place).inPoint; }
        void findShared();
        std::shared_ptr<jitnodes::Geometry> writtenIndexed(const jitnodes::Geometry& source) const;

        std::vector<PathContour> contours_;
        bool indexed_ = false;                                          // the geometry read has indexed primitives
        std::map<std::uint32_t, std::vector<Place>> sharedAnchors_;     // by point, those with more than one
        std::map<std::uint32_t, std::vector<Handle>> sharedHandles_;
        std::vector<std::pair<std::uint32_t, Place>> welds_;   // the points of the geometry read that lie on an anchor besides its own
    };

    inline constexpr const char* pointTypeAttrib = "ptype";

    const char* pointTypeName(PointType type);                          // "corner", "smooth", "symmetric"
    std::optional<PointType> pointTypeNamed(const std::string& name);

}
