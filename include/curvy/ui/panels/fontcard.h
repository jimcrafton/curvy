#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/geometry.h>
#include <newui/subview.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    enum class FontFilter { All, Document, Recent, Favourites, Serif, Sans, Mono, Script, Display };

    // The font card's chips, one per FontFilter, one of them picked.
    // @reflect ignore=true
    class FontFilterRow : public newui::SubView {
    public:
        static constexpr std::size_t kCount = 9;

        FontFilterRow();
        void pick(FontFilter filter);
        FontFilter picked() const { return picked_; }
        // The chip of a filter, in this view's coordinates.
        BLRect chipRect(FontFilter filter) const;

        newui::Delegate<FontFilterRow, FontFilter> onPicked;

        void paint(BLContext& ctx) override;

    private:
        std::vector<BLRect> chipRects() const;

        FontFilter picked_ = FontFilter::All;
    };

    // The font card's rows: a star, the family's name set in the family itself, and marks for a variable font and for one the document uses. The row
    // under the pointer is the lit one; it changes only when the pointer moves, so a list that scrolls under a resting pointer keeps it.
    // Made to be the content of a ScrollView: it draws only the rows in sight, and the scroll view has the bar, the wheel and the position.
    // @reflect ignore=true
    class FontList : public newui::SubView {
    public:
        struct Item {
            std::string family;
            bool favourite = false;
            bool inDocument = false;
        };
        static constexpr float rowHeight = 28.0f;

        FontList();
        // `lit`: the row to light and bring into sight; items.size() or more for none.
        void setItems(std::vector<Item> items, std::size_t lit);
        const std::vector<Item>& items() const { return items_; }
        std::size_t lit() const { return lit_; }
        // Lights a row and brings it into sight; fires onLit when it is another one.
        void light(std::size_t index);
        void setFavourite(const std::string& family, bool favourite);
        void setEmptyText(const std::string& text);
        // The row at a point of this view; items().size() for none.
        std::size_t rowAt(const newui::Point& pt) const;
        static bool onStar(const newui::Point& pt) { return pt.x < 28.0f; }

        newui::Delegate<FontList, std::size_t> onLit;
        newui::Delegate<FontList, std::size_t> onChosen;
        newui::Delegate<FontList, std::size_t> onStarred;

        void paint(BLContext& ctx) override;

    private:
        newui::SyncReturn handleMouseDown(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleMouseMove(newui::View& sender, const newui::Point& pt, std::uint32_t buttons, std::uint32_t keys);
        newui::SyncReturn handleQueryContentSize(newui::View& sender, newui::Size& size);
        newui::SyncReturn handleScrollOffset(newui::View& sender, const newui::Point& offset);
        void keepInSight(std::size_t index);
        void paintRow(BLContext& ctx, const Item& item, bool lit, double top, double width);

        std::vector<Item> items_;
        std::string emptyText_;
        std::size_t lit_ = 0;
        float scroll_ = 0.0f;
        newui::Point pointer_{-1.0f, -1.0f};
    };

    // The font card (docs/text-plan.md TX-14; Resources/fontCard.newui, from docs/mockups/fontCard.html): a search field, the filters and the
    // installed families, each drawn in itself. The lit row is what the text shows (onPreview); a click or Enter keeps it (onChosen).
    //
    // Keys while it is open (the search field keeps the keyboard): Up / Down and Page Up / Page Down move, Tab and Shift+Tab step through the filters,
    // Ctrl+B stars the lit family, Enter keeps it, Esc closes.
    //
    // It belongs to the view it is added to (the canvas), starts hidden and knows nothing of documents: FontsController does what it announces.
    // @reflect ignore=true
    class FontCard : public newui::SubView {
    public:
        // What the card offers.
        struct Offer {
            std::string title;
            std::string font;                    // the one the text has now
            std::vector<std::string> document;   // the fonts the document uses
            std::vector<std::string> recent;
            std::vector<std::string> favourites;
        };

        // Throws std::runtime_error when Resources/fontCard.newui does not load.
        FontCard();

        // Shows the card with its top left at `at` (the parent's coordinates), kept inside the parent, and gives its search field the keyboard.
        void open(Offer offer, const newui::Point& at);
        void close();
        bool isOpen() const { return isVisible(); }
        bool contains(const newui::Point& pt) const { return isVisible() && bounds().contains(pt); }
        // Whether the keyboard is in the card.
        bool hasKeyboard() const;
        // Gives it to the search field.
        void takeKeyboard();
        // Fires onDismissed.
        void dismiss();

        void setSearch(const std::string& text);
        void setFilter(FontFilter filter);
        FontFilter filter() const { return filters_->picked(); }
        void stepFilter(int delta);
        void move(int delta);
        // The family of the lit row; empty for none.
        std::string litFamily() const;
        std::vector<std::string> shownFamilies() const;
        void toggleFavourite(const std::string& family);
        // Fires onChosen with the lit family; false when there is none.
        bool choose();
        // A key the card uses; true when it took it.
        bool handleKey(std::uint32_t vk, std::uint32_t mask);

        std::string title() const { return title_->text(); }
        std::string countText() const { return count_->text(); }
        FontList& list() { return *list_; }
        newui::ScrollView& scrollView() { return *scroll_; }
        FontFilterRow& filters() { return *filters_; }
        newui::TextField& searchField() { return *searchField_; }

        // Another row is lit; empty when no row is.
        newui::Delegate<FontCard, const std::string&> onPreview;
        // The owner closes the card.
        newui::Delegate<FontCard, const std::string&> onChosen;
        // Esc, the close button or a press beside the card; it is still open.
        newui::Delegate<FontCard> onDismissed;
        newui::Delegate<FontCard, const std::vector<std::string>&> onFavouritesChanged;

    private:
        // Lists what the search and the filter leave. The lit family stays lit where it is listed, else the first that starts with the search.
        void refresh();
        bool passes(const std::string& family) const;

        newui::SubView* content_ = nullptr;
        newui::Label* title_ = nullptr;
        newui::Label* count_ = nullptr;
        newui::TextField* searchField_ = nullptr;
        FontFilterRow* filters_ = nullptr;
        newui::ScrollView* scroll_ = nullptr;
        FontList* list_ = nullptr;
        Offer offer_;
        std::string search_;
        std::string previewed_;
    };

}
