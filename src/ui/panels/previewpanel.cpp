#include "curvy/ui/panels/previewpanel.h"

#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        BLRgba32 colour(std::uint32_t rgb, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(rgb, alpha)); }

        template <typename T>
        T* find(View& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("PreviewPanel: previewPanel.newui has no ") + name);
            }
            return found;
        }
    }

    // ---- the view ----

    PreviewView::PreviewView(SketchDocument& document, const SelectionModel& selection) : document_(document), selection_(selection) {
        setName("previewPicture");
        setVisible(true);
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) == 0) {
                return SyncReturn(SyncReturn::Ignored);
            }
            pressed_ = true;
            panning_ = false;
            pressAt_ = pt;
            pressPanX_ = panX_;
            pressPanY_ = panY_;
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseMove, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (!pressed_ || zoom_ != Zoom::Actual) {
                return SyncReturn(SyncReturn::Ignored);
            }
            if (!panning_ && std::fabs(pt.x - pressAt_.x) < 3.0f && std::fabs(pt.y - pressAt_.y) < 3.0f) {
                return SyncReturn(SyncReturn::Handled);
            }
            panning_ = true;
            panX_ = pressPanX_ + double(pt.x - pressAt_.x);
            panY_ = pressPanY_ + double(pt.y - pressAt_.y);
            style().markDirty();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(onMouseUp, [this](View&, const Point& pt, std::uint32_t, std::uint32_t keys) {
            const bool click = pressed_ && !panning_;
            pressed_ = false;
            panning_ = false;
            if (!click) {
                return SyncReturn(SyncReturn::Ignored);
            }
            onShapePicked(*this, shapeKeyAt(pt).value_or(std::string()), (keys & kmShift) != 0);
            return SyncReturn(SyncReturn::Handled);
        });
    }

    Artboard PreviewView::shown() const {
        const NodeRef camera = document_.activeCamera();
        return camera.valid() ? document_.camera(camera).artboard : document_.artboard(document_.activeArtboard());
    }

    jitnodes::GeometryHandle PreviewView::seenArtwork() const {
        const NodeRef camera = document_.activeCamera();
        return camera.valid() ? cameras::parallax(document_.artwork(), document_.camera(camera)) : document_.artworkIn(shown().rect);
    }

    BLRect PreviewView::box() const {
        const double s = scale();
        const BLPoint o = origin();
        const BLRect page = shown().rect;
        const BLRect box(o.x + page.x * s, o.y + page.y * s, page.w * s, page.h * s);
        if (!document_.activeCamera().valid()) {
            return box;
        }
        return BLRect(std::round(box.x), std::round(box.y), (std::max)(1.0, std::round(box.w)), (std::max)(1.0, std::round(box.h)));
    }

    jitnodes::Matrix2D PreviewView::toView() const {
        const NodeRef camera = document_.activeCamera();
        if (camera.valid()) {
            const BLRect area = box();
            return cameras::view(document_.camera(camera), area.w, area.h).then(jitnodes::Matrix2D::translation(area.x, area.y));
        }
        const BLPoint o = origin();
        return jitnodes::Matrix2D::scaling(scale()).then(jitnodes::Matrix2D::translation(o.x, o.y));
    }

    double PreviewView::scale() const {
        if (zoom_ == Zoom::Actual) {
            return 1.0;
        }
        const Rect client = getClientBounds();
        const BLRect page = shown().rect;
        const double pageW = page.w, pageH = page.h;
        if (pageW <= 0.0 || pageH <= 0.0) {
            return 1.0;
        }
        const double fit = (std::min)((double(client.width()) - 2.0 * kMargin) / pageW, (double(client.height()) - 2.0 * kMargin) / pageH);
        return fit > 0.0 ? fit : 1e-3;
    }

    BLPoint PreviewView::origin() const {
        const Rect client = getClientBounds();
        if (zoom_ == Zoom::Actual) {
            return BLPoint(double(client.left()) + panX_, double(client.top()) + panY_);
        }
        const double s = scale();
        const BLRect page = shown().rect;
        return BLPoint(double(client.left()) + (double(client.width()) - page.w * s) * 0.5 - page.x * s,
                       double(client.top()) + (double(client.height()) - page.h * s) * 0.5 - page.y * s);
    }

    void PreviewView::setZoom(Zoom zoom) {
        zoom_ = zoom;
        if (zoom == Zoom::Actual) {
            const BLRect page = shown().rect;
            double cx = page.x + page.w * 0.5, cy = page.y + page.h * 0.5;
            const jitnodes::GeometryHandle artwork = selection_.empty() ? nullptr : seenArtwork();
            if (artwork != nullptr) {
                const ShapeGeometry shapes(*artwork);
                BLBox around(1e300, 1e300, -1e300, -1e300);
                for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
                    if (shape.key.empty() || !selection_.isShapeKeySelected(std::string(shape.key))) {
                        continue;
                    }
                    BLBox box;
                    if (shapes.outline(shape, 0.0, 0.0, 1.0).get_bounding_box(&box) == BL_SUCCESS) {
                        around.x0 = (std::min)(around.x0, box.x0);
                        around.y0 = (std::min)(around.y0, box.y0);
                        around.x1 = (std::max)(around.x1, box.x1);
                        around.y1 = (std::max)(around.y1, box.y1);
                    }
                }
                if (around.x0 <= around.x1) {
                    cx = (around.x0 + around.x1) * 0.5;
                    cy = (around.y0 + around.y1) * 0.5;
                    if (const NodeRef camera = document_.activeCamera(); camera.valid()) {
                        const auto [x, y] = cameras::view(document_.camera(camera), page.w, page.h).apply(cx, cy);
                        cx = page.x + x;
                        cy = page.y + y;
                    }
                }
            }
            const Rect client = getClientBounds();
            panX_ = double(client.width()) * 0.5 - cx;
            panY_ = double(client.height()) * 0.5 - cy;
        }
        style().markDirty();
    }

    std::optional<std::string> PreviewView::shapeKeyAt(const Point& at) const {
        const jitnodes::GeometryHandle artwork = seenArtwork();
        if (artwork == nullptr) {
            return std::nullopt;
        }
        const jitnodes::Matrix2D view = toView();
        const auto [x, y] = view.inverse().apply(double(at.x), double(at.y));
        const BLRect area = box();
        const bool inPicture = at.x >= area.x && at.y >= area.y && at.x <= area.x + area.w && at.y <= area.y + area.h;
        if (document_.activeCamera().valid() ? !inPicture : !document_.onPage(BLPoint(x, y))) {
            return std::nullopt;
        }
        const std::optional<ShapeHit> hit = ShapeGeometry(*artwork).hitAt(float(x), float(y), float(3.0 / view.scaleX()));
        if (!hit || hit->key.empty()) {
            return std::nullopt;
        }
        return hit->key;
    }

    void PreviewView::setPixels(RenderPixels pixels) {
        if (pixels_ != pixels) {
            pixels_ = pixels;
            style().markDirty();
        }
    }

    void PreviewView::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        ctx.clip_to_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        ctx.set_fill_style(colour(theme.bgCanvas));
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        const NodeRef camera = document_.activeCamera();
        const Artboard artboard = shown();
        const bool seeThrough = artboard.transparent() || (camera.valid() && document_.camera(camera).outside == CameraOutside::Transparent);
        if (document_.graphIsEmpty() || client.width() < 1.0f || client.height() < 1.0f) {
            ctx.restore();
            return;
        }
        const double s = scale();
        const BLPoint o = origin();
        const BLRect page = box();
        ctx.set_fill_style(BLRgba32(0x55000000u));
        ctx.fill_rect(BLRect(page.x + 2.0, page.y + 3.0, page.w, page.h));
        const jitnodes::NodeId id = document_.rendererNode();
        auto* renderer = id != jitnodes::invalidNodeId && document_.network().hasNode(id) ? dynamic_cast<RenderNode*>(&document_.network().node(id)) : nullptr;
        const jitnodes::GeometryHandle artwork = camera.valid() ? document_.artwork() : document_.artworkIn(artboard.rect);
        if (renderer == nullptr) {
            ctx.set_fill_style(artboard.transparent() ? BLRgba32(0xFFFFFFFFu) : artboard.background.toBLRgba32());
            ctx.fill_rect(page);
            picture_.reset();
        } else {
            if (seeThrough) {
                ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));   // the renderer leaves a transparent page transparent
                ctx.fill_rect(page);
            }
        }
        if (renderer != nullptr && camera.valid()) {
            const BLImage& picture = cameraPicture_.at(document_, camera, int(page.w), int(page.h), 0, true, pixels_);
            if (!picture.is_empty()) {
                ctx.blit_image(BLPoint(page.x, page.y), picture);
            }
        } else if (renderer != nullptr && ((!document_.imageEffects().empty() && document_.imageEffectsJoined()) || highlightBoostOf(document_.network(), id).on() ||
                                           pixels_ == RenderPixels::Float)) {
            const BLImage& picture = cameraPicture_.page(document_, s, pixels_);
            if (!picture.is_empty()) {
                ctx.blit_image(BLPoint(page.x, page.y), picture);
            }
        } else if (renderer != nullptr) {
            const Size size(client.width(), client.height());
            const BLPoint local(o.x - double(client.left()), o.y - double(client.top()));
            if (picture_.is_empty() || pictureGeometry_ != std::shared_ptr<const void>(artwork) || pictureScale_ != s || pictureOrigin_.x != local.x ||
                pictureOrigin_.y != local.y || pictureSize_.width != size.width || pictureSize_.height != size.height ||
                pictureRevision_ != renderer->revision() || pictureArtboard_ != artboard) {
                jitnodes::RenderView view;
                view.transform = jitnodes::Matrix2D::scaling(s).then(jitnodes::Matrix2D::translation(local.x, local.y));
                view.width = (std::max)(1, int(std::ceil(size.width)));
                view.height = (std::max)(1, int(std::ceil(size.height)));
                try {
                    picture_ = renderer->renderAt(artwork, view, &document_.network())->image();
                } catch (const std::exception&) {
                    picture_.reset();
                }
                pictureGeometry_ = artwork;
                pictureScale_ = s;
                pictureOrigin_ = local;
                pictureSize_ = size;
                pictureRevision_ = renderer->revision();
                pictureArtboard_ = artboard;
            }
            if (!picture_.is_empty()) {
                ctx.blit_image(BLPoint(client.left(), client.top()), picture_);
            }
        }
        if (artwork != nullptr && !selection_.empty()) {
            const jitnodes::GeometryHandle seen = seenArtwork();
            const ShapeGeometry shapes(*seen);
            const jitnodes::Matrix2D view = toView();
            const BLMatrix2D matrix(view.a, view.b, view.c, view.d, view.e, view.f);
            if (camera.valid()) {
                ctx.clip_to_rect(page);
            }
            ctx.set_stroke_style(colour(theme.accent));
            ctx.set_stroke_width(1.5);
            for (const jitnodes::ShapeRange& shape : seen->shapes()) {
                if (!shape.key.empty() && selection_.isShapeKeySelected(std::string(shape.key))) {
                    BLPath path = shapes.outline(shape, 0.0, 0.0, 1.0);
                    path.transform(matrix);
                    ctx.stroke_path(path);
                }
            }
        }
        ctx.restore();
    }

    // ---- the panel ----

    PreviewPanel::PreviewPanel(SketchDocument& document, SelectionModel& selection) : Panel("preview", "Preview"), document_(document), selection_(selection) {
        View* loaded = Bundle::instance().loadView("previewPanel");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("PreviewPanel: Resources/previewPanel.newui did not load");
        }
        body().addChild(content_);
        box_ = find<View>(*content_, "previewPanelBox");
        auto* host = find<SubView>(*content_, "previewView");
        frame_ = find<Label>(*content_, "previewFrame");
        frame_->setTextRole("MutedText");
        view_ = new PreviewView(document, selection);
        host->addChild(view_);
        view_->setBounds(Rect(0.0f, 0.0f, host->bounds().width(), host->bounds().height()));
        connect(host->onSizeChanged, [this](View&, const Size& size) {
            view_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
            return SyncReturn::Ignored;
        });
        connect(find<Button>(*content_, "previewFit")->onClick, [this](Control&) {
            view_->setZoom(PreviewView::Zoom::Fit);
            return SyncReturn::Handled;
        });
        connect(find<Button>(*content_, "preview100")->onClick, [this](Control&) {
            view_->setZoom(PreviewView::Zoom::Actual);
            return SyncReturn::Handled;
        });
        find<Button>(*content_, "previewOnion")->setEnabled(false);   // onion skin is not built yet (docs/animation-checklist.md)
        connect(view_->onShapePicked, [this](PreviewView&, const std::string& key, bool additive) {
            const NodeRef node = key.empty() ? NodeRef() : selection_.pickShapeKey(key);
            if (node.valid()) {
                selection_.selectNodes({node}, additive ? SelectionModel::Combine::Add : SelectionModel::Combine::Replace);
            } else if (!additive) {
                selection_.clear();
            }
            return SyncReturn::Handled;
        });
        connect(document.onTimeMoved, [this](GraphDocument&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(document.onGraphChanged, [this](GraphDocument&) {
            refresh();
            return SyncReturn::Ignored;
        });
        connect(selection.onChanged, [this](Model&) {
            view_->style().markDirty();
            return SyncReturn::Ignored;
        });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            const Rect area = body().bounds();
            const Rect all(0.0f, 0.0f, area.width(), area.height());
            content_->setBounds(all);
            box_->setBounds(all);
            body().setContentSize(Size(area.width(), area.height()));
            return SyncReturn::Ignored;
        });
        setPreferredBodyHeight(kDefaultBodyHeight);
        refresh();
    }

    void PreviewPanel::refresh() {
        const double fps = document_.network().fps();
        frame_->setText("frame " + std::to_string(long(std::lround(document_.time() * (fps > 0.0 ? fps : 24.0)))));
        view_->style().markDirty();
    }

}
