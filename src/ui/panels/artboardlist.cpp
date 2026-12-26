#include "curvy/ui/panels/artboardlist.h"

#include "curvy/base/units.h"
#include "curvy/base/utf8.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <exception>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 6.0f;
        constexpr float kGripWidth = 12.0f;
        constexpr float kSizeWidth = 110.0f;
        constexpr float kTitleHeight = 20.0f;
        constexpr float kSwitchHeight = 28.0f;
        constexpr float kToggleSize = 16.0f;
    }

    // ---- ArtboardRow ----

    ArtboardRow::ArtboardRow() {
        setVisible(true);
        grip_ = new SubView();
        grip_->setVisible(true);
        addChild(grip_);
        name_ = new Label();
        name_->setTextAlignment(TextAlignment::Left);
        addChild(name_);
        size_ = new Label();
        size_->setTextAlignment(TextAlignment::Right);
        size_->setTextRole("MutedText");
        addChild(size_);
        connect(onSizeChanged, [this](View&, const Size& size) {
            grip_->setBounds(Rect(kPad, 0.0f, kGripWidth, size.height));
            const float left = kPad + kGripWidth + kPad;
            const float sizeLeft = (std::max)(left + 20.0f, size.width - kPad - kSizeWidth);
            name_->setBounds(Rect(left, 0.0f, sizeLeft - left, size.height));
            size_->setBounds(Rect(sizeLeft, 0.0f, (std::max)(0.0f, size.width - kPad - sizeLeft), size.height));
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void ArtboardRow::show(const SketchDocument& document, const NodeRef& artboard, bool active) {
        artboard_ = artboard;
        active_ = active;
        const std::string label = objectLabel(document.node(artboard));
        setName("artboardRow_" + label);
        name_->setName("artboardName_" + label);
        size_->setName("artboardSize_" + label);
        grip_->setName("artboardGrip_" + label);
        name_->setText(label);
        name_->setTextRole("ControlText");
        const BLRect rect = document.artboard(artboard).rect;
        const LengthUnit unit = document.units().length;
        const double ppi = double(document.ppi());
        size_->setText(units::number(units::fromPoints(rect.w, unit, ppi)) + " \xC3\x97 " + units::number(units::fromPoints(rect.h, unit, ppi)) + " " +
                       units::name(unit));
        style().markDirty();
    }

    void ArtboardRow::setDrop(bool above, bool below) {
        if (above != dropAbove_ || below != dropBelow_) {
            dropAbove_ = above;
            dropBelow_ = below;
            style().markDirty();
        }
    }

    void ArtboardRow::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        ctx.save();
        if (active_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent, 40)));
            ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), client.height()));
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
            ctx.fill_rect(BLRect(client.left(), client.top(), 3.0, client.height()));
        }
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.border, 120)));
        ctx.fill_rect(BLRect(client.left(), client.top() + client.height() - 1.0, client.width(), 1.0));
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
        if (dropAbove_) {
            ctx.fill_rect(BLRect(client.left(), client.top(), client.width(), 2.0));
        }
        if (dropBelow_) {
            ctx.fill_rect(BLRect(client.left(), client.top() + client.height() - 2.0, client.width(), 2.0));
        }
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.textMuted, 150)));
        const Rect grip = grip_->bounds();
        for (int column = 0; column < 2; ++column) {
            for (int dot = 0; dot < 3; ++dot) {
                ctx.fill_circle(BLCircle(double(grip.left()) + 4.0 + 4.0 * column, double(grip.top()) + double(grip.height()) * 0.5 - 4.0 + 4.0 * dot, 1.0));
            }
        }
        ctx.restore();
    }

    // ---- ArtboardList ----

    ArtboardList::ArtboardList(SketchDocument& document) : document_(document) {
        setName("artboardList");
        setVisible(true);
        title_ = new Label();
        title_->setTextAlignment(TextAlignment::Left);
        title_->setTextRole("MutedText");
        title_->setText("Artboards");
        addChild(title_);
        rowsBox_ = new ScrollView();
        rowsBox_->setName("artboardRows");
        addChild(rowsBox_);
        moveArtwork_ = new Toggle();
        moveArtwork_->setName("artboardsMoveArtwork");
        addChild(moveArtwork_);
        moveArtworkLabel_ = new Label();
        moveArtworkLabel_->setTextAlignment(TextAlignment::Left);
        moveArtworkLabel_->setTextRole("ControlText");
        moveArtworkLabel_->setText("Artwork moves with its artboard");
        addChild(moveArtworkLabel_);
        connect(moveArtwork_->onCheckedChanged, [this](Toggle& toggle) {
            if (!updating_) {
                onMoveArtworkChanged(*this, toggle.isChecked());
            }
            return SyncReturn(SyncReturn::Handled);
        });

        renameField_ = new TextField();
        renameField_->setName("artboardRename");
        renameField_->setVisible(false);
        renameField_->setTextRole("ControlText");
        renameField_->caret().setColor(Theme::current().textColor());
        addChild(renameField_);
        connect(renameField_->onReturnPressed, [this](TextField&) {
            endRename(true);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(renameField_->onKeyDown, [this](View&, std::uint32_t, int, int, std::uint32_t vk) {
            if (vk == vkEscape) {
                endRename(false);
                return SyncReturn(SyncReturn::Handled);
            }
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(renameField_->onLostFocus, [this](View&) {
            renaming_.reset();
            renameField_->setVisible(false);
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onSizeChanged, [this](View&, const Size&) {
            layoutRows();
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
    }

    void ArtboardList::refresh() {
        const std::vector<NodeRef> boards = document_.artboards();
        if (renaming_ && std::find(boards.begin(), boards.end(), *renaming_) == boards.end()) {
            endRename(false);
        }
        while (rows_.size() > boards.size()) {
            rows_.back()->free();
            rows_.pop_back();
        }
        while (rows_.size() < boards.size()) {
            auto* row = new ArtboardRow();
            rowsBox_->addChild(row);
            rows_.push_back(row);
            wire(*row);
        }
        const NodeRef active = document_.activeArtboard();
        for (std::size_t i = 0; i < boards.size(); ++i) {
            rows_[i]->show(document_, boards[i], boards[i] == active);
        }
        layoutRows();
    }

    float ArtboardList::preferredHeight() const {
        return kTitleHeight + ArtboardRow::kHeight * float((std::min)(rows_.size(), kMostRows)) + kSwitchHeight;
    }

    ArtboardRow* ArtboardList::rowOf(const NodeRef& artboard) const {
        for (ArtboardRow* row : rows_) {
            if (row->artboard() == artboard) {
                return row;
            }
        }
        return nullptr;
    }

    void ArtboardList::layoutRows() {
        const float width = bounds().width();
        title_->setBounds(Rect(0.0f, 0.0f, width, kTitleHeight));
        const float shown = ArtboardRow::kHeight * float((std::min)(rows_.size(), kMostRows));
        rowsBox_->setBounds(Rect(0.0f, kTitleHeight, width, shown));
        const float room = rows_.size() > kMostRows ? width - 18.0f : width;   // the scroll bar's
        rowsBox_->setContentSize(Size((std::max)(0.0f, room), ArtboardRow::kHeight * float(rows_.size())));
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setBounds(Rect(0.0f, ArtboardRow::kHeight * float(i), (std::max)(0.0f, room), ArtboardRow::kHeight));
        }
        const float under = kTitleHeight + shown;
        moveArtwork_->setBounds(Rect(0.0f, under + (kSwitchHeight - kToggleSize) * 0.5f, kToggleSize, kToggleSize));
        moveArtworkLabel_->setBounds(Rect(kToggleSize + 6.0f, under, (std::max)(0.0f, width - kToggleSize - 6.0f), kSwitchHeight));
        if (renaming_) {
            if (ArtboardRow* row = rowOf(*renaming_)) {
                const Rect own = row->name().bounds();
                const Rect name = row->name().mapTo(*this, Rect(0.0f, 0.0f, own.width(), own.height()));
                renameField_->setBounds(Rect(name.left(), name.top() + 1.0f, name.width(), name.height() - 2.0f));
            }
        }
        style().markDirty();
    }

    void ArtboardList::wire(ArtboardRow& row) {
        ArtboardRow* target = &row;
        const auto press = [this, target](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0) {
                onChosen(*this, target->artboard());
            }
            return SyncReturn(SyncReturn::Handled);
        };
        connect(row.onMouseDown, press);
        connect(row.name().onMouseDown, press);
        connect(row.size().onMouseDown, press);
        connect(row.name().onMouseDblClick, [this, target](View&, const Point&, std::uint32_t, std::uint32_t) {
            beginRename(target->artboard());
            return SyncReturn(SyncReturn::Handled);
        });
        SubView& grip = row.grip();
        connect(grip.onMouseDown, [this, target](View&, const Point&, std::uint32_t buttons, std::uint32_t) {
            if ((buttons & mbmLeftButton) != 0) {
                dragging_ = target->artboard();
                showDrop(std::nullopt);
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip.onMouseMove, [this, &grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (dragging_) {
                showDrop(gapAt(grip, pt));
            }
            return SyncReturn(SyncReturn::Handled);
        });
        connect(grip.onMouseUp, [this, &grip](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            if (!dragging_) {
                return SyncReturn(SyncReturn::Handled);
            }
            const NodeRef artboard = *dragging_;
            const std::size_t gap = gapAt(grip, pt);
            dragging_.reset();
            showDrop(std::nullopt);
            const std::vector<NodeRef> order = document_.artboards();
            const auto from = std::find(order.begin(), order.end(), artboard);
            const std::size_t was = std::size_t(from - order.begin());
            if (from != order.end() && gap != was && gap != was + 1) {
                moveTo(artboard, gap > was ? gap - 1 : gap);
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    std::size_t ArtboardList::gapAt(View& from, const Point& pt) const {
        if (rows_.empty()) {
            return 0;
        }
        const float y = from.mapTo(*rows_.front(), pt).y;
        return std::size_t(std::clamp<long>(std::lround(y / ArtboardRow::kHeight), 0, long(rows_.size())));
    }

    void ArtboardList::showDrop(std::optional<std::size_t> index) {
        dropIndex_ = index;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setDrop(index && *index == i, index && *index == rows_.size() && i + 1 == rows_.size());
        }
    }

    bool ArtboardList::attempt(const std::function<void()>& edit) {
        try {
            edit();
        } catch (const std::exception& problem) {
            onMessage(*this, problem.what());
            return false;
        }
        return true;
    }

    bool ArtboardList::moveTo(const NodeRef& artboard, std::size_t index) {
        std::vector<NodeRef> order = document_.artboards();
        const auto at = std::find(order.begin(), order.end(), artboard);
        if (at == order.end()) {
            return false;
        }
        order.erase(at);
        order.insert(order.begin() + std::ptrdiff_t((std::min)(index, order.size())), artboard);
        return attempt([&] { document_.reorderArtboards(order); });
    }

    bool ArtboardList::beginRename(const NodeRef& artboard) {
        if (rowOf(artboard) == nullptr) {
            return false;
        }
        renaming_ = artboard;
        renameField_->setText(utf8ToUtf16(objectLabel(document_.node(artboard))));
        renameField_->setVisible(true);
        layoutRows();
        if (RootView* root = rootView()) {
            root->setFocusedSubView(renameField_);
        }
        renameField_->selectAll();
        return true;
    }

    bool ArtboardList::rename(const NodeRef& artboard, const std::string& name) {
        return attempt([&] {
            if (name != objectLabel(document_.node(artboard))) {
                document_.renameArtboard(artboard, name);
            }
        });
    }

    void ArtboardList::endRename(bool keep) {
        if (!renaming_) {
            return;
        }
        const NodeRef artboard = *renaming_;
        renaming_.reset();
        renameField_->setVisible(false);
        if (keep) {
            rename(artboard, utf16ToUtf8(renameField_->text()));
        }
        onRenameEnded(*this);
    }

    void ArtboardList::showMoveArtwork(bool on) {
        updating_ = true;
        moveArtwork_->setChecked(on);
        updating_ = false;
    }

}
