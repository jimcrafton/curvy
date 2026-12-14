#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    class GraphCrumbs;

    // The top bar's Path and search middle (docs/shell-plan.md S8 stage 1, docs/mockups/pathAndSearch.html): where the editing is (document >
    // layer > group, or the graph's subnet path) as links that go up, and a search field that hands what is typed to the command palette.
    // A view: it loads pathAndSearch.newui as its own child and belongs to TopBarMiddle. What it shows is given to it.
    // @reflect ignore=true
    class PathAndSearch : public newui::SubView {
    public:
        PathAndSearch();

        // Whether pathAndSearch.newui loaded (without it the view is empty).
        bool loaded() const { return crumbs_ != nullptr; }
        // The levels from the outermost to the current one; each above the current is a link.
        void showPath(const std::vector<std::string>& names);
        // The palette's key, shown after the search field ("" hides it).
        void setKeyText(const std::string& text);
        // What the field does with typed text: empties itself and fires onSearch.
        void search(const std::string& text);

        // A level above the current one was clicked (0 is the outermost).
        newui::Delegate<PathAndSearch, std::size_t> onNavigate;
        // Text was typed into the search field (or Enter pressed in it, with "" when empty).
        newui::Delegate<PathAndSearch, const std::string&> onSearch;

        // For tests.
        GraphCrumbs* crumbs() { return crumbs_; }
        newui::TextField* searchField() { return search_; }
        newui::Label* keyLabel() { return key_; }

    private:
        GraphCrumbs* crumbs_ = nullptr;   // the content's, which this owns
        newui::TextField* search_ = nullptr;
        newui::Label* key_ = nullptr;
    };

}
