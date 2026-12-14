#pragma once

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <string>
#include <vector>

namespace curvy {

    // The breadcrumb of the graph view: "root > Layer1 > Group1". Every level above the current one is a hot link (hand cursor, amber on hover);
    // the current level is the plain label graphView.newui puts last in the row. Labels are pooled, never destroyed, so show() is cheap.
    //
    // The crumbs are the row itself: a view that takes the place of the row graphView.newui lays out (named graphCrumbs, holding the current
    // label graphCrumb), keeping its size, layout and label, and belongs to that row's parent.
    // @reflect ignore=true
    class GraphCrumbs : public newui::SubView {
    public:
        GraphCrumbs();

        // Stands in for `placeholder` (the loaded row) with curvy::takePlaceOf (placeholder.h), taking its name, its `currentLabel` label becoming
        // the current level's (the top bar's path uses its own names). Returns false, changing nothing, when the placeholder has no parent or no
        // such label of its own.
        bool takePlaceOf(newui::SubView& placeholder, const std::string& currentLabel = "graphCrumb");

        // names: the levels from the root to the current one (GraphView::levelNames()).
        void show(const std::vector<std::string>& names);

        // A link was clicked: the level index (0 is the root).
        newui::Delegate<GraphCrumbs, std::size_t> onNavigate;

        // For tests: the link labels in use, root first, and the current level's label.
        std::size_t linkCount() const { return used_; }
        newui::Label* link(std::size_t level) const { return level < used_ ? segments_[level].name : nullptr; }
        newui::Label* current() const { return current_; }

    private:
        struct Segment {
            newui::Label* name = nullptr;
            newui::Label* separator = nullptr;
        };

        void addSegment();
        void fit(newui::Label& label, const std::string& text) const;

        newui::Label* current_ = nullptr;
        std::vector<Segment> segments_;
        std::size_t used_ = 0;
    };

}
