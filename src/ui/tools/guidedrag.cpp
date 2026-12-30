#include "curvy/ui/tools/guidedrag.h"

#include <cmath>
#include <stdexcept>

namespace {
    constexpr float kClickSlop = 4.0f;   // pixels (x + y) a press may move and still be a click
}

namespace curvy {

    GuideDrag::GuideDrag(SketchDocument& document, const SnapOptions* snaps, ArtworkSnaps* artwork)
        : document_(document), snapper_(document, snaps, artwork) {
        snapper_.setKinds(~SnapResult::bit(SnapResult::Kind::Guide));
    }

    bool GuideDrag::begin(CanvasView& canvas, const newui::Point& viewPoint, bool grabExisting, bool snaps) {
        active_ = false;
        snap_ = SnapResult();
        const rulers::Region region = canvas.rulerAt(viewPoint);
        origin_ = false;
        pressedAt_ = viewPoint;
        if (region == rulers::Region::Corner) {
            origin_ = true;
            active_ = true;
            follow(canvas, viewPoint, snaps);
            return true;
        }
        if (region != rulers::Region::None) {
            // The top ruler makes a horizontal guide (a y), the left one a vertical guide (an x).
            guide_ = Guide{region == rulers::Region::Left, 0.0};
            index_.reset();
        } else {
            const std::optional<std::size_t> hit = canvas.guideAt(viewPoint);
            if (!grabExisting || !hit || document_.guidesLocked()) {
                return false;
            }
            guide_ = document_.guides()[*hit];
            index_ = hit;
        }
        active_ = true;
        follow(canvas, viewPoint, snaps);
        return true;
    }

    void GuideDrag::follow(CanvasView& canvas, const newui::Point& viewPoint, bool snaps) {
        const BLPoint at = canvas.toDocument(viewPoint);
        if (origin_) {
            if (std::abs(viewPoint.x - pressedAt_.x) + std::abs(viewPoint.y - pressedAt_.y) >= kClickSlop) {
                canvas.setOriginPreview(at);
            }
            return;
        }
        // Over a ruler the guide is about to be dropped back, so nothing pulls it there.
        snap_ = snaps && canvas.rulerAt(viewPoint) == rulers::Region::None ? snapper_.snapAxis(at, double(canvas.zoom()), guide_.vertical) : SnapResult();
        const BLPoint to = snap_.snapped() ? snap_.point : at;
        guide_.position = guide_.vertical ? to.x : to.y;
        CanvasView::GuidePreview preview;
        preview.replaces = index_;
        preview.guide = guide_;
        canvas.setGuidePreview(preview);
    }

    bool GuideDrag::move(CanvasView& canvas, const newui::Point& viewPoint, bool snaps) {
        if (!active_) {
            return false;
        }
        follow(canvas, viewPoint, snaps);
        return true;
    }

    bool GuideDrag::overOwnRuler(const CanvasView& canvas, const newui::Point& viewPoint) const {
        const rulers::Region region = canvas.rulerAt(viewPoint);
        return region == (guide_.vertical ? rulers::Region::Left : rulers::Region::Top);
    }

    bool GuideDrag::end(CanvasView& canvas, const newui::Point& viewPoint, bool snaps) {
        if (!active_) {
            return false;
        }
        follow(canvas, viewPoint, snaps);
        active_ = false;
        snap_ = SnapResult();
        canvas.setGuidePreview(std::nullopt);
        if (origin_) {
            origin_ = false;
            canvas.setOriginPreview(std::nullopt);
            if (std::abs(viewPoint.x - pressedAt_.x) + std::abs(viewPoint.y - pressedAt_.y) < kClickSlop) {
                onCornerClick(*this);
            } else if (canvas.rulerAt(viewPoint) == rulers::Region::None) {
                const BLPoint at = canvas.toDocument(viewPoint);
                const BLRect page = document_.pageRect();
                try {
                    document_.setRulerOrigin(RulerOrigin{at.x - page.x, at.y - page.y});
                } catch (const std::runtime_error&) {
                    // not a finite point: the origin stays
                }
            }
            return true;
        }
        try {
            if (index_) {
                if (overOwnRuler(canvas, viewPoint)) {
                    document_.removeGuide(*index_);
                } else {
                    document_.moveGuide(*index_, guide_.position);
                }
            } else if (!overOwnRuler(canvas, viewPoint)) {
                document_.setGuidesVisible(true);   // pulling one out of a ruler shows the guides, as in Illustrator
                document_.addGuide(guide_.vertical, guide_.position);
            }
        } catch (const std::runtime_error&) {
            // refused (a locked set or a position that is not a number): the drag simply ends
        }
        index_.reset();
        return true;
    }

    void GuideDrag::cancel(CanvasView& canvas) {
        if (active_) {
            active_ = false;
            origin_ = false;
            snap_ = SnapResult();
            index_.reset();
            canvas.setGuidePreview(std::nullopt);
            canvas.setOriginPreview(std::nullopt);
        }
    }

}
