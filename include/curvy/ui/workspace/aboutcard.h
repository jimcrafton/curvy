#pragma once

#include "curvy/services/systemstats.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // The About card (docs/shell-plan.md S1, docs/mockups/aboutCard.html): the versions and the app's figures, opened by the top bar's logo.
    // A view: it loads aboutCard.newui as its own child, belongs to the view it is added to (the canvas) and starts hidden.
    // @reflect ignore=true
    class AboutCard : public newui::SubView {
    public:
        static constexpr std::size_t kRows = 9;   // as systemStatsRows gives them

        AboutCard();

        // Shows the figures and opens the card with its top left at `at` (the parent's coordinates), kept inside the parent.
        void show(const SystemStats& stats, const newui::Point& at);
        // Shows other figures in the open card.
        void setStats(const SystemStats& stats);
        void close();
        bool isOpen() const { return isVisible(); }
        // Whether a point of the parent's coordinates lies on the open card.
        bool contains(const newui::Point& pt) const;

        // What row `row` shows now ("" past the last).
        std::string valueText(std::size_t row) const;
        const SystemStats& stats() const { return stats_; }
        // The figures as text on the clipboard (the card's Copy button).
        void copyToClipboard() const;

        // The card's x was pressed: the host puts focus back on the canvas.
        newui::Delegate<AboutCard> onDismissed;

    private:
        newui::SubView* content_ = nullptr;
        std::vector<newui::Label*> values_;   // kRows, in systemStatsRows' order; null where the file has no such label
        SystemStats stats_;
    };

}
