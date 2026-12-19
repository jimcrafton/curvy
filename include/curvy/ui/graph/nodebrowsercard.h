#pragma once

#include "curvy/services/nodecatalogue.h"
#include "curvy/services/nodesearch.h"
#include "curvy/ui/graph/nodebrowserviews.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstdint>
#include <string>
#include <vector>

namespace curvy {

    // The node browser (GD-16, docs/add-nodes-plan.md; content in Resources/nodeBrowser.newui, from docs/mockups/nodeBrowserCard.html): a
    // search field, the Recent row, the category column, and the results in one of two views the toggle beside the search switches between:
    // a list with a detail pane (icon, description, ports, the type's metadata) or icon tiles with a strip under them. It offers every type
    // the catalogue does not hide, assets included.
    //
    // Keys while it is open (the search field keeps the keyboard): Up / Down move, Left / Right too in the tile view, Enter chooses, Tab and
    // Shift+Tab step through the categories, Ctrl+L switches the view, Esc closes. A press picks a result, a double click chooses it, and a
    // result dragged out of the card is dropped where it was let go.
    //
    // The card is a view: it loads its content as its own child and belongs to the view it is added to (the graph view), starting hidden.
    // @reflect ignore=true
    class NodeBrowserCard : public newui::SubView {
    public:
        using Mode = NodeResultsView::Mode;

        // Throws std::runtime_error when Resources/nodeBrowser.newui does not load.
        NodeBrowserCard();

        // Shows the card with `text` in the search field and `category` (an id; empty for All, favouritesCategoryId for the starred types)
        // picked, offering what `catalogue` and the jitnodes registry hold now; `recent` fills the Recent row and `favourites` are the starred
        // types. The search field takes the keyboard, its text selected, so that the character of the key that opened the card (a letter
        // typed in a ring) replaces it instead of doubling it.
        void open(const NodeCatalogue& catalogue, const std::vector<std::string>& recent, const std::vector<std::string>& favourites,
                  const std::string& text, const std::string& category);
        void close();
        bool isOpen() const { return open_; }
        // Gives the search field the keyboard.
        void focusSearch();
        // Moves the card (a point in the parent's coordinates), kept inside the parent.
        void moveTo(float x, float y);
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;

        void setMode(Mode mode);
        Mode mode() const { return results_->mode(); }
        void setSearch(const std::string& text);
        const std::string& search() const { return search_; }
        void pickCategory(const std::string& id);
        const std::string& category() const { return category_; }
        // One step through All, the categories and Other (Tab, Shift+Tab), wrapping round.
        void stepCategory(int delta);
        void move(int delta);
        // The types shown now, in order, and the picked one (empty for none).
        std::vector<std::string> shownTypes() const;
        std::string pickedType() const;
        // What the detail pane shows now.
        std::string detailText(const std::string& id) const;
        // Chooses the picked type (Enter): fires onChosen. False when nothing is shown.
        bool choose();
        // GD-17: the starred types, in the order they were starred. Starring or unstarring (the star button, a right press on a result,
        // Ctrl+B) fires onFavouritesChanged.
        const std::vector<std::string>& favourites() const { return favourites_; }
        bool isFavourite(const std::string& type) const;
        void toggleFavourite(const std::string& type);
        // A key the card uses; true when it took it.
        bool handleKey(std::uint32_t vk, std::uint32_t mask);

        NodeResultsView& results() { return *results_; }
        NodeCategoryList& categories() { return *categories_; }
        NodeRecentRow& recent() { return *recent_; }

        // A type was chosen (Enter, a double click, a Recent chip); the card stays open, the owner closes it.
        newui::Delegate<NodeBrowserCard, const std::string&> onChosen;
        // A result was dragged out of the card and let go at a point of the parent's coordinates.
        newui::Delegate<NodeBrowserCard, const std::string&, const newui::Point&> onDropped;
        // Esc or the close button.
        newui::Delegate<NodeBrowserCard> onDismissed;
        // The toggle or Ctrl+L switched the view; the owner keeps the choice.
        newui::Delegate<NodeBrowserCard, Mode> onModeChanged;
        // A type was starred or unstarred; the owner keeps the list.
        newui::Delegate<NodeBrowserCard, const std::vector<std::string>&> onFavouritesChanged;

    private:
        // Puts `child` into the placeholder view `name`, filling it as it changes size; false (and `child` freed) when there is none.
        bool fillHolder(const std::string& name, newui::SubView* child);
        void refresh(const std::string& keepType);
        void refreshCategories();
        void showPicked();
        void showModeButtons();
        void showFavouriteButtons(const std::string& type);
        std::string portsText(const std::string& type) const;
        void setLabel(newui::Label* label, const std::string& text);

        newui::SubView* content_ = nullptr;
        newui::TextField* searchField_ = nullptr;
        newui::ToolbarButton* listButton_ = nullptr;
        newui::ToolbarButton* tileButton_ = nullptr;
        newui::ToolbarButton* favouriteButton_ = nullptr;
        newui::ToolbarButton* stripFavouriteButton_ = nullptr;
        newui::Label* footMove_ = nullptr;
        newui::View* detail_ = nullptr;
        newui::View* strip_ = nullptr;
        NodeCategoryList* categories_ = nullptr;
        NodeResultsView* results_ = nullptr;
        NodeRecentRow* recent_ = nullptr;
        NodeIconView* detailIcon_ = nullptr;
        NodeIconView* stripIcon_ = nullptr;

        std::vector<NodeBrowserEntry> entries_;
        std::vector<NodeBrowserMatch> matches_;
        std::vector<std::string> categoryIcons_;   // per entry: its category's icon name
        std::vector<std::string> favourites_;
        std::string search_;
        std::string category_;
        bool open_ = false;
    };

}
