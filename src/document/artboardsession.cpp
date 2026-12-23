#include "curvy/document/artboardsession.h"

#include <jitnodes/core/matrix2d.h>

#include <stdexcept>

namespace curvy {

    using jitnodes::Matrix2D;

    namespace {

        bool same(const BLRect& a, const BLRect& b) {
            return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
        }

    }

    bool ArtboardSession::refuse(const std::string& text) {
        message_ = text;
        return false;
    }

    bool ArtboardSession::beginItems(ItemTransformSession& session, const std::vector<NodeRef>& items, TransformMode mode) {
        if (items.empty()) {
            return true;
        }
        const bool begun = session.begin(items, mode);
        skipped_ += session.skipped();
        return begun || session.foundNothing() || refuse(session.message());
    }

    bool ArtboardSession::begin(const NodeRef& artboard, const std::vector<NodeRef>& artwork) {
        cancel();
        message_.clear();
        skipped_ = 0;
        try {
            document_.requireUnlocked();
            start_ = rect_ = document_.artboard(artboard).rect;
        } catch (const std::runtime_error& problem) {
            return refuse(problem.what());
        }
        artboard_ = artboard;
        std::vector<NodeRef> objects, shapes;
        for (const NodeRef& node : artwork) {
            const NodeRef item = document_.itemOf(node);
            if (item.valid()) {
                (document_.node(item).hasObjectTransform() ? objects : shapes).push_back(item);
            }
        }
        before_ = document_.snapshotGraph();
        if (!beginItems(objects_, objects, TransformMode::Object) || !beginItems(shapes_, shapes, TransformMode::Local)) {
            cancel();
            return false;
        }
        return true;
    }

    bool ArtboardSession::preview(const BLRect& rect) {
        if (!active()) {
            return refuse("no artboard edit has begun");
        }
        if (const std::string why = document_.refuseArtboardRect(artboard_, rect); !why.empty()) {
            return refuse(why);
        }
        const Matrix2D move = Matrix2D::translation(rect.x - start_.x, rect.y - start_.y);
        const Matrix2D last = Matrix2D::translation(rect_.x - start_.x, rect_.y - start_.y);
        if (objects_.active() && !objects_.preview(move)) {
            return refuse(objects_.message());
        }
        if (shapes_.active() && !shapes_.preview(move)) {
            if (objects_.active()) {
                objects_.preview(last);
            }
            return refuse(shapes_.message());
        }
        document_.writeArtboardRect(artboard_, rect);
        rect_ = rect;
        document_.graphChanged();
        return true;
    }

    bool ArtboardSession::commit(const std::string& description) {
        if (!active()) {
            return false;
        }
        if (same(rect_, start_)) {
            cancel();
            return false;
        }
        objects_.finish();
        shapes_.finish();
        const jitnodes::GraphSnapshot before = *before_;
        before_.reset();
        document_.commitGraphEdit(before, description);
        return true;
    }

    void ArtboardSession::cancel() {
        if (!active()) {
            return;
        }
        objects_.finish();
        shapes_.finish();
        document_.restoreGraph(*before_);
        before_.reset();
        rect_ = start_;
    }

}
