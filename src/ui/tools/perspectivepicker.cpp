#include "curvy/ui/tools/perspectivepicker.h"

#include "curvy/document/perspectivegizmo.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/mouse_constants.h>

#include <algorithm>
#include <string>

namespace curvy {

    using namespace newui;

    namespace {
        template <typename T>
        T* find(View& root, const std::string& name) {
            return dynamic_cast<T*>(root.findView(name));
        }
    }

    PerspectiveThumb::PerspectiveThumb(int kind, int variant) : kind_(kind), variant_(variant) {
        setName("thumb_" + std::to_string(kind) + "_" + std::to_string(variant));
        setVisible(true);
        connect(onMouseEntered, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            redraw();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onMouseLeft, [this](View&, const Point&, std::uint32_t, std::uint32_t) {
            redraw();
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void PerspectiveThumb::paint(BLContext& ctx) {
        const double width = double(bounds().width()), height = double(bounds().height());
        const bool hot = isHighlighted();
        if (hot) {
            ctx.set_fill_style(BLRgba32(0xFFEAF1FFu));
            ctx.fill_rect(BLRect(0.0, 0.0, width, height));
        }
        if (image_.is_empty()) {
            // Rasterized once at twice the cell size and scaled down when drawn, so the lines stay crisp on a high-dpi screen.
            Bundle::instance().loadImage("perspective/setup_" + std::to_string(kind_) + "_" + std::to_string(variant_) + ".svg", image_, int(width) * 2, int(height) * 2);
        }
        if (!image_.is_empty()) {
            ctx.blit_image(BLRect(0.0, 0.0, width, height), image_);
        }
        if (hot) {
            ctx.set_stroke_width(2.0);
            ctx.set_stroke_style(BLRgba32(Theme::argb(Theme::current().accent)));
            ctx.stroke_rect(BLRect(1.0, 1.0, width - 2.0, height - 2.0));
        }
    }

    PerspectivePicker::PerspectivePicker() {
        setName("perspectivePicker");
        setVisible(false);   // shown by show()
        View* loaded = Bundle::instance().loadView("perspectivePicker");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            return;
        }
        content_->setName("perspectivePickerContent");   // the picker itself is perspectivePicker, which automation finds by name
        content_->setVisible(true);
        addChild(content_);
        const Size size = content_->bounds().size();
        content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        for (int kind = 1; kind <= 3; ++kind) {
            for (int variant = 1; variant <= PerspectiveGizmo::kVariants; ++variant) {
                auto* holder = find<SubView>(*content_, "pick_" + std::to_string(kind) + "_" + std::to_string(variant));
                if (holder == nullptr) {
                    continue;
                }
                auto* thumb = new PerspectiveThumb(kind, variant);
                thumb->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
                connect(thumb->onMouseDown, [this, kind, variant](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
                    if ((buttons & mbmLeftButton) == 0) {
                        return SyncReturn(SyncReturn::Ignored);
                    }
                    pick(kind, variant);
                    return SyncReturn(SyncReturn::Handled);
                });
                holder->addChild(thumb);
                cells_.push_back(thumb);
            }
        }
        if (auto* close = find<ToolbarButton>(*content_, "pickerClose")) {
            close->setIcon("icons/close.svg");
            close->setIconSize(14.0f);
            connect(close->onClick, [this](Control&) {
                this->close();
                onDismissed.syncCall(*this);
                return SyncReturn(SyncReturn::Handled);
            });
        }
    }

    void PerspectivePicker::show() {
        auto* host = dynamic_cast<SubView*>(parent());
        if (content_ == nullptr || host == nullptr) {
            return;
        }
        const Rect client = host->getClientBounds();
        const Size size = bounds().size();
        setBounds(Rect((std::max)(0.0f, (client.width() - size.width) * 0.5f), (std::max)(0.0f, (client.height() - size.height) * 0.5f), size.width, size.height));
        setVisible(true);
        content_->updateLayout();
        open_ = true;
        host->style().markDirty();
    }

    void PerspectivePicker::close() {
        if (open_) {
            setVisible(false);
            if (auto* host = dynamic_cast<SubView*>(parent())) {
                host->style().markDirty();
            }
        }
        open_ = false;
    }

    bool PerspectivePicker::contains(const Point& pt) const {
        if (!open_) {
            return false;
        }
        const Rect r = bounds();
        return pt.x >= r.left() && pt.x <= r.left() + r.width() && pt.y >= r.top() && pt.y <= r.top() + r.height();
    }

    View* PerspectivePicker::cell(int kind, int variant) const {
        for (PerspectiveThumb* thumb : cells_) {
            if (thumb->kind() == kind && thumb->variant() == variant) {
                return thumb;
            }
        }
        return nullptr;
    }

    void PerspectivePicker::pick(int kind, int variant) {
        close();
        onPicked.syncCall(*this, kind, variant);
    }

}
