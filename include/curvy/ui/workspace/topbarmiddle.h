#pragma once

#include "curvy/services/settings.h"

#include <newui/subview.h>

namespace curvy {

    class PathAndSearch;
    class RecentDocumentsView;

    // The middle of the top bar (docs/shell-plan.md S8): shows one of its middles, Path and search or the recent documents, as
    // Settings::topBarMiddle says. A view: it takes the place of the topBarMiddle placeholder of workspace.newui, so the top bar
    // owns it, and it owns the middles. TopBarMiddleController tells it which one to show.
    // @reflect ignore=true
    class TopBarMiddle : public newui::SubView {
    public:
        TopBarMiddle();

        // Stands in for the loaded placeholder (curvy::takePlaceOf); false, changing nothing, when it has no parent.
        bool takePlaceOf(newui::SubView& placeholder);
        void setMode(Settings::MiddleMode mode);
        Settings::MiddleMode mode() const { return mode_; }

        PathAndSearch& pathAndSearch() { return *pathAndSearch_; }
        RecentDocumentsView& recentDocuments() { return *recent_; }

    private:
        Settings::MiddleMode mode_ = Settings::MiddleMode::RecentDocuments;
        PathAndSearch* pathAndSearch_ = nullptr;   // owned by this
        RecentDocumentsView* recent_ = nullptr;    // owned by this
    };

}
