#include "curvy/ui/timeline/animlayerspanel.h"

#include "curvy/ui/workspace/theme.h"

#include <algorithm>

namespace curvy {

    using namespace newui;

    AnimLayersPanel::AnimLayersPanel(SketchDocument& document) : Panel("animLayers", "Anim Layers") {
        list_ = new AnimLayerList(document);
        list_->setName("animLayersPanelList");
        body().addChild(list_);
        connect(body().onSizeChanged, [this](View&, const Size&) {
            layoutList();
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    void AnimLayersPanel::refresh() {
        list_->refresh();
        setPreferredBodyHeight(list_->preferredHeight());
        layoutList();
    }

    void AnimLayersPanel::layoutList() {
        const Rect own = body().bounds();
        const float height = (std::max)(own.height(), list_->preferredHeight());
        list_->setBounds(Rect(0.0f, 0.0f, own.width(), height));
        body().setContentSize(Size(own.width(), height));
    }

    AnimLayersCard::AnimLayersCard(SketchDocument& document) {
        setName("animLayersCard");
        list_ = new AnimLayerList(document, "card");
        list_->setName("animLayersCardList");
        addChild(list_);
        setVisible(false);
    }

    void AnimLayersCard::open(const Point& bottomLeft) {
        bottomLeft_ = bottomLeft;
        open_ = true;
        setVisible(true);
        refresh();
    }

    void AnimLayersCard::close() {
        open_ = false;
        setVisible(false);
    }

    bool AnimLayersCard::contains(const Point& pt) const {
        return open_ && bounds().contains(pt);
    }

    void AnimLayersCard::refresh() {
        list_->refresh();
        const float height = list_->preferredHeight() + 2.0f;
        float x = bottomLeft_.x;
        float y = bottomLeft_.y - height;
        if (const View* host = parent()) {
            const Rect area = host->bounds();
            x = std::clamp(x, 0.0f, (std::max)(0.0f, area.width() - kWidth));
            y = (std::max)(0.0f, y);
        }
        setBounds(Rect(x, y, kWidth, height));
        list_->setBounds(Rect(1.0f, 1.0f, kWidth - 2.0f, height - 2.0f));
        style().markDirty();
    }

    void AnimLayersCard::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.bgSurface)));
        ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
        ctx.set_stroke_style(BLRgba32(Theme::argb(theme.border)));
        ctx.set_stroke_width(1.0);
        ctx.stroke_rect(BLRect(double(client.left()) + 0.5, double(client.top()) + 0.5, double(client.width()) - 1.0, double(client.height()) - 1.0));
    }

}
