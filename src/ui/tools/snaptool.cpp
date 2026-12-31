#include "curvy/ui/tools/snaptool.h"

#include "curvy/ui/canvas/canvasview.h"

namespace curvy {

    std::vector<ToolOption> SnapTool::options() {
        Settings& settings = context_.settings;
        const auto save = [this] {
            context_.saveSettings();
            context_.canvas.style().markDirty();   // the grid shows while it snaps
        };
        std::vector<ToolOption> list;

        const auto add = [&](const char* id, const char* label, bool SnapOptions::*flag) {
            ToolOption option;
            option.id = id;
            option.label = label;
            option.kind = ToolOption::Kind::Toggle;
            option.reset = SnapOptions().*flag ? 1.0 : 0.0;
            option.get = [&settings, flag] { return settings.snap.*flag ? 1.0 : 0.0; };
            option.set = [&settings, flag, save](double v) {
                settings.snap.*flag = v >= 0.5;
                save();
            };
            if (flag != &SnapOptions::enabled) {
                option.enabled = [&settings] { return settings.snap.enabled; };   // greyed, not forgotten, while snapping is off
            }
            list.push_back(std::move(option));
        };
        add("snapEnabled", "Snapping", &SnapOptions::enabled);
        add("snapArtwork", "Artwork", &SnapOptions::artwork);
        add("snapSmartGuides", "Smart guides", &SnapOptions::smartGuides);
        add("snapLockedArtwork", "Locked artwork too", &SnapOptions::lockedArtwork);
        add("snapPoints","Points (corners, midpoints, centres)", &SnapOptions::points);
        add("snapEdges", "Edges", &SnapOptions::edges);
        add("snapCrossings", "Crossings", &SnapOptions::crossings);
        add("snapGuides", "Guides", &SnapOptions::guides);
        add("snapArtboards", "Artboards", &SnapOptions::artboards);
        add("snapLineUp", "Line-up", &SnapOptions::lineUp);
        add("snapPerspective", "Perspective rays", &SnapOptions::perspective);
        add("snapGrid", "Grid", &SnapOptions::grid);
        return list;
    }

}
