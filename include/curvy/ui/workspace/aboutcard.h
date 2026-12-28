#pragma once

#include "curvy/services/systemstats.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/runloop.h>
#include <newui/subview.h>

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // The About card (docs/shell-plan.md S1, docs/mockups/aboutCard.html): the versions and the app's figures, opened by the top bar's logo.
    // A view: it loads aboutCard.newui as its own child, belongs to the view it is added to (the canvas) and starts hidden.
    // @reflect ignore=true
    class AboutCard : public newui::SubView {
    public:
        static constexpr std::size_t kRows = 10;   // as systemStatsRows gives them
        static constexpr std::chrono::milliseconds kRefresh{1000};

        AboutCard();

        // Shows the figures and opens the card with its top left at `at` (the parent's coordinates), kept inside the parent. While it is open
        // it asks for new figures (statsWanted) every kRefresh.
        void show(const SystemStats& stats, const newui::Point& at);
        // Shows other figures in the open card.
        void setStats(const SystemStats& stats);
        // Asks for the figures now and shows them: what the timer does.
        void refresh();
        void close();
        bool refreshing() const { return timer_ != newui::RunLoop::kInvalidTimerHandle; }
        // Whether aboutCard.newui loaded (without it the card is empty).
        bool loaded() const { return content_ != nullptr; }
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
        // The figures to show now: the caller fills them in (it starts as what the card shows).
        newui::Delegate<AboutCard, SystemStats&> statsWanted;

    protected:
        void beforeDestruction() override;

    private:
        void stopRefreshing();

        newui::RunLoop* loop_ = nullptr;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        newui::SubView* content_ = nullptr;
        std::vector<newui::Label*> values_;   // kRows, in systemStatsRows' order; null where the file has no such label
        SystemStats stats_;
    };

}
