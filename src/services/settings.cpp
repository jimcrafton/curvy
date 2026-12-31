#include "curvy/services/settings.h"

#include <newui/uicolormanager.h>
#include <newui/utils.h>

#include <jitnodes/core/tidyJson.h>
#include <json5/json5.hpp>
#include <json5/json5_builder.hpp>
#include <json5/json5_input.hpp>
#include <json5/json5_output.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace curvy {

    namespace {

        constexpr const char* themeNames[] = {"dark", "light", "system"};
        constexpr const char* axisNames[] = {"vertical", "horizontal"};
        constexpr const char* buttonNames[] = {"rings", "pan", "nothing"};
        constexpr const char* eraserNames[] = {"erase", "undo", "nothing"};
        constexpr const char* regionNames[] = {"rectangle", "ellipse", "freehand", "polygon"};
        constexpr const char* containmentNames[] = {"inside", "touches"};
        constexpr const char* scrubHintNames[] = {"full", "keys"};
        constexpr const char* topBarMiddleNames[] = {"path", "recent"};
        constexpr const char* workspaceKindNames[] = {"draw", "animate"};
        constexpr const char* uiTextSizeNames[] = {"small", "medium", "large"};
        constexpr const char* viewRendererNames[] = {"8bit", "floatWhenStill"};
        constexpr float defaultDockSize[Settings::dockCount] = {64.0f, 220.0f, 268.0f, 120.0f};
        constexpr bool defaultDockCollapsed[Settings::dockCount] = {true, false, true, true};   // the left dock holds the toolbox

        bool find(const json5::value& object, const char* key, json5::value& out) {
            if (!object.is_object()) {
                return false;
            }
            for (auto [name, child] : json5::object_view(object)) {
                if (std::string_view(name) == key) {
                    out = child;
                    return true;
                }
            }
            return false;
        }

        bool group(const json5::value& root, const char* key, json5::value& out) {
            return find(root, key, out) && out.is_object();
        }

        void readInt(const json5::value& from, const char* key, int& field, int low, int high) {
            json5::value v;
            if (find(from, key, v) && v.is_number()) {
                const double value = v.get<double>();
                if (std::isfinite(value) && value >= low && value <= high) {
                    field = int(std::lround(value));
                }
            }
        }

        void readReal(const json5::value& from, const char* key, double& field, double low, double high) {
            json5::value v;
            if (find(from, key, v) && v.is_number()) {
                const double value = v.get<double>();
                if (std::isfinite(value) && value >= low && value <= high) {
                    field = value;
                }
            }
        }

        void readBool(const json5::value& from, const char* key, bool& field) {
            json5::value v;
            if (find(from, key, v) && v.is_boolean()) {
                field = v.get_bool();
            }
        }

        // A list of names, each once, at most `most`; a missing key leaves the field.
        void readNames(const json5::value& from, const char* key, std::size_t most, std::vector<std::string>& field) {
            json5::value v;
            if (!find(from, key, v)) {
                return;
            }
            field.clear();
            const json5::array_view list(v);
            for (std::size_t i = 0; list.is_valid() && i < list.size() && field.size() < most; ++i) {
                const std::string name = list[i].is_string() ? std::string(list[i].get_c_str()) : std::string();
                if (!name.empty() && std::find(field.begin(), field.end(), name) == field.end()) {
                    field.push_back(name);
                }
            }
        }

        // `name` first in the list, once, dropping the last ones past `most`.
        void putFirst(std::vector<std::string>& names, const std::string& name, std::size_t most) {
            if (name.empty()) {
                return;
            }
            names.erase(std::remove(names.begin(), names.end(), name), names.end());
            names.insert(names.begin(), name);
            if (names.size() > most) {
                names.resize(most);
            }
        }

        template <std::size_t N>
        void readChoice(const json5::value& from, const char* key, int& field, const char* const (&names)[N]) {
            json5::value v;
            if (find(from, key, v) && v.is_string()) {
                for (std::size_t i = 0; i < N; ++i) {
                    if (std::string_view(v.get_c_str()) == names[i]) {
                        field = int(i);
                        return;
                    }
                }
            }
        }

        std::string hexColor(std::uint32_t rgb) {
            char buffer[16];
            std::snprintf(buffer, sizeof(buffer), "#%06X", rgb & 0xFFFFFFu);
            return buffer;
        }

        void readColor(const json5::value& from, const char* key, std::uint32_t& field) {
            json5::value v;
            if (find(from, key, v) && v.is_string()) {
                const std::string text = v.get_c_str();
                char* end = nullptr;
                const unsigned long parsed = text.size() == 7 && text[0] == '#' ? std::strtoul(text.c_str() + 1, &end, 16) : 0;
                if (end != nullptr && *end == '\0') {
                    field = std::uint32_t(parsed);
                }
            }
        }

        std::string lookColorText(const std::optional<newui::Color>& color) {
            if (!color) {
                return "none";
            }
            auto byte = [](float channel) { return unsigned(std::lround(std::clamp(channel, 0.0f, 1.0f) * 255.0f)); };
            char buffer[16];
            std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X%02X", byte(color->r), byte(color->g), byte(color->b), byte(color->a));
            return buffer;
        }

        // "none", or #RRGGBBAA; anything else leaves the field as it was.
        void readLookColor(const json5::value& from, const char* key, std::optional<newui::Color>& field) {
            json5::value v;
            if (!find(from, key, v) || !v.is_string()) {
                return;
            }
            const std::string text = v.get_c_str();
            if (text == "none") {
                field.reset();
                return;
            }
            char* end = nullptr;
            const unsigned long parsed = text.size() == 9 && text[0] == '#' ? std::strtoul(text.c_str() + 1, &end, 16) : 0;
            if (end != nullptr && *end == '\0') {
                field = newui::Color(float((parsed >> 24) & 0xFFu) / 255.0f, float((parsed >> 16) & 0xFFu) / 255.0f, float((parsed >> 8) & 0xFFu) / 255.0f,
                                     float(parsed & 0xFFu) / 255.0f);
            }
        }
    }

    Settings::Settings() {
        for (int i = 0; i < dockCount; ++i) {
            docks[i].size = defaultDockSize[i];
            docks[i].collapsed = defaultDockCollapsed[i];
        }
    }

    const char* Settings::dockName(int index) {
        static constexpr const char* names[dockCount] = {"top", "left", "right", "bottom"};
        return names[index];
    }

    float Settings::uiScale(UiTextSize size) {
        switch (size) {
            case UiTextSize::Small:
                return 0.9f;
            case UiTextSize::Large:
                return 1.15f;
            case UiTextSize::Medium:
                break;
        }
        return 1.0f;
    }

    const char* Settings::uiTextSizeName(UiTextSize size) {
        return uiTextSizeNames[int(size)];
    }

    bool Settings::parseUiTextSize(const std::string& name, UiTextSize& size) {
        for (int i = 0; i < 3; ++i) {
            if (name == uiTextSizeNames[i]) {
                size = UiTextSize(i);
                return true;
            }
        }
        return false;
    }

    void Settings::addRecentNode(const std::string& type) {
        putFirst(recentNodes, type, kRecentNodes);
    }

    void Settings::addRecentFont(const std::string& family) {
        putFirst(recentFonts, family, kRecentFonts);
    }

    void Settings::addRecentScript(const std::string& path) {
        if (path.empty()) {
            return;
        }
        recentScripts.erase(std::remove(recentScripts.begin(), recentScripts.end(), path), recentScripts.end());
        recentScripts.insert(recentScripts.begin(), path);
        if (recentScripts.size() > kRecentScripts) {
            recentScripts.resize(kRecentScripts);
        }
    }

    void Settings::addRecentDocument(const std::string& path) {
        if (path.empty()) {
            return;
        }
        recentDocuments.erase(std::remove(recentDocuments.begin(), recentDocuments.end(), path), recentDocuments.end());
        recentDocuments.insert(recentDocuments.begin(), path);
        if (recentDocuments.size() > std::size_t((std::max)(recentLength, 0))) {
            recentDocuments.resize(std::size_t((std::max)(recentLength, 0)));
        }
    }

    const std::vector<std::string>& Settings::existingRecentDocuments(bool* changed) {
        const std::size_t before = recentDocuments.size();
        recentDocuments.erase(std::remove_if(recentDocuments.begin(), recentDocuments.end(),
                                             [](const std::string& path) {
                                                 std::error_code problem;
                                                 return !std::filesystem::is_regular_file(std::filesystem::u8path(path), problem);
                                             }),
                              recentDocuments.end());
        if (recentDocuments.size() > std::size_t((std::max)(recentLength, 0))) {
            recentDocuments.resize(std::size_t((std::max)(recentLength, 0)));   // recentLength was lowered since
        }
        if (changed != nullptr) {
            *changed = recentDocuments.size() != before;
        }
        return recentDocuments;
    }

    void Settings::useTool(const std::string& toolId) {
        if (toolId.empty()) {
            return;
        }
        constexpr double kForgotten = 0.01;   // about 230 choices of other tools after a single use
        for (auto it = toolUsage.begin(); it != toolUsage.end();) {
            if (it->first == toolId) {
                ++it;
                continue;
            }
            it->second *= kToolUsageDecay;
            if (it->second < kForgotten) {
                it = toolUsage.erase(it);
            } else {
                ++it;
            }
        }
        toolUsage[toolId] += 1.0;
    }

    SketchDocument::PathLook Settings::nextShapeLook(float strokeWidth) const {
        SketchDocument::PathLook look;
        look.hasFill = nextFill.has_value();
        look.fill = nextFill.value_or(look.fill);
        look.hasStroke = nextStroke.has_value();
        look.stroke = nextStroke.value_or(look.stroke);
        look.strokeWidth = strokeWidth;
        return look;
    }

    std::vector<std::string> Settings::mostUsedTools(std::size_t count) const {
        std::vector<std::pair<std::string, double>> ranked(toolUsage.begin(), toolUsage.end());
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::vector<std::string> ids;
        for (std::size_t i = 0; i < ranked.size() && ids.size() < count; ++i) {
            ids.push_back(ranked[i].first);
        }
        return ids;
    }

    void Settings::resetPage(SettingsPage page) {
        const Settings defaults;
        switch (page) {
            case SettingsPage::Appearance:
                theme = defaults.theme;
                canvasBackground = defaults.canvasBackground;
                canvasFollowsTheme = defaults.canvasFollowsTheme;
                propertyTextSize = defaults.propertyTextSize;
                uiTextSize = defaults.uiTextSize;
                viewRenderer = defaults.viewRenderer;
                break;
            case SettingsPage::Workspace:
                rulersVisible = defaults.rulersVisible;
                gridVisible = defaults.gridVisible;
                showDimensions = defaults.showDimensions;
                showKerning = defaults.showKerning;
                showTypeGuides = defaults.showTypeGuides;
                showAllHandles = defaults.showAllHandles;
                simplifyTolerance = defaults.simplifyTolerance;
                simplifyCornerAngle = defaults.simplifyCornerAngle;
                hintsFade = defaults.hintsFade;
                recentLength = defaults.recentLength;
                topBarMiddle = defaults.topBarMiddle;
                workspaceKind = defaults.workspaceKind;
                for (int i = 0; i < dockCount; ++i) {
                    docks[i] = defaults.docks[i];
                }
                break;
            case SettingsPage::Units:
                defaultUnits = defaults.defaultUnits;
                break;
            case SettingsPage::Pen:
                spaceTapMs = defaults.spaceTapMs;
                barrelButton = defaults.barrelButton;
                eraserEnd = defaults.eraserEnd;
                selectRegion = defaults.selectRegion;
                selectTwoButton = defaults.selectTwoButton;
                selectContainment = defaults.selectContainment;
                break;
            case SettingsPage::Scrubbing:
                scrubKeys = defaults.scrubKeys;
                scrubHints = defaults.scrubHints;
                scrubAxis = defaults.scrubAxis;
                scrubSensitivity = defaults.scrubSensitivity;
                break;
            case SettingsPage::Drawing:
                duplicateOffset = defaults.duplicateOffset;
                nudgeDistance = defaults.nudgeDistance;
                scaleShapeSize = defaults.scaleShapeSize;
                pickThroughClear = defaults.pickThroughClear;
                artboardsMoveArtwork = defaults.artboardsMoveArtwork;
                snap = defaults.snap;
                traceLook = defaults.traceLook;
                toolDefaultsInDocument = defaults.toolDefaultsInDocument;
                polygonSides = defaults.polygonSides;
                starPoints = defaults.starPoints;
                cornerRadius = defaults.cornerRadius;
                polygonCornerRadius = defaults.polygonCornerRadius;
                starCornerRadius = defaults.starCornerRadius;
                starInner = defaults.starInner;
                pencilSmoothing = defaults.pencilSmoothing;
                pencilInputAsset = defaults.pencilInputAsset;
                paintbrushInputAsset = defaults.paintbrushInputAsset;
                scatterInputAsset = defaults.scatterInputAsset;
                break;
            case SettingsPage::Files:
                autosave = defaults.autosave;
                autosaveMinutes = defaults.autosaveMinutes;
                exportFolder = defaults.exportFolder;
                defaultAuthor = defaults.defaultAuthor;
                undoMemoryMegabytes = defaults.undoMemoryMegabytes;
                break;
            case SettingsPage::ScriptEditor:
                editorFont = defaults.editorFont;
                editorFontSize = defaults.editorFontSize;
                editorTabWidth = defaults.editorTabWidth;
                scriptTimeout = defaults.scriptTimeout;
                scriptTimeoutSeconds = defaults.scriptTimeoutSeconds;
                pythonNodeSeconds = defaults.pythonNodeSeconds;
                editorColors = defaults.editorColors;
                break;
            case SettingsPage::Keyboard:
                break;   // the keys live in keymap.json5, not in the settings; the page resets them itself
            case SettingsPage::Rings:
                break;   // the rings live in rings.json5; the page resets them itself
        }
    }

    bool Settings::darkTheme() const {
        if (theme != ThemeChoice::FollowWindows) {
            return theme == ThemeChoice::Dark;
        }
        return newui::UIColorManager::systemDarkMode().value_or(true);
    }

    std::string Settings::toText() const {
        json5::document out;
        json5::builder b(out);
        auto number = [&b](const char* key, double value) { b[key] = json5::value(value); };
        auto flag = [&b](const char* key, bool value) { b[key] = json5::value(value); };
        auto text = [&b](const char* key, const std::string& value) { b[key] = b.new_string(value); };

        b.push_object();
        b.push_object();
        text("theme", themeNames[int(theme)]);
        text("canvasBackground", hexColor(canvasBackground));
        flag("canvasFollowsTheme", canvasFollowsTheme);
        number("propertyTextSize", propertyTextSize);
        text("uiTextSize", uiTextSizeNames[int(uiTextSize)]);
        text("viewRenderer", viewRendererNames[int(viewRenderer)]);
        b["appearance"] = b.pop();

        b.push_object();
        flag("rulersVisible", rulersVisible);
        flag("gridVisible", gridVisible);
        flag("showDimensions", showDimensions);
        flag("showKerning", showKerning);
        flag("showTypeGuides", showTypeGuides);
        flag("showAllHandles", showAllHandles);
        number("simplifyTolerance", simplifyTolerance);
        number("simplifyCornerAngle", simplifyCornerAngle);
        flag("hintsFade", hintsFade);
        number("recentLength", recentLength);
        text("topBarMiddle", topBarMiddleNames[int(topBarMiddle)]);
        text("workspaceKind", workspaceKindNames[int(workspaceKind)]);
        b.push_array();
        for (const std::string& path : recentDocuments) {
            b += b.new_string(path);
        }
        b["recentDocuments"] = b.pop();
        text("defaultLength", units::name(defaultUnits.length));
        text("defaultAngle", units::name(defaultUnits.angle));
        b["workspace"] = b.pop();

        b.push_object();
        text("scrubAxis", axisNames[int(scrubAxis)]);
        number("scrubSensitivity", scrubSensitivity);
        number("spaceTapMs", spaceTapMs);
        text("barrelButton", buttonNames[int(barrelButton)]);
        text("eraserEnd", eraserNames[int(eraserEnd)]);
        text("selectRegion", regionNames[int(selectRegion)]);
        flag("selectTwoButton", selectTwoButton);
        text("selectContainment", containmentNames[int(selectContainment)]);
        flag("scrubKeys", scrubKeys);
        text("scrubHints", scrubHintNames[int(scrubHints)]);
        b["pen"] = b.pop();

        b.push_object();
        flag("snapGrid", snap.grid);
        number("gridSize", snap.gridSize);
        number("duplicateOffset", duplicateOffset);
        number("nudgeDistance", nudgeDistance);
        flag("scaleShapeSize", scaleShapeSize);
        flag("pickThroughClear", pickThroughClear);
        flag("artboardsMoveArtwork", artboardsMoveArtwork);
        flag("snapEnabled", snap.enabled);
        flag("snapPoints", snap.points);
        flag("snapEdges", snap.edges);
        flag("snapCrossings", snap.crossings);
        flag("snapGuides", snap.guides);
        flag("snapArtboards", snap.artboards);
        flag("snapLineUp", snap.lineUp);
        flag("snapPerspective", snap.perspective);
        flag("snapArtwork", snap.artwork);
        flag("snapSmartGuides", snap.smartGuides);
        flag("snapLockedArtwork", snap.lockedArtwork);
        text("traceLineColor", hexColor(traceLook.lineColor));
        number("traceLineOpacity", traceLook.lineOpacity);
        text("traceGuideColor", hexColor(traceLook.guideColor));
        number("traceGuideOpacity", traceLook.guideOpacity);
        text("snapMarkerColor", hexColor(traceLook.snapColor));
        number("snapMarkerSize", traceLook.snapSize);
        flag("toolDefaultsInDocument", toolDefaultsInDocument);
        number("polygonSides", polygonSides);
        number("starPoints", starPoints);
        number("cornerRadius", cornerRadius);
        number("polygonCornerRadius", polygonCornerRadius);
        number("starCornerRadius", starCornerRadius);
        number("starInner", starInner);
        number("pencilSmoothing", pencilSmoothing);
        text("pencilInputAsset", pencilInputAsset);
        text("paintbrushInputAsset", paintbrushInputAsset);
        text("scatterInputAsset", scatterInputAsset);
        b["drawing"] = b.pop();

        b.push_object();
        flag("autosave", autosave);
        number("autosaveMinutes", autosaveMinutes);
        number("undoMemoryMegabytes", undoMemoryMegabytes);
        text("exportFolder", exportFolder);
        text("defaultAuthor", defaultAuthor);
        b["files"] = b.pop();

        b.push_object();
        text("font", editorFont);
        number("fontSize", editorFontSize);
        number("tabWidth", editorTabWidth);
        flag("scriptTimeout", scriptTimeout);
        number("scriptTimeoutSeconds", scriptTimeoutSeconds);
        number("pythonNodeSeconds", pythonNodeSeconds);
        b.push_object();
        for (const auto& [style, rgb] : editorColors) {
            text(style.c_str(), hexColor(rgb));
        }
        b["colors"] = b.pop();
        text("file", editorFile);
        b.push_array();
        for (const std::string& path : recentScripts) {
            b += b.new_string(path);
        }
        b["recentScripts"] = b.pop();
        b["scriptEditor"] = b.pop();

        b.push_object();
        for (const auto& [tool, uses] : toolUsage) {
            number(tool.c_str(), uses);
        }
        b["toolUsage"] = b.pop();

        const auto names = [&b](const char* key, const std::vector<std::string>& list) {
            b.push_array();
            for (const std::string& name : list) {
                b += b.new_string(name);
            }
            b[key] = b.pop();
        };
        b.push_object();
        names("recentNodes", recentNodes);
        flag("nodeBrowserTiles", nodeBrowserTiles);
        names("favouriteNodes", favouriteNodes);
        b["graph"] = b.pop();

        b.push_object();
        names("recent", recentFonts);
        names("favourites", favouriteFonts);
        b["fonts"] = b.pop();

        b.push_object();
        text("fill", lookColorText(nextFill));
        text("stroke", lookColorText(nextStroke));
        b["nextShape"] = b.pop();

        if (window.known()) {
            b.push_object();
            number("x", window.x);
            number("y", window.y);
            number("width", window.width);
            number("height", window.height);
            flag("maximized", window.maximized);
            text("monitor", window.monitor);
            b["window"] = b.pop();
        }

        b.push_object();
        for (int i = 0; i < dockCount; ++i) {
            b.push_object();
            number("size", docks[i].size);
            flag("collapsed", docks[i].collapsed);
            b[dockName(i)] = b.pop();
        }
        b["docks"] = b.pop();

        b.push_object();   // an object, not an array: the keys keep their order
        for (const PanelState& panel : panels) {
            b.push_object();
            flag("collapsed", panel.collapsed);
            flag("hidden", panel.userHidden);
            flag("floating", panel.floating);
            number("floatX", panel.floatX);
            number("floatY", panel.floatY);
            number("userBodyHeight", panel.bodyHeight);   // only a height the user dragged; the old "bodyHeight" held every panel's height and is ignored
            b[panel.id.c_str()] = b.pop();
        }
        b["panels"] = b.pop();
        b.pop();

        return jitnodes::tidyJson5(out);
    }

    void Settings::fromText(const std::string& text) {
        json5::document parsed;
        if (json5::from_string(text, parsed)) {
            return;
        }
        const json5::value root = parsed;
        if (!root.is_object()) {
            return;
        }
        json5::value g;
        int choice = 0;

        if (group(root, "appearance", g)) {
            choice = int(theme);
            readChoice(g, "theme", choice, themeNames);
            theme = ThemeChoice(choice);
            readColor(g, "canvasBackground", canvasBackground);
            readBool(g, "canvasFollowsTheme", canvasFollowsTheme);
            readInt(g, "propertyTextSize", propertyTextSize, 10, 20);
            choice = int(uiTextSize);
            readChoice(g, "uiTextSize", choice, uiTextSizeNames);
            uiTextSize = UiTextSize(choice);
            choice = int(viewRenderer);
            readChoice(g, "viewRenderer", choice, viewRendererNames);
            viewRenderer = ViewRenderer(choice);
        }
        if (group(root, "workspace", g)) {
            readBool(g, "rulersVisible", rulersVisible);
            readBool(g, "gridVisible", gridVisible);
            readBool(g, "showDimensions", showDimensions);
            readBool(g, "showKerning", showKerning);
            readBool(g, "showTypeGuides", showTypeGuides);
            readBool(g, "showAllHandles", showAllHandles);
            readReal(g, "simplifyTolerance", simplifyTolerance, 0.001, 1000.0);
            readReal(g, "simplifyCornerAngle", simplifyCornerAngle, 0.0, 180.0);
            readBool(g, "hintsFade", hintsFade);
            readInt(g, "recentLength", recentLength, 0, 50);
            choice = int(topBarMiddle);
            readChoice(g, "topBarMiddle", choice, topBarMiddleNames);
            topBarMiddle = MiddleMode(choice);
            choice = int(workspaceKind);
            readChoice(g, "workspaceKind", choice, workspaceKindNames);
            workspaceKind = WorkspaceKind(choice);
            json5::value recentFiles;
            if (find(g, "recentDocuments", recentFiles)) {
                recentDocuments.clear();
                const json5::array_view list(recentFiles);
                for (std::size_t i = 0; list.is_valid() && i < list.size() && recentDocuments.size() < std::size_t(recentLength); ++i) {
                    if (list[i].is_string() && *list[i].get_c_str() != '\0') {
                        recentDocuments.push_back(list[i].get_c_str());
                    }
                }
            }
            json5::value unitName;
            if (find(g, "defaultLength", unitName) && unitName.is_string()) {
                defaultUnits.length = units::lengthFromName(unitName.get_c_str()).value_or(defaultUnits.length);
            }
            if (find(g, "defaultAngle", unitName) && unitName.is_string()) {
                defaultUnits.angle = units::angleFromName(unitName.get_c_str()).value_or(defaultUnits.angle);
            }
        }
        if (group(root, "pen", g)) {
            choice = int(scrubAxis);
            readChoice(g, "scrubAxis", choice, axisNames);
            scrubAxis = ScrubAxis(choice);
            readInt(g, "scrubSensitivity", scrubSensitivity, 25, 400);
            readInt(g, "spaceTapMs", spaceTapMs, 100, 1000);
            choice = int(barrelButton);
            readChoice(g, "barrelButton", choice, buttonNames);
            barrelButton = PenButton(choice);
            choice = int(eraserEnd);
            readChoice(g, "eraserEnd", choice, eraserNames);
            eraserEnd = EraserAction(choice);
            choice = int(selectRegion);
            readChoice(g, "selectRegion", choice, regionNames);
            selectRegion = SelectRegion(choice);
            readBool(g, "selectTwoButton", selectTwoButton);
            choice = int(selectContainment);
            readChoice(g, "selectContainment", choice, containmentNames);
            selectContainment = SelectContainment(choice);
            readBool(g, "scrubKeys", scrubKeys);
            choice = int(scrubHints);
            readChoice(g, "scrubHints", choice, scrubHintNames);
            scrubHints = ScrubHints(choice);
        }
        if (group(root, "drawing", g)) {
            readBool(g, "snapGrid", snap.grid);
            readReal(g, "gridSize", snap.gridSize, 0.001, 1000.0);
            readReal(g, "duplicateOffset", duplicateOffset, -1000.0, 1000.0);
            readReal(g, "nudgeDistance", nudgeDistance, 0.001, 1000.0);
            readBool(g, "scaleShapeSize", scaleShapeSize);
            readBool(g, "pickThroughClear", pickThroughClear);
            readBool(g, "artboardsMoveArtwork", artboardsMoveArtwork);
            readBool(g, "snapEnabled", snap.enabled);
            readBool(g, "snapPoints", snap.points);
            readBool(g, "snapEdges", snap.edges);
            readBool(g, "snapCrossings", snap.crossings);
            readBool(g, "snapGuides", snap.guides);
            readBool(g, "snapArtboards", snap.artboards);
            readBool(g, "snapLineUp", snap.lineUp);
            readBool(g, "snapPerspective", snap.perspective);
            readBool(g, "snapArtwork", snap.artwork);
            readBool(g, "snapSmartGuides", snap.smartGuides);
            readBool(g, "snapLockedArtwork", snap.lockedArtwork);
            readColor(g, "traceLineColor", traceLook.lineColor);
            readReal(g, "traceLineOpacity", traceLook.lineOpacity, 0.0, 1.0);
            readColor(g, "traceGuideColor", traceLook.guideColor);
            readReal(g, "traceGuideOpacity", traceLook.guideOpacity, 0.0, 1.0);
            readColor(g, "snapMarkerColor", traceLook.snapColor);
            readReal(g, "snapMarkerSize", traceLook.snapSize, TraceLook::kMinSnapSize, TraceLook::kMaxSnapSize);
            readBool(g, "toolDefaultsInDocument", toolDefaultsInDocument);
            readInt(g, "polygonSides", polygonSides, 3, 64);
            readInt(g, "starPoints", starPoints, 3, 64);
            readReal(g, "cornerRadius", cornerRadius, 0.0, 1000.0);
            readReal(g, "polygonCornerRadius", polygonCornerRadius, 0.0, 1000.0);
            readReal(g, "starCornerRadius", starCornerRadius, 0.0, 1000.0);
            readInt(g, "starInner", starInner, 10, 90);
            readInt(g, "pencilSmoothing", pencilSmoothing, 0, 100);
            for (auto field : {std::make_pair("pencilInputAsset", &pencilInputAsset), std::make_pair("paintbrushInputAsset", &paintbrushInputAsset),
                               std::make_pair("scatterInputAsset", &scatterInputAsset)}) {
                json5::value asset;
                if (find(g, field.first, asset) && asset.is_string()) {
                    *field.second = asset.get_c_str();
                }
            }
        }
        if (group(root, "files", g)) {
            readBool(g, "autosave", autosave);
            readInt(g, "autosaveMinutes", autosaveMinutes, 1, 120);
            readInt(g, "undoMemoryMegabytes", undoMemoryMegabytes, kMinUndoMemory, kMaxUndoMemory);
            json5::value folder;
            if (find(g, "exportFolder", folder) && folder.is_string()) {
                exportFolder = folder.get_c_str();
            }
            json5::value author;
            if (find(g, "defaultAuthor", author) && author.is_string()) {
                defaultAuthor = author.get_c_str();
            }
        }
        if (group(root, "scriptEditor", g)) {
            json5::value font;
            if (find(g, "font", font) && font.is_string()) {
                editorFont = font.get_c_str();
            }
            readInt(g, "fontSize", editorFontSize, 8, 32);
            readInt(g, "tabWidth", editorTabWidth, 2, 8);
            readBool(g, "scriptTimeout", scriptTimeout);
            readInt(g, "scriptTimeoutSeconds", scriptTimeoutSeconds, 1, 86400);
            readInt(g, "pythonNodeSeconds", pythonNodeSeconds, 0, 86400);
            json5::value file;
            if (find(g, "file", file) && file.is_string()) {
                editorFile = file.get_c_str();
            }
            json5::value recent;
            if (find(g, "recentScripts", recent)) {
                recentScripts.clear();
                const json5::array_view list(recent);
                for (std::size_t i = 0; list.is_valid() && i < list.size() && recentScripts.size() < kRecentScripts; ++i) {
                    if (list[i].is_string() && *list[i].get_c_str() != '\0') {
                        recentScripts.push_back(list[i].get_c_str());
                    }
                }
            }
            json5::value colors;
            if (group(g, "colors", colors)) {
                for (auto [name, child] : json5::object_view(colors)) {
                    std::uint32_t rgb = 0;
                    const std::string text = child.is_string() ? child.get_c_str() : "";
                    char* end = nullptr;
                    if (text.size() == 7 && text[0] == '#') {
                        rgb = std::uint32_t(std::strtoul(text.c_str() + 1, &end, 16));
                        if (*end == '\0') {
                            editorColors[std::string(std::string_view(name))] = rgb;
                        }
                    }
                }
            }
        }
        json5::value usage;
        if (group(root, "toolUsage", usage)) {
            toolUsage.clear();
            for (auto [tool, uses] : json5::object_view(usage)) {
                const double value = uses.is_number() ? uses.get<double>() : 0.0;
                if (!std::string_view(tool).empty() && std::isfinite(value) && value > 0.0) {
                    toolUsage[std::string(std::string_view(tool))] = value;
                }
            }
        }
        if (group(root, "graph", g)) {
            readNames(g, "recentNodes", kRecentNodes, recentNodes);
            readBool(g, "nodeBrowserTiles", nodeBrowserTiles);
            readNames(g, "favouriteNodes", std::size_t(-1), favouriteNodes);
        }
        if (group(root, "fonts", g)) {
            readNames(g, "recent", kRecentFonts, recentFonts);
            readNames(g, "favourites", std::size_t(-1), favouriteFonts);
        }
        if (group(root, "nextShape", g)) {
            readLookColor(g, "fill", nextFill);
            readLookColor(g, "stroke", nextStroke);
        }
        if (group(root, "window", g)) {
            WindowPlacement placed;
            readInt(g, "x", placed.x, -32000, 32000);
            readInt(g, "y", placed.y, -32000, 32000);
            readInt(g, "width", placed.width, 200, 32000);
            readInt(g, "height", placed.height, 150, 32000);
            readBool(g, "maximized", placed.maximized);
            json5::value monitor;
            if (find(g, "monitor", monitor) && monitor.is_string()) {
                placed.monitor = monitor.get_c_str();
            }
            if (placed.known()) {
                window = placed;
            }
        }
        json5::value docksGroup;
        if (group(root, "docks", docksGroup)) {
            for (int i = 0; i < dockCount; ++i) {
                if (group(docksGroup, dockName(i), g)) {
                    double size = docks[i].size;
                    readReal(g, "size", size, minDockSize, 32000.0);
                    docks[i].size = float(size);
                    readBool(g, "collapsed", docks[i].collapsed);
                }
            }
        }
        json5::value panelsGroup;
        if (group(root, "panels", panelsGroup)) {
            panels.clear();
            for (auto [name, child] : json5::object_view(panelsGroup)) {
                if (!child.is_object() || std::string_view(name).empty()) {
                    continue;
                }
                PanelState state;
                state.id = std::string(name);
                double x = 0.0, y = 0.0, height = 0.0;
                readBool(child, "collapsed", state.collapsed);
                readBool(child, "hidden", state.userHidden);
                readBool(child, "floating", state.floating);
                readReal(child, "floatX", x, -32000.0, 32000.0);
                readReal(child, "floatY", y, -32000.0, 32000.0);
                readReal(child, "userBodyHeight", height, 0.0, 32000.0);
                state.floatX = float(x);
                state.floatY = float(y);
                state.bodyHeight = float(height);
                panels.push_back(state);
            }
        }
    }

    namespace {
        std::string chosenDataFolder;
    }

    std::string Settings::dataFolder() {
        if (!chosenDataFolder.empty()) {
            return chosenDataFolder;
        }
        const std::string base = newui::SpecialFolders::localAppData();
        return base.empty() ? std::string() : base + "/curvy";
    }

    void Settings::setDataFolder(const std::string& folder) {
        chosenDataFolder = folder;
    }

    std::string Settings::defaultPath() {
        const std::string folder = dataFolder();
        return folder.empty() ? std::string() : folder + "/settings.json5";
    }

    Settings Settings::load(const std::string& path) {
        Settings settings;
        if (path.empty()) {
            return settings;
        }
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        if (in) {
            std::ostringstream buffer;
            buffer << in.rdbuf();
            settings.fromText(buffer.str());
        }
        return settings;
    }

    bool Settings::save(const std::string& path) const {
        if (path.empty()) {
            return false;
        }
        const std::filesystem::path file = std::filesystem::u8path(path);
        std::error_code problem;
        std::filesystem::create_directories(file.parent_path(), problem);
        const std::filesystem::path temp = file.u8string() + ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out << toText();
            if (!out) {
                return false;
            }
        }
        std::filesystem::rename(temp, file, problem);
        return !problem;
    }

}
