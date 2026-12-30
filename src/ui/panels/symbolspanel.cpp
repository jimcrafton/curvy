#include "curvy/ui/panels/symbolspanel.h"

#include "curvy/base/utf8.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/objectnode.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/bundle.h>
#include <newui/cursor.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr float kPad = 6.0f;
        constexpr float kNote = 36.0f;
        constexpr float kButtons = 32.0f;
        constexpr float kDragPixels = 4.0f;
        constexpr std::size_t kMostRows = 6;

        template <typename T>
        T* need(SubView& root, const char* name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error(std::string("the Symbols panel has no view named \"") + name + "\"");
            }
            return found;
        }

    }

    // ---- SymbolRow ----

    SymbolRow::SymbolRow(std::size_t index) {
        const std::string number = std::to_string(index);
        setName("symbolRow" + number);
        setVisible(true);
        name_ = new Label();
        name_->setName("symbolName" + number);
        name_->setTextAlignment(TextAlignment::Left);
        name_->setTextRole("ControlText");
        addChild(name_);
        count_ = new Label();
        count_->setName("symbolCount" + number);
        count_->setTextAlignment(TextAlignment::Left);
        count_->setTextRole("MutedText");
        addChild(count_);
        connect(onSizeChanged, [this](View&, const Size& size) {
            const float left = kPad + float(kPreview) + 2.0f * kPad;
            const float width = (std::max)(20.0f, size.width - left - kPad);
            name_->setBounds(Rect(left, 5.0f, width, 20.0f));
            count_->setBounds(Rect(left, 25.0f, width, 17.0f));
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void SymbolRow::show(SketchDocument& document, const NodeRef& symbol, std::size_t instances, bool selected) {
        symbol_ = symbol;
        selected_ = selected;
        name_->setText(objectLabel(document.node(symbol)));
        count_->setText(instances == 0 ? std::string("not used") : std::to_string(instances) + (instances == 1 ? " instance" : " instances"));
        style().markDirty();
        jitnodes::GeometryHandle geometry;
        try {
            geometry = document.network().cook(symbol.id);
        } catch (const std::exception&) {
            // The canvas says what is wrong with it; the preview stays empty.
        }
        if (geometry == drawn_ && !preview_.is_empty()) {
            return;
        }
        drawn_ = geometry;
        constexpr int kPixels = kPreview * 2;
        preview_.create(kPixels, kPixels, BL_FORMAT_PRGB32);
        BLContext ctx(preview_);
        ctx.clear_all();
        const std::optional<BLBox> box = geometry != nullptr ? ArtworkPainter::boundsOf(*geometry, geometry->shapes(), 0.0, 0.0, 1.0) : std::nullopt;
        if (box && box->x1 > box->x0 && box->y1 > box->y0) {
            const double scale = double(kPixels - 4) / (std::max)(box->x1 - box->x0, box->y1 - box->y0);
            const double x = kPixels * 0.5 - (box->x0 + box->x1) * 0.5 * scale, y = kPixels * 0.5 - (box->y0 + box->y1) * 0.5 * scale;
            const BLRect all(-x / scale, -y / scale, kPixels / scale, kPixels / scale);
            ArtworkPainter::paint(ctx, *geometry, all, x, y, scale, &document.network(), {});
        }
        ctx.end();
    }

    void SymbolRow::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        const Theme& theme = Theme::current();
        const double left = client.left(), top = client.top(), width = client.width(), height = client.height();
        ctx.save();
        if (selected_) {
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent, 40)));
            ctx.fill_rect(BLRect(left, top, width, height));
            ctx.set_fill_style(BLRgba32(Theme::argb(theme.accent)));
            ctx.fill_rect(BLRect(left, top, 2.0, height));
        }
        ctx.set_fill_style(BLRgba32(Theme::argb(theme.border, 120)));
        ctx.fill_rect(BLRect(left, top + height - 1.0, width, 1.0));
        const BLRect picture(left + kPad, top + (height - kPreview) * 0.5, kPreview, kPreview);
        ctx.set_fill_style(BLRgba32(0xFFFFFFFFu));   // paper, so dark artwork shows in the dark theme too
        ctx.fill_round_rect(BLRoundRect(picture.x, picture.y, picture.w, picture.h, 3.0));
        if (!preview_.is_empty()) {
            ctx.blit_image(picture, preview_);
        }
        ctx.restore();
    }

    // ---- SymbolsPanel ----

    SymbolsPanel::SymbolsPanel(SketchDocument& document, SelectionModel& selection)
        : Panel("symbols", "Symbols"), document_(document), selection_(selection) {
        View* loaded = Bundle::instance().loadView("symbolsPanel");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/symbolsPanel.newui did not load");
        }
        body().addChild(content_);
        content_->setName("symbolsContent");
        box_ = need<SubView>(*content_, "symbolsBox");
        note_ = need<Label>(*box_, "symbolsNote");
        rowsBox_ = need<ScrollView>(*box_, "symbolRows");
        buttons_ = need<SubView>(*box_, "symbolsButtons");
        make_ = need<Button>(*box_, "symbolsMake");
        edit_ = need<Button>(*box_, "symbolsEdit");
        delete_ = need<Button>(*box_, "symbolsDelete");
        content_->setLayout(nullptr);
        box_->setLayout(nullptr);
        note_->setTextRole("MutedText");
        connect(make_->onClick, [this](Control&) {
            onMakeRequested(*this);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(edit_->onClick, [this](Control&) {
            const NodeRef symbol = picked_;
            onEditRequested(*this, symbol);
            return SyncReturn(SyncReturn::Handled);
        });
        connect(delete_->onClick, [this](Control&) {
            const NodeRef symbol = picked_;
            onDeleteRequested(*this, symbol);
            return SyncReturn(SyncReturn::Handled);
        });

        renameField_ = new TextField();
        renameField_->setName("symbolRename");
        renameField_->setVisible(false);
        renameField_->setTextRole("ControlText");
        renameField_->caret().setColor(Theme::current().textColor());
        box_->addChild(renameField_);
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
            renaming_ = kNoNode;
            renameField_->setVisible(false);
            return SyncReturn(SyncReturn::Ignored);
        });

        const auto follow = [this] {
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        };
        connect(document_.onGraphChanged, [follow](GraphDocument&) { return follow(); });
        connect(selection_.onChanged, [this](Model&) {
            if (const NodeRef symbol = document_.hasNode(selection_.primary()) ? document_.definitionOf(selection_.primary()) : kNoNode;
                symbol.valid() && selection_.document() == &document_) {
                picked_ = symbol;
            }
            refresh();
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(onCollapsedChanged, [follow](Panel&) { return follow(); });
        connect(body().onSizeChanged, [this](View&, const Size&) {
            layoutParts();
            return SyncReturn(SyncReturn::Ignored);
        });
        refresh();
        layoutParts();
    }

    void SymbolsPanel::refresh() {
        if (collapsed() || document_.isLocked() || updating_) {
            return;
        }
        updating_ = true;
        shown_ = document_.symbols();
        const std::map<NodeRef, std::size_t> counts = shown_.empty() ? std::map<NodeRef, std::size_t>() : document_.instanceCounts();
        while (rows_.size() < shown_.size()) {
            auto* row = new SymbolRow(rows_.size());
            rowsBox_->addChild(row);
            rows_.push_back(row);
            wire(*row);
        }
        if (std::find(shown_.begin(), shown_.end(), picked_) == shown_.end()) {
            picked_ = shown_.empty() ? kNoNode : shown_.front();
        }
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->setVisible(i < shown_.size());
            if (i < shown_.size()) {
                const auto count = counts.find(shown_[i]);
                rows_[i]->show(document_, shown_[i], count == counts.end() ? 0 : count->second, shown_[i] == picked_);
            }
        }
        note_->setVisible(shown_.empty());
        edit_->setEnabled(picked_.valid());
        delete_->setEnabled(picked_.valid());
        if (renaming_.valid() && std::find(shown_.begin(), shown_.end(), renaming_) == shown_.end()) {
            endRename(false);
        }
        const float rows = shown_.empty() ? kNote : SymbolRow::kHeight * float((std::min)(shown_.size(), kMostRows));
        setPreferredBodyHeight(rows + kButtons);
        layoutParts();
        updating_ = false;
    }

    void SymbolsPanel::layoutParts() {
        const Rect own = body().bounds();
        const float width = own.width(), height = (std::max)(own.height(), kNote + kButtons);
        content_->setBounds(Rect(0.0f, 0.0f, width, height));
        box_->setBounds(Rect(0.0f, 0.0f, width, height));
        body().setContentSize(Size(width, height));
        const float room = height - kButtons;
        note_->setBounds(Rect(kPad, 0.0f, (std::max)(0.0f, width - 2.0f * kPad), kNote));
        rowsBox_->setVisible(!shown_.empty());
        rowsBox_->setBounds(Rect(0.0f, 0.0f, width, room));
        const float content = SymbolRow::kHeight * float(shown_.size());
        const float bar = content > room && rowsBox_->vBar() != nullptr ? rowsBox_->vBar()->bounds().width() : 0.0f;
        rowsBox_->setContentSize(Size(width - bar, content));
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            rows_[i]->setBounds(Rect(0.0f, SymbolRow::kHeight * float(i), width - bar, SymbolRow::kHeight));
            if (shown_[i] == renaming_) {
                const Rect name = rows_[i]->name().bounds();
                const Rect at = rows_[i]->name().mapTo(*box_, Rect(0.0f, 0.0f, name.width(), name.height()));
                renameField_->setBounds(Rect(at.left(), at.top() - 1.0f, at.width(), at.height() + 2.0f));
            }
        }
        buttons_->setBounds(Rect(0.0f, room, width, kButtons));
        buttons_->updateLayout();
        style().markDirty();
    }

    void SymbolsPanel::wire(SymbolRow& row) {
        SymbolRow* target = &row;
        for (SubView* part : {static_cast<SubView*>(&row), static_cast<SubView*>(&row.name()), static_cast<SubView*>(&row.count())}) {
            connect(part->onMouseDown, [this, target, part](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
                if ((buttons & mbmLeftButton) != 0) {
                    pressed_ = part->localToScreen(pt);
                    dragging_ = false;
                    pick(target->symbol());
                }
                return SyncReturn(SyncReturn::Handled);
            });
            connect(part->onMouseMove, [this, part](View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
                if (!pressed_) {
                    return SyncReturn(SyncReturn::Ignored);
                }
                if ((buttons & mbmLeftButton) == 0) {
                    pressed_.reset();
                    dragging_ = false;
                } else if (!dragging_) {
                    const Point at = part->localToScreen(pt);
                    dragging_ = std::hypot(at.x - pressed_->x, at.y - pressed_->y) >= kDragPixels;
                }
                part->cursor().setCursorKind(dragging_ ? CursorKind::Hand : CursorKind::Arrow);
                return SyncReturn(SyncReturn::Handled);
            });
            connect(part->onMouseUp, [this, target, part](View&, const Point& pt, std::uint32_t, std::uint32_t) {
                const bool dropped = pressed_ && dragging_;
                pressed_.reset();
                dragging_ = false;
                part->cursor().setCursorKind(CursorKind::Arrow);
                if (dropped) {
                    const NodeRef symbol = target->symbol();
                    onDropped(*this, symbol, part->localToScreen(pt));
                }
                return SyncReturn(SyncReturn::Handled);
            });
            const bool name = part == &row.name();
            connect(part->onMouseDblClick, [this, target, name](View&, const Point&, std::uint32_t, std::uint32_t) {
                const NodeRef symbol = target->symbol();
                pressed_.reset();
                if (name) {
                    beginRename(symbol);
                } else {
                    onEditRequested(*this, symbol);
                }
                return SyncReturn(SyncReturn::Handled);
            });
        }
    }

    void SymbolsPanel::pick(const NodeRef& symbol) {
        picked_ = symbol;
        refresh();
    }

    bool SymbolsPanel::beginRename(const NodeRef& symbol) {
        if (std::find(shown_.begin(), shown_.end(), symbol) == shown_.end()) {
            return false;
        }
        renaming_ = symbol;
        renameField_->setText(utf8ToUtf16(objectLabel(document_.node(symbol))));
        renameField_->setVisible(true);
        layoutParts();
        if (RootView* root = rootView()) {
            root->setFocusedSubView(renameField_);
        }
        renameField_->selectAll();
        return true;
    }

    bool SymbolsPanel::rename(const NodeRef& symbol, const std::string& name) {
        try {
            document_.renameSymbol(symbol, name);
        } catch (const std::exception& problem) {
            onMessage(*this, problem.what());
            return false;
        }
        return true;
    }

    void SymbolsPanel::endRename(bool keep) {
        const NodeRef symbol = renaming_;
        if (!symbol.valid()) {
            return;
        }
        renaming_ = kNoNode;
        renameField_->setVisible(false);
        if (keep) {
            rename(symbol, utf16ToUtf8(renameField_->text()));
        }
        onRenameEnded(*this);
    }

}
