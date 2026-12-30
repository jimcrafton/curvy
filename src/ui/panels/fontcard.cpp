#include "curvy/ui/panels/fontcard.h"

#include "curvy/base/utf8.h"
#include "curvy/document/textlayout.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/font.h>
#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/rootview.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        constexpr const char* const kFilterNames[] = {"All", "Document", "Recent", "Favourites", "Serif", "Sans", "Mono", "Script", "Display"};
        static_assert(std::size(kFilterNames) == FontFilterRow::kCount);

        constexpr double kChipHeight = 20.0;
        constexpr double kChipGap = 5.0;
        constexpr double kChipPad = 8.0;
        constexpr double kEdge = 8.0;
        constexpr double kNameLeft = 30.0;
        constexpr float kSampleSize = 17.0f;
        constexpr int kPage = 8;

        BLRgba32 rgb(std::uint32_t value, std::uint32_t alpha = 255) { return BLRgba32(Theme::argb(value, alpha)); }

        double widthOf(const Font& font, const std::string& text) { return double(font.measureText(text).width); }

        void drawText(BLContext& ctx, const Font& font, const std::string& text, double x, double baseline, BLRgba32 color) {
            const BLFont* bl = font.blFont();
            if (bl != nullptr && bl->is_valid() && !text.empty()) {
                ctx.set_fill_style(color);
                fillText(ctx, pixelSnappedText(ctx, BLPoint(x, baseline)), *bl, text);
            }
        }

        void drawStar(BLContext& ctx, double cx, double cy, bool filled) {
            constexpr double kRadius = 6.0;
            BLPath star;
            for (int i = 0; i < 10; ++i) {
                const double angle = -1.5707963267948966 + double(i) * 0.6283185307179586;
                const double radius = (i % 2) == 0 ? kRadius : kRadius * 0.45;
                const BLPoint at(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius);
                if (i == 0) {
                    star.move_to(at);
                } else {
                    star.line_to(at);
                }
            }
            star.close();
            if (filled) {
                ctx.set_fill_style(rgb(Theme::current().highlight));
                ctx.fill_path(star);
            } else {
                ctx.set_stroke_style(rgb(Theme::current().textMuted, 150));
                ctx.set_stroke_width(1.0);
                ctx.stroke_path(star);
            }
        }

        std::string lowered(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        bool holds(const std::vector<std::string>& names, const std::string& name) {
            return std::find(names.begin(), names.end(), name) != names.end();
        }

        template <typename T>
        T* need(SubView& root, const std::string& name) {
            T* found = dynamic_cast<T*>(root.findView(name));
            if (found == nullptr) {
                throw std::runtime_error("the font card has no view named \"" + name + "\"");
            }
            return found;
        }

    }

    // ---- FontFilterRow ----

    FontFilterRow::FontFilterRow() {
        setName("fontCardFilterRow");
        setVisible(true);
        connect(onMouseDown, [this](View&, const Point& pt, std::uint32_t, std::uint32_t) {
            const std::vector<BLRect> chips = chipRects();
            for (std::size_t i = 0; i < chips.size(); ++i) {
                const BLRect& chip = chips[i];
                if (double(pt.x) >= chip.x && double(pt.x) < chip.x + chip.w && double(pt.y) >= chip.y && double(pt.y) < chip.y + chip.h) {
                    onPicked(*this, FontFilter(i));
                    break;
                }
            }
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void FontFilterRow::pick(FontFilter filter) {
        picked_ = filter;
        style().markDirty();
    }

    BLRect FontFilterRow::chipRect(FontFilter filter) const { return chipRects().at(std::size_t(filter)); }

    std::vector<BLRect> FontFilterRow::chipRects() const {
        const Font font = uiFont(*this, 11.0f);
        const double right = double(getClientBounds().width()) - kEdge;
        std::vector<BLRect> chips;
        double x = kEdge, y = 3.0;
        for (const char* name : kFilterNames) {
            const double width = std::ceil(widthOf(font, name)) + 2.0 * kChipPad;
            if (x > kEdge && x + width > right) {
                x = kEdge;
                y += kChipHeight + kChipGap;
            }
            chips.emplace_back(x, y, width, kChipHeight);
            x += width + kChipGap;
        }
        return chips;
    }

    void FontFilterRow::paint(BLContext& ctx) {
        const Theme& theme = Theme::current();
        const Font font = uiFont(*this, 11.0f);
        const std::vector<BLRect> chips = chipRects();
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const BLRect& chip = chips[i];
            const bool on = std::size_t(picked_) == i;
            ctx.set_fill_style(rgb(on ? theme.accent : theme.slot));
            ctx.fill_round_rect(BLRoundRect(chip.x, chip.y, chip.w, chip.h, kChipHeight / 2.0));
            drawText(ctx, font, kFilterNames[i], chip.x + kChipPad, chip.y + 14.0, rgb(on ? theme.onAccent : theme.textPrimary));
        }
    }

    // ---- FontList ----

    FontList::FontList() {
        setName("fontCardRows");
        setVisible(true);
        onMouseDown.add(this, &FontList::handleMouseDown);
        onMouseMove.add(this, &FontList::handleMouseMove);
        onQueryContentSize.add(this, &FontList::handleQueryContentSize);
        onScrollOffsetChanged.add(this, &FontList::handleScrollOffset);
    }

    void FontList::setItems(std::vector<Item> items, std::size_t lit) {
        items_ = std::move(items);
        lit_ = (std::min)(lit, items_.size());
        onContentSizeChanged(*this);
        keepInSight(0);
        keepInSight(lit_);
        style().markDirty();
    }

    void FontList::light(std::size_t index) {
        if (index < items_.size() && index != lit_) {
            lit_ = index;
            keepInSight(index);
            onLit(*this, index);
        }
    }

    void FontList::setFavourite(const std::string& family, bool favourite) {
        for (Item& item : items_) {
            if (item.family == family) {
                item.favourite = favourite;
            }
        }
        style().markDirty();
    }

    void FontList::setEmptyText(const std::string& text) { emptyText_ = text; }

    std::size_t FontList::rowAt(const Point& pt) const {
        const Rect client = getClientBounds();
        if (pt.x < 0.0f || pt.y < 0.0f || pt.x >= client.width() || pt.y >= client.height()) {
            return items_.size();
        }
        return (std::min)(std::size_t((pt.y + scroll_) / rowHeight), items_.size());
    }

    void FontList::keepInSight(std::size_t index) {
        if (index < items_.size()) {
            onRequestScrollIntoView(*this, Rect(0.0f, float(index) * rowHeight, getClientBounds().width(), rowHeight));
            style().markDirty();
        }
    }

    SyncReturn FontList::handleQueryContentSize(View&, Size& size) {
        size = Size(getClientBounds().width(), float(items_.size()) * rowHeight);
        return SyncReturn::Handled;
    }

    SyncReturn FontList::handleScrollOffset(View&, const Point& offset) {
        scroll_ = offset.y;
        style().markDirty();
        return SyncReturn::Handled;
    }

    SyncReturn FontList::handleMouseDown(View&, const Point& pt, std::uint32_t buttons, std::uint32_t) {
        const std::size_t row = rowAt(pt);
        if ((buttons & mbmLeftButton) != 0 && row < items_.size()) {
            if (onStar(pt)) {
                onStarred(*this, row);
            } else {
                light(row);
                onChosen(*this, row);
            }
        }
        return SyncReturn::Handled;
    }

    SyncReturn FontList::handleMouseMove(View&, const Point& pt, std::uint32_t, std::uint32_t) {
        if (pt.x != pointer_.x || pt.y != pointer_.y) {
            pointer_ = pt;
            light(rowAt(pt));
        }
        return SyncReturn::Handled;
    }

    void FontList::paintRow(BLContext& ctx, const Item& item, bool lit, double top, double width) {
        const Theme& theme = Theme::current();
        if (lit) {
            ctx.set_fill_style(rgb(theme.accent, 45));
            ctx.fill_rect(BLRect(0.0, top, width, rowHeight));
        }
        drawStar(ctx, 15.0, top + rowHeight * 0.5, item.favourite);
        const Font tiny = uiFont(*this, 10.0f);
        double right = width - kEdge;
        const auto mark = [&](const std::string& text, std::uint32_t color) {
            right -= widthOf(tiny, text);
            drawText(ctx, tiny, text, right, top + 18.0, rgb(color));
            right -= 8.0;
        };
        if (item.inDocument) {
            mark("in document", theme.accent);
        }
        if (textfonts::variable(item.family)) {
            mark("variable", theme.textMuted);
        }

        // A symbol font has no letters to write its name with.
        BLFont own;
        if (textfonts::kind(item.family) != textfonts::Kind::Symbol) {
            const BLFontFace face = textfonts::face(item.family);
            if (face.is_valid()) {
                own.create_from_face(face, kSampleSize);
            }
        }
        const Font plain = uiFont(*this, 14.0f);
        if (!own.is_valid()) {
            if (plain.blFont() == nullptr) {
                return;
            }
            own = *plain.blFont();
        }
        const double room = right - kNameLeft;
        ctx.save();
        ctx.clip_to_rect(BLRect(kNameLeft - 2.0, top, (std::max)(0.0, room + 2.0), rowHeight));
        ctx.set_fill_style(rgb(theme.textPrimary));
        // Fonts differ in how high they say they are: the capitals are centred, not the lines.
        const BLFontMetrics metrics = own.metrics();
        const double capital = metrics.cap_height > 0.0f ? double(metrics.cap_height) : double(own.size()) * 0.7;
        fillText(ctx, pixelSnappedText(ctx, BLPoint(kNameLeft, top + (double(rowHeight) + capital) * 0.5)), own, item.family);
        ctx.restore();
    }

    void FontList::paint(BLContext& ctx) {
        const Rect client = getClientBounds();
        if (items_.empty()) {
            drawText(ctx, uiFont(*this, 12.0f), emptyText_, 12.0, 24.0, rgb(Theme::current().textMuted));
            return;
        }
        ctx.save();
        ctx.clip_to_rect(BLRect(0.0, 0.0, client.width(), client.height()));
        const std::size_t first = std::size_t(scroll_ / rowHeight);
        for (std::size_t i = first; i < items_.size(); ++i) {
            const double top = double(i) * rowHeight - double(scroll_);
            if (top >= double(client.height())) {
                break;
            }
            paintRow(ctx, items_[i], i == lit_, top, client.width());
        }
        ctx.restore();
    }

    // ---- FontCard ----

    FontCard::FontCard() {
        setName("fontCard");
        View* loaded = Bundle::instance().loadView("fontCard");
        content_ = dynamic_cast<SubView*>(loaded);
        if (content_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("Resources/fontCard.newui did not load");
        }
        content_->setName("fontCardContent");   // the card itself is fontCard
        const Size size = content_->bounds().size();
        addChild(content_);
        setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        setVisible(false);
        title_ = need<Label>(*content_, "fontCardTitle");
        count_ = need<Label>(*content_, "fontCardCount");
        searchField_ = need<TextField>(*content_, "fontCardSearch");
        const auto fill = [this](const char* name, SubView* child) {
            SubView* holder = need<SubView>(*content_, name);
            holder->addChild(child);
            child->setBounds(Rect(0.0f, 0.0f, holder->bounds().width(), holder->bounds().height()));
            connect(holder->onSizeChanged, [child](View&, const Size& size) {
                child->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
                return SyncReturn(SyncReturn::Ignored);
            });
        };
        filters_ = new FontFilterRow();
        fill("fontCardFilters", filters_);
        scroll_ = new ScrollView();
        scroll_->setName("fontCardScroll");
        scroll_->setLineStep(FontList::rowHeight);
        scroll_->setClickTakesFocus(false);   // the search field keeps the keyboard
        fill("fontCardList", scroll_);
        list_ = new FontList();
        scroll_->addChild(list_);

        searchField_->caret().setColor(Theme::current().textColor());
        searchField_->setWantsTabKey(true);
        connect(searchField_->onKeyDown, [this](View&, std::uint32_t mask, int, int, std::uint32_t vk) {
            return SyncReturn(handleKey(vk, mask) ? SyncReturn::Handled : SyncReturn::Ignored);
        });
        connect(searchField_->onKeyUp, [this](View&, std::uint32_t, int, int, std::uint32_t) {
            setSearch(utf16ToUtf8(searchField_->text()));
            return SyncReturn(SyncReturn::Ignored);
        });
        connect(searchField_->onReturnPressed, [this](TextField&) {
            setSearch(utf16ToUtf8(searchField_->text()));
            choose();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(filters_->onPicked, [this](FontFilterRow&, FontFilter filter) {
            setFilter(filter);
            takeKeyboard();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list_->onLit, [this](FontList&, std::size_t) {
            previewed_ = litFamily();
            onPreview(*this, litFamily());
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list_->onChosen, [this](FontList&, std::size_t) {
            choose();
            return SyncReturn(SyncReturn::Handled);
        });
        connect(list_->onStarred, [this](FontList& list, std::size_t row) {
            const std::string family = list.items().at(row).family;
            toggleFavourite(family);
            takeKeyboard();
            return SyncReturn(SyncReturn::Handled);
        });
        auto* closeButton = need<ToolbarButton>(*content_, "fontCardClose");
        closeButton->setIcon("icons/close.svg");
        closeButton->setIconSize(14.0f);
        connect(closeButton->onClick, [this](Control&) {
            dismiss();
            return SyncReturn(SyncReturn::Handled);
        });
    }

    void FontCard::open(Offer offer, const Point& at) {
        offer_ = std::move(offer);
        title_->setText(offer_.title);
        search_.clear();
        searchField_->setText(std::u16string());
        previewed_ = offer_.font;
        filters_->pick(FontFilter::All);
        const Size size = bounds().size();
        Point place = at;
        if (View* host = parent()) {
            const Rect client = host->getClientBounds();
            place.x = std::clamp(place.x, 0.0f, (std::max)(0.0f, client.width() - size.width));
            place.y = std::clamp(place.y, 0.0f, (std::max)(0.0f, client.height() - size.height));
            host->style().markDirty();
        }
        setBounds(Rect(place.x, place.y, size.width, size.height));
        setVisible(true);
        content_->setBounds(Rect(0.0f, 0.0f, size.width, size.height));
        content_->updateLayout();
        refresh();
        takeKeyboard();
    }

    void FontCard::close() {
        if (isVisible()) {
            setVisible(false);
            if (View* host = parent()) {
                host->style().markDirty();
            }
        }
    }

    bool FontCard::hasKeyboard() const {
        const RootView* root = rootView();
        const View* holder = root != nullptr ? root->focusedSubView() : nullptr;
        while (holder != nullptr && holder != this) {
            holder = holder->parent();
        }
        return holder == this;
    }

    void FontCard::takeKeyboard() {
        if (RootView* root = rootView()) {
            root->setFocusedSubView(searchField_);
        }
    }

    void FontCard::dismiss() { onDismissed(*this); }

    bool FontCard::passes(const std::string& family) const {
        switch (filters_->picked()) {
            case FontFilter::All:
                return true;
            case FontFilter::Document:
                return holds(offer_.document, family);
            case FontFilter::Recent:
                return holds(offer_.recent, family);
            case FontFilter::Favourites:
                return holds(offer_.favourites, family);
            case FontFilter::Serif:
                return textfonts::kind(family) == textfonts::Kind::Serif;
            case FontFilter::Sans:
                return textfonts::kind(family) == textfonts::Kind::Sans;
            case FontFilter::Mono:
                return textfonts::kind(family) == textfonts::Kind::Mono;
            case FontFilter::Script:
                return textfonts::kind(family) == textfonts::Kind::Script;
            case FontFilter::Display:
                return textfonts::kind(family) == textfonts::Kind::Display;
        }
        return true;
    }

    void FontCard::refresh() {
        const std::string wanted = lowered(search_);
        const FontFilter filter = filters_->picked();
        const std::vector<std::string>& all = textfonts::families();
        std::vector<std::string> source = all;
        if (filter == FontFilter::Recent) {   // the newest first
            source.clear();
            std::copy_if(offer_.recent.begin(), offer_.recent.end(), std::back_inserter(source), [&all](const std::string& each) { return holds(all, each); });
        }
        std::vector<FontList::Item> items;
        std::size_t kept = std::string::npos, starting = std::string::npos;
        for (const std::string& family : source) {
            const std::size_t found = lowered(family).find(wanted);
            if (found == std::string::npos || !passes(family)) {
                continue;
            }
            if (family == previewed_) {
                kept = items.size();
            }
            if (found == 0 && starting == std::string::npos) {
                starting = items.size();
            }
            items.push_back({family, holds(offer_.favourites, family), holds(offer_.document, family)});
        }
        // Nothing asked for yet: a font that is not listed (a missing one) leaves every row unlit.
        const bool asked = !wanted.empty() || filter != FontFilter::All;
        const std::size_t none = items.size();
        const std::size_t lit = kept != std::string::npos ? kept : !asked ? none : starting != std::string::npos ? starting : 0;
        const std::string count = std::to_string(items.size()) + " of " + std::to_string(all.size()) + " fonts";
        list_->setEmptyText(filter == FontFilter::Favourites && wanted.empty() ? "No favourites yet: the star or Ctrl+B marks one"
                            : filter == FontFilter::Recent && wanted.empty()   ? "No font was picked yet"
                                                                               : "No font matches");
        list_->setItems(std::move(items), lit);
        count_->setText(count);
        const std::string now = litFamily();
        if (asked && now != previewed_) {
            previewed_ = now;
            onPreview(*this, now);
        }
    }

    void FontCard::setSearch(const std::string& text) {
        if (text == search_) {
            return;
        }
        search_ = text;
        if (utf16ToUtf8(searchField_->text()) != text) {
            searchField_->setText(utf8ToUtf16(text));
        }
        refresh();
    }

    void FontCard::setFilter(FontFilter filter) {
        filters_->pick(filter);
        refresh();
    }

    void FontCard::stepFilter(int delta) {
        const int count = int(FontFilterRow::kCount);
        setFilter(FontFilter(((int(filter()) + delta) % count + count) % count));
    }

    void FontCard::move(int delta) {
        const std::size_t count = list_->items().size();
        if (count == 0) {
            return;
        }
        const std::size_t lit = list_->lit();
        list_->light(lit >= count ? (delta > 0 ? 0 : count - 1) : std::size_t(std::clamp<long long>((long long)lit + delta, 0, (long long)count - 1)));
    }

    std::string FontCard::litFamily() const {
        return list_->lit() < list_->items().size() ? list_->items()[list_->lit()].family : std::string();
    }

    std::vector<std::string> FontCard::shownFamilies() const {
        std::vector<std::string> families;
        for (const FontList::Item& item : list_->items()) {
            families.push_back(item.family);
        }
        return families;
    }

    void FontCard::toggleFavourite(const std::string& family) {
        if (family.empty()) {
            return;
        }
        std::vector<std::string>& starred = offer_.favourites;
        const auto found = std::find(starred.begin(), starred.end(), family);
        if (found != starred.end()) {
            starred.erase(found);
        } else {
            starred.push_back(family);
        }
        list_->setFavourite(family, holds(starred, family));   // one taken out stays listed until the filter is picked again
        onFavouritesChanged(*this, starred);
    }

    bool FontCard::choose() {
        const std::string family = litFamily();
        if (family.empty()) {
            return false;
        }
        onChosen(*this, family);
        return true;
    }

    bool FontCard::handleKey(std::uint32_t vk, std::uint32_t mask) {
        const bool ctrl = (mask & kmCtrl) != 0;
        if (vk == vkEscape) {
            dismiss();
            return true;
        }
        if (vk == vkUpArrow || vk == vkDownArrow) {
            move(vk == vkDownArrow ? 1 : -1);
            return true;
        }
        if (vk == vkPgUp || vk == vkPgDown) {
            move(vk == vkPgDown ? kPage : -kPage);
            return true;
        }
        if (vk == vkTab) {
            stepFilter((mask & kmShift) != 0 ? -1 : 1);
            return true;
        }
        if (vk == vkLetterB && ctrl) {
            toggleFavourite(litFamily());
            return true;
        }
        return false;
    }

}
