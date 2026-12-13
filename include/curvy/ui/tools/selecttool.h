#pragma once

#include "curvy/ui/tools/marquee.h"
#include "curvy/document/noderef.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/ui/tools/selectscrub.h"
#include "curvy/ui/tools/tool.h"

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The shape under a canvas point, leaving out what is dimmed (outside the group being edited).
    std::optional<ShapeHit> pickableShapeAt(const ToolContext& context, const newui::Point& pt);
    // Selects the shape (the node that made it) under a canvas point, or clears the selection on empty canvas; `additive` adds instead.
    // True when the press did something.
    bool selectShapeAt(const ToolContext& context, const newui::Point& pt, bool additive);

    // The default tool: a click selects what is under the pointer at the current level (a whole group, or a shape that is in no group; see
    // SelectionModel::pickShapeKey), a double-click on a group enters it (Illustrator's isolation: the rest is dimmed and not pickable),
    // Escape or a double-click on empty canvas leaves it, and a drag on empty canvas is a marquee. Settings::selectRegion, selectTwoButton and selectContainment are its options. Primary button
    // = takes what the region fully contains, secondary = what it touches (selectTwoButton; off: both use selectContainment). Shift/Ctrl add,
    // Alt subtracts. The polygon takes one press per corner and closes with Enter or a press on its first corner; Escape cancels a region.
    // Also here, because they are selection commands of this tool: Ctrl+A / Tab cycling (selectAll, cycle), Shift+M cycles the region, Escape clears.
    // Resting the pointer on a shape's outline or fill shows its scrub chip (SelectScrub, Settings::scrubKeys and scrubHints).
    // @reflect ignore=true
    class SelectTool : public Tool {
    public:
        explicit SelectTool(ToolContext context) : context_(std::move(context)), scrub_(context_) {}

        std::string id() const override { return "select"; }
        std::string title() const override { return "Select"; }

        void cancel() override;
        bool busy() const override { return marquee_.active() || scrub_.scrubbing(); }
        bool inputDown(const ToolEvent& event) override;
        // On a group enters it; on empty canvas inside a group leaves it; anything else is not used (an ordinary press follows).
        bool inputDoubleClick(const ToolEvent& event) override;
        void inputMove(const ToolEvent& event) override;
        void inputUp(const ToolEvent& event) override;
        bool keyDown(const ToolKeyEvent& event) override;
        bool keyUp(const ToolKeyEvent& event) override;
        // The scrub chip's keys while it shows (SelectScrub).
        bool claimsKey(const ToolKeyEvent& event) const override { return scrub_.claims(event); }
        void paintOverlay(BLContext& ctx) const override;
        std::vector<ToolOption> options() override;
        std::string optionsNote() const override { return "Applies to the next selection"; }

        const Marquee& marquee() const { return marquee_; }
        SelectScrub& scrub() { return scrub_; }
        // The keys of the shapes the marquee would take now (what the canvas outlines while the region is being drawn).
        const std::vector<std::string>& marqueeHits() const { return marqueeHits_; }
        // selectShapeAt with this tool's context.
        bool selectAt(const newui::Point& pt, bool additive) { return selectShapeAt(context_, pt, additive); }
        // Cycles the region shape (Rectangle, Ellipse, Freehand, Polygon) and says which.
        void cycleRegion();
        // Every shape of the document (its nodes) replaces the selection.
        void selectAll();
        // The next / previous shape in drawing order replaces the selection (wrapping round). False when no shape is selected.
        bool cycle(int step);

    private:
        std::optional<ShapeHit> hitAt(const newui::Point& pt) const { return pickableShapeAt(context_, pt); }
        std::vector<NodeRef> picked(const std::vector<std::string>& keys) const;
        bool marqueeMayStart(const newui::Point& pt) const;
        void beginMarquee(const newui::Point& pt, bool secondary, std::uint32_t keys);
        void updateMarqueeHits();
        void finishMarquee();

        ToolContext context_;
        Marquee marquee_;
        std::vector<std::string> marqueeHits_;
        SelectScrub scrub_;
    };

}
