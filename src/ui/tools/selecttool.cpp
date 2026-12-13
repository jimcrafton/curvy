#include "curvy/ui/tools/selecttool.h"

#include "curvy/ui/canvas/canvasview.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/services/settings.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/keyboard_constants.h>

#include <algorithm>

namespace curvy {

    using namespace newui;

    namespace {
        BLRgba32 rgb(std::uint32_t value) { return BLRgba32(Theme::argb(value)); }
    }

    std::optional<ShapeHit> pickableShapeAt(const ToolContext& context, const Point& pt) {
        std::optional<ShapeHit> hit = context.canvas.shapeAt(pt);
        if (hit.has_value() && context.selection.isShapeKeyDimmed(hit->key)) {
            return std::nullopt;
        }
        return hit;
    }

    bool selectShapeAt(const ToolContext& context, const Point& pt, bool additive) {
        SelectionModel& selection = context.selection;
        const std::optional<ShapeHit> hit = pickableShapeAt(context, pt);
        if (!hit.has_value() || hit->key.empty()) {   // an anonymous shape has no node to name
            if (additive || selection.empty()) {
                return false;
            }
            selection.clear();
            return true;
        }
        const NodeRef pick = selection.pickShapeKey(hit->key);
        bool changed = false;
        if (additive) {
            changed = pick.valid() && (selection.contains(pick) ? selection.setPrimary(pick) : selection.add(pick));
        } else {
            changed = selection.set(pick);
        }
        if (changed && selection.primary().valid()) {
            context.showSelection();
            context.say(context.document.node(selection.primary()).name());
        }
        return true;
    }

    void SelectTool::cancel() {
        scrub_.cancel();
        marquee_.cancel();
        marqueeHits_.clear();
        context_.canvas.style().markDirty();
    }

    bool SelectTool::marqueeMayStart(const Point& pt) const {
        if (!context_.documentOpen() || context_.graphShown() || context_.menuOpen()) {
            return false;
        }
        return marquee_.polygonOpen() || !hitAt(pt).has_value();
    }

    std::vector<NodeRef> SelectTool::picked(const std::vector<std::string>& keys) const {
        std::vector<NodeRef> nodes;
        nodes.reserve(keys.size());
        for (const std::string& key : keys) {
            nodes.push_back(context_.selection.pickShapeKey(key));
        }
        return nodes;
    }

    bool SelectTool::inputDoubleClick(const ToolEvent& event) {
        if (context_.menuOpen() || (event.keys & (kmShift | kmCtrl | kmAlt)) != 0 || marquee_.polygonOpen()) {
            return false;
        }
        SelectionModel& selection = context_.selection;
        const Point& pt = event.view;
        const std::optional<ShapeHit> hit = hitAt(pt);
        if (hit.has_value() && !hit->key.empty()) {
            if (!selection.enterGroupAt(hit->key)) {
                return false;
            }
            context_.say("Editing " + context_.document.node(selection.isolation()).name() + ", Esc leaves it");
            context_.showSelection();
            return true;
        }
        if (!selection.exitGroup()) {
            return false;
        }
        context_.say("Left the group");
        return true;
    }

    bool SelectTool::inputDown(const ToolEvent& event) {
        if (scrub_.scrubbing()) {
            return true;   // the held key owns the pointer until it is let go
        }
        scrub_.hide();
        const Point& pt = event.view;
        if (event.secondary) {
            if (context_.settings.selectTwoButton && marqueeMayStart(pt)) {
                beginMarquee(pt, true, event.keys);   // a click without a drag still opens the ring, on release
                return true;
            }
            return false;
        }
        if (marquee_.polygonOpen()) {
            beginMarquee(pt, false, event.keys);
            return true;
        }
        const bool mayStart = marqueeMayStart(pt);
        const bool subtract = (event.keys & kmAlt) != 0;
        const bool used = selectAt(pt, (event.keys & (kmShift | kmCtrl)) != 0 || (subtract && mayStart));
        if (mayStart) {
            beginMarquee(pt, false, event.keys);
        }
        return used;
    }

    void SelectTool::inputMove(const ToolEvent& event) {
        if (scrub_.scrubbing()) {
            scrub_.move(event.view, event.keys);
            return;
        }
        if (!marquee_.active()) {
            if (event.buttons == 0) {
                scrub_.hover(event.view);
            } else {
                scrub_.hide();
            }
            return;
        }
        marquee_.moveTo(event.view);
        if (marquee_.moved() || marquee_.polygonOpen()) {
            updateMarqueeHits();
        }
        context_.canvas.style().markDirty();
    }

    void SelectTool::inputUp(const ToolEvent&) {
        if (!marquee_.active() || marquee_.polygonOpen()) {
            return;
        }
        if (marquee_.moved()) {
            finishMarquee();
            return;
        }
        const bool ring = marquee_.ringOnClick();
        cancel();
        if (ring) {
            context_.openRing();
        }
    }

    bool SelectTool::keyUp(const ToolKeyEvent& event) {
        return scrub_.keyUp(event);
    }

    bool SelectTool::keyDown(const ToolKeyEvent& event) {
        if (scrub_.keyDown(event)) {
            return true;
        }
        const bool shift = (event.mask & kmShift) != 0;
        if (marquee_.active()) {
            if (event.vk == vkEscape) {
                cancel();
                context_.say("Selection cancelled");
                return true;
            }
            if (event.vk == vkReturn && marquee_.canClose()) {
                finishMarquee();
                return true;
            }
        }
        if (event.vk == vkEscape && !shift && !context_.graphShown() && context_.selection.exitGroup()) {
            context_.say("Left the group");
            return true;
        }
        if (event.vk == vkEscape && !shift && !context_.graphShown() && !context_.selection.empty()) {
            context_.selection.clear();
            context_.say("Selection cleared");
            return true;
        }
        if (event.vk == vkLetterM && shift && !marquee_.active() && context_.documentOpen()) {
            cycleRegion();
            return true;
        }
        return false;
    }

    void SelectTool::beginMarquee(const Point& pt, bool secondary, std::uint32_t keys) {
        if (marquee_.polygonOpen()) {
            if (marquee_.addCorner(pt)) {
                finishMarquee();
            } else {
                updateMarqueeHits();
                context_.canvas.style().markDirty();
            }
            return;
        }
        const Settings& settings = context_.settings;
        RegionMode mode = settings.selectContainment == Settings::SelectContainment::Touches ? RegionMode::Touches : RegionMode::Inside;
        if (settings.selectTwoButton) {
            mode = secondary ? RegionMode::Touches : RegionMode::Inside;
        }
        SelectionModel::Combine how = SelectionModel::Combine::Replace;
        if ((keys & kmAlt) != 0) {
            how = SelectionModel::Combine::Subtract;
        } else if ((keys & (kmShift | kmCtrl)) != 0) {
            how = SelectionModel::Combine::Add;
        }
        marquee_.begin(settings.selectRegion, pt, mode, how, secondary);
        marqueeHits_.clear();
    }

    void SelectTool::updateMarqueeHits() {
        marqueeHits_.clear();
        const jitnodes::GeometryHandle artwork = context_.document.artwork();
        const std::vector<Point> outline = marquee_.outline();
        if (artwork == nullptr || outline.size() < 3) {
            return;
        }
        std::vector<BLPoint> region;
        region.reserve(outline.size());
        for (const Point& p : outline) {
            region.push_back(context_.canvas.toDocument(p));
        }
        marqueeHits_ = ShapeGeometry(*artwork).keysInRegion(region, marquee_.mode());
        marqueeHits_.erase(std::remove_if(marqueeHits_.begin(), marqueeHits_.end(),
                                          [this](const std::string& key) { return context_.selection.isShapeKeyDimmed(key); }),
                           marqueeHits_.end());
    }

    void SelectTool::finishMarquee() {
        if (!marquee_.active()) {
            return;
        }
        if (context_.document.artwork() == nullptr && !context_.document.childrenOf().empty()) {
            // The artwork did not cook (artwork() answers null for an error): that is not "the marquee took nothing", so the selection stays.
            cancel();
            context_.say("The artwork could not be read, so the selection was not changed");
            return;
        }
        updateMarqueeHits();
        const std::size_t count = marqueeHits_.size();
        context_.selection.selectNodes(picked(marqueeHits_), marquee_.how());
        cancel();
        context_.say(std::to_string(count) + (count == 1 ? " shape" : " shapes"));
    }

    void SelectTool::cycleRegion() {
        static constexpr const char* names[] = {"Rectangle", "Ellipse", "Freehand", "Polygon"};
        Settings& settings = context_.settings;
        settings.selectRegion = Settings::SelectRegion((int(settings.selectRegion) + 1) % 4);
        context_.say(std::string("Select region: ") + names[int(settings.selectRegion)]);
        context_.saveSettings();
    }

    void SelectTool::selectAll() {
        const jitnodes::GeometryHandle artwork = context_.documentOpen() ? context_.document.artwork() : nullptr;
        std::vector<std::string> keys;
        if (artwork != nullptr) {
            for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
                if (!shape.key.empty()) {
                    keys.push_back(std::string(shape.key));
                }
            }
        }
        keys.erase(std::remove_if(keys.begin(), keys.end(), [this](const std::string& key) { return context_.selection.isShapeKeyDimmed(key); }), keys.end());
        context_.selection.selectNodes(picked(keys), SelectionModel::Combine::Replace);
        context_.say(std::to_string(keys.size()) + (keys.size() == 1 ? " shape" : " shapes"));
    }

    bool SelectTool::cycle(int step) {
        SelectionModel& selection = context_.selection;
        const jitnodes::GeometryHandle artwork = context_.documentOpen() && !selection.empty() ? context_.document.artwork() : nullptr;
        if (artwork == nullptr) {
            return false;
        }
        std::vector<std::string> keys;
        std::size_t first = 0, last = 0;
        bool found = false;
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            if (shape.key.empty() || selection.isShapeKeyDimmed(std::string(shape.key))) {
                continue;
            }
            keys.push_back(std::string(shape.key));
            if (selection.isShapeKeySelected(keys.back())) {
                if (!found) {
                    first = keys.size() - 1;
                }
                last = keys.size() - 1;
                found = true;
            }
        }
        if (keys.empty() || !found) {
            return false;   // what is selected is not a shape (a node of the graph): Tab keeps its other job
        }
        const std::size_t count = keys.size();
        const std::size_t next = step > 0 ? (last + 1) % count : (first + count - 1) % count;
        selection.set(selection.pickShapeKey(keys[next]));
        context_.say("Shape " + std::to_string(next + 1) + " of " + std::to_string(count));
        return true;
    }

    void SelectTool::paintOverlay(BLContext& ctx) const {
        scrub_.paint(ctx);
        if (!marquee_.active() || !(marquee_.moved() || marquee_.polygonOpen())) {
            return;
        }
        const jitnodes::GeometryHandle artwork = context_.document.artwork();
        if (artwork == nullptr) {
            return;
        }
        const BLPoint origin = context_.canvas.toView(BLPoint(0.0, 0.0));
        ctx.set_stroke_width(2.0);
        // Inside is the accent colour; touching is drawn in the highlight tone so the two read apart without a dash.
        const std::uint32_t tone = marquee_.mode() == RegionMode::Touches ? Theme::current().highlight : Theme::current().accent;
        const ShapeGeometry shapeGeometry(*artwork);
        for (const jitnodes::ShapeRange& shape : artwork->shapes()) {
            if (std::find(marqueeHits_.begin(), marqueeHits_.end(), std::string(shape.key)) != marqueeHits_.end()) {
                ctx.stroke_path(shapeGeometry.path(shape, origin.x, origin.y, double(context_.canvas.zoom())), rgb(tone));
            }
        }
        const std::vector<Point> outline = marquee_.outline();
        if (outline.size() >= 2) {
            BLPath region;
            region.move_to(double(outline.front().x), double(outline.front().y));
            for (std::size_t i = 1; i < outline.size(); ++i) {
                region.line_to(double(outline[i].x), double(outline[i].y));
            }
            if (!marquee_.polygonOpen()) {
                region.close();
            }
            ctx.set_stroke_width(1.0);
            ctx.fill_path(region, BLRgba32((0x33u << 24) | (tone & 0xFFFFFFu)));
            ctx.stroke_path(region, rgb(tone));
        }
    }

    std::vector<ToolOption> SelectTool::options() {
        Settings& settings = context_.settings;
        const auto save = [this] { context_.saveSettings(); };
        std::vector<ToolOption> list;

        ToolOption region;
        region.id = "region";
        region.label = "Region";
        region.kind = ToolOption::Kind::Choice;
        region.choices = {"Rectangle", "Ellipse", "Freehand", "Polygon"};
        region.get = [&settings] { return double(int(settings.selectRegion)); };
        region.set = [&settings, save](double v) {
            settings.selectRegion = Settings::SelectRegion(std::clamp(int(v), 0, 3));
            save();
        };
        list.push_back(region);

        ToolOption two;
        two.id = "secondTouches";
        two.label = "Secondary button picks what it touches";
        two.kind = ToolOption::Kind::Toggle;
        two.reset = 1.0;
        two.get = [&settings] { return settings.selectTwoButton ? 1.0 : 0.0; };
        two.set = [&settings, save](double v) {
            settings.selectTwoButton = v >= 0.5;
            save();
        };
        list.push_back(two);

        ToolOption containment;
        containment.id = "containment";
        containment.label = "Containment";
        containment.kind = ToolOption::Kind::Choice;
        containment.choices = {"Inside", "Touches"};
        containment.get = [&settings] { return double(int(settings.selectContainment)); };
        containment.set = [&settings, save](double v) {
            settings.selectContainment = Settings::SelectContainment(std::clamp(int(v), 0, 1));
            save();
        };
        containment.enabled = [&settings] { return !settings.selectTwoButton; };   // the two buttons decide it otherwise
        list.push_back(containment);

        ToolOption by;
        by.id = "selectBy";
        by.label = "Select by";
        by.kind = ToolOption::Kind::Action;
        by.choices = {"By...", "Similar"};
        by.set = [this](double v) {
            if (v < 0.5) {
                if (context_.showSelectBy) {
                    context_.showSelectBy();
                }
            } else if (context_.selectSimilar) {
                context_.selectSimilar();
            }
        };
        list.push_back(by);

        ToolOption scrubKeys;
        scrubKeys.id = "scrubKeys";
        scrubKeys.label = "Scrub keys on a resting pointer";
        scrubKeys.kind = ToolOption::Kind::Toggle;
        scrubKeys.reset = 1.0;
        scrubKeys.get = [&settings] { return settings.scrubKeys ? 1.0 : 0.0; };
        scrubKeys.set = [this, &settings, save](double v) {
            settings.scrubKeys = v >= 0.5;
            if (!settings.scrubKeys) {
                scrub_.cancel();
            }
            save();
        };
        list.push_back(scrubKeys);

        ToolOption hints;
        hints.id = "scrubHints";
        hints.label = "Scrub hints";
        hints.kind = ToolOption::Kind::Choice;
        hints.choices = {"Full", "Keys only"};
        hints.get = [&settings] { return double(int(settings.scrubHints)); };
        hints.set = [&settings, save](double v) {
            settings.scrubHints = Settings::ScrubHints(std::clamp(int(v), 0, 1));
            save();
        };
        hints.enabled = [&settings] { return settings.scrubKeys; };
        list.push_back(hints);
        return list;
    }

}
