#pragma once

#include "curvy/document/sketchdocument.h"
#include "curvy/document/snapoptions.h"
#include "curvy/document/tracelook.h"
#include "curvy/base/units.h"

#include <newui/color.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    enum class SettingsPage { Appearance, Workspace, Units, Pen, Drawing, Files, ScriptEditor, Keyboard, Rings, Scrubbing };

    // The per-user preferences and the state the app keeps between sessions, in one json5 file (<local app data>/curvy/settings.json5, or
    // the path given with --settings). The window and the dock areas are kept here too, so a session starts as the last one ended. Unknown
    // keys and unparsable or out-of-range values are skipped, so a hand-edited or newer file still loads.
    // @reflect ignore=true
    struct Settings {
        enum class ThemeChoice { Dark, Light, FollowWindows };
        enum class ScrubAxis { Vertical, Horizontal };
        enum class PenButton { Rings, Pan, Nothing };
        enum class EraserAction { Erase, Undo, Nothing };
        enum class SelectRegion { Rectangle, Ellipse, Freehand, Polygon };
        enum class SelectContainment { Inside, Touches };
        enum class MiddleMode { PathAndSearch, RecentDocuments };
        enum class WorkspaceKind { Draw, Animate };
        enum class ScrubHints { Full, KeysOnly };
        enum class UiTextSize { Small, Medium, Large };

        // The window as the user left it, in screen pixels (the normal rectangle when maximized); known() is false until a session has
        // saved it. `monitor` is the screen it was on (its device name, such as \\.\DISPLAY2); empty when not known.
        struct WindowPlacement {
            int x = 0, y = 0, width = 0, height = 0;
            bool maximized = false;
            std::string monitor;
            bool known() const { return width > 0 && height > 0; }
        };
        // One dock area (top, left, right, bottom): the size it opens at, and whether it is hidden.
        struct DockArea {
            float size = 240.0f;
            bool collapsed = true;
        };
        // How the user left one dockable panel. The list is in dock order; a panel the app no longer knows is ignored when it is applied.
        struct PanelState {
            std::string id;
            bool collapsed = false;
            bool userHidden = false;
            bool floating = false;
            float floatX = 0.0f, floatY = 0.0f;   // the window's screen position while floating
            float bodyHeight = 0.0f;               // 0: the panel's own default
        };
        static constexpr int dockCount = 4;
        static constexpr float minDockSize = 60.0f;
        static const char* dockName(int index);   // "top", "left", "right", "bottom"

        // Appearance
        ThemeChoice theme = ThemeChoice::Dark;
        std::uint32_t canvasBackground = 0x2A2A2A;
        bool canvasFollowsTheme = true;
        int propertyTextSize = 11;
        // The size of the editor's own text (panels, bars, overlays), on top of the system's DPI: FontManager::setUiScale(uiScale()).
        UiTextSize uiTextSize = UiTextSize::Medium;
        // How Camera view and the Preview panel are drawn: always in 8 bits, or in floats once nothing moves (8 bits meanwhile). Float only
        // where the render node's `renderer` says so too; without a float renderer in the build (RenderNode::drawsFloat) it does nothing.
        enum class ViewRenderer { Bits8, FloatWhenStill };
        ViewRenderer viewRenderer = ViewRenderer::FloatWhenStill;
        float uiScale() const { return uiScale(uiTextSize); }
        static float uiScale(UiTextSize size);
        static const char* uiTextSizeName(UiTextSize size);                      // "small", "medium", "large"
        static bool parseUiTextSize(const std::string& name, UiTextSize& size);  // false for any other name

        // Workspace
        bool rulersVisible = false;
        // The grid, snap.gridSize points apart (view.toggleGrid). It also shows while snap.grid is on: nothing hidden snaps.
        bool gridVisible = false;
        bool gridShown() const { return gridVisible || snap.grid; }
        // Tools that make shapes show and offer the new shape's dimensions while drawing (view.toggleDimensions). The Dimension tool shows
        // them whatever this says.
        bool showDimensions = false;
        // Over the selected texts: a tick on every gap to kern it by (view.kerning), and the fonts' baseline, x-height and cap height
        // (view.typographyGuides).
        bool showKerning = false;
        bool showTypeGuides = false;
        // Direct Select shows every handle of the chosen paths, not only those at the selected points (view.allHandles).
        bool showAllHandles = false;
        // path.simplify (PI-26): how far the curve may move, in points of the document, and the turn in degrees from which a corner stays.
        double simplifyTolerance = 1.0;
        double simplifyCornerAngle = 30.0;
        bool hintsFade = true;
        int recentLength = 10;
        // The .curvy files opened or saved, newest first (full paths, once each, at most recentLength); file key workspace.recentDocuments.
        // Not a preference, so a page reset keeps it.
        std::vector<std::string> recentDocuments;
        // Puts `path` first in recentDocuments (once), dropping the oldest past recentLength.
        void addRecentDocument(const std::string& path);
        // Drops the files that are gone, and those past recentLength, and returns what is left: what the recent documents show. True in
        // `changed` when one was dropped.
        const std::vector<std::string>& existingRecentDocuments(bool* changed = nullptr);
        // What the middle of the top bar shows (docs/shell-plan.md S8); file key workspace.topBarMiddle, "path" or "recent".
        MiddleMode topBarMiddle = MiddleMode::RecentDocuments;
        // DG-39: what the editor is set up for, chosen in the View menu; file key workspace.workspaceKind, "draw" or "animate". Draw hides
        // the timeline and starts the Select tool in Local mode, Animate shows it and starts it in Object mode.
        WorkspaceKind workspaceKind = WorkspaceKind::Draw;
        // The units the next new document starts with (file keys workspace.defaultLength / defaultAngle). A document keeps its own, saved with it.
        DocumentUnits defaultUnits;

        // Pen
        ScrubAxis scrubAxis = ScrubAxis::Horizontal;
        int scrubSensitivity = 100;
        int spaceTapMs = 300;
        PenButton barrelButton = PenButton::Rings;
        EraserAction eraserEnd = EraserAction::Erase;
        // The Select tool's marquee. With selectTwoButton the primary button takes what the region fully contains and the secondary button
        // (right mouse, pen barrel when it opens rings) takes what it touches; without it both buttons use selectContainment and the
        // secondary button keeps opening the ring on press.
        SelectRegion selectRegion = SelectRegion::Rectangle;
        bool selectTwoButton = true;
        SelectContainment selectContainment = SelectContainment::Inside;
        // The Select tool's scrub chip (docs/shell-plan.md S5): scrubKeys off never shows it, so its keys keep their commands; scrubHints is
        // what it shows (the part's name and each key's label, or the keys alone).
        bool scrubKeys = true;
        ScrubHints scrubHints = ScrubHints::Full;

        // Drawing
        double duplicateOffset = 10.0;   // edit.duplicate moves each copy this far right and down (document units, as the grid)
        double nudgeDistance = 1.0;      // an arrow key moves the selection this far with the Select tool (points; Shift ten times)
        // TC-16 (Drawing page, "Scaling a live shape changes its size"): a handle scale of a rect, ellipse, polygon or star in Local mode
        // writes its size parameters instead of its transform where the shape keeps its kind (ItemTransformSession::setScaleShapeSize).
        bool scaleShapeSize = false;
        bool pickThroughClear = false;   // a click on a transparent part of an image reaches what is behind it (DG-53)
        bool artboardsMoveArtwork = true;   // moving or duplicating an artboard takes the artwork whose middle is on it (EX-22)
        SnapOptions snap;   // the trace snaps: master switch and the individual ones (snap.guides, snap.grid and snap.gridSize are on the Drawing page)
        TraceLook traceLook;   // trace outline, perspective guide and snap marker colours, opacity and size
        bool toolDefaultsInDocument = false;
        int polygonSides = 5;   // the tool defaults kept per user (in the document instead when toolDefaultsInDocument)
        int starPoints = 5;
        // The other tool-option card values; always per user. cornerRadius: the Rectangle tool's next corner radius (document units);
        // polygonCornerRadius and starCornerRadius the Polygon and Star tools' (TC-15). starInner: the inner radius as a % of the outer.
        double cornerRadius = 0.0;
        double polygonCornerRadius = 0.0;
        double starCornerRadius = 0.0;
        int starInner = 50;
        int pencilSmoothing = 40;
        std::string pencilInputAsset;       // the input asset (node type) each freehand-family tool draws through; empty: none
        std::string paintbrushInputAsset;
        std::string scatterInputAsset;

        // Files
        bool autosave = true;
        int autosaveMinutes = 5;
        // What the steps to undo and redo may keep in memory; the oldest beyond it are dropped.
        static constexpr int kMinUndoMemory = 16;
        static constexpr int kMaxUndoMemory = 65536;
        int undoMemoryMegabytes = 512;
        std::string exportFolder;
        // A new document's author (docs/io-plan.md MD-1); empty by default, and then a new document has none.
        std::string defaultAuthor;

        // Script editor (the Python Script Editor panel)
        std::string editorFont;       // a face as newui names it (JetBrainsMono-Medium); empty: the first installed of the editor's preferred ones
        int editorFontSize = 14;
        int editorTabWidth = 4;       // spaces per indent level: what Tab inserts and Enter adds after a colon
        // Off by default: scripts run until they end or are cancelled. On, a script still running after scriptTimeoutSeconds is stopped
        // the way Cancel stops it.
        bool scriptTimeout = false;
        int scriptTimeoutSeconds = 60;
        // How long a `python` node may run before it is stopped (0: no limit). Unlike a script, a node runs while the canvas draws, so it has a
        // limit by default. Settings > Script editor > "Stop Python nodes after" (file key scriptEditor.pythonNodeSeconds).
        int pythonNodeSeconds = 10;
        // Only the colours the user changed, by syntax style name ("keyword", "string", ...; see pythonSyntaxStyles()), as 0xRRGGBB. Every
        // other style keeps the theme's colour.
        // Besides the syntax styles' names, "text" (the colour of everything not coloured) and "background" can be overridden too.
        std::map<std::string, std::uint32_t> editorColors;

        // State
        // The script the editor had open when the app closed (a full path; empty when it was untitled). Not a preference, so a page reset keeps it.
        std::string editorFile;
        // The scripts run from the Scripts menu or Run script..., newest first (full paths, at most kRecentScripts).
        static constexpr std::size_t kRecentScripts = 5;
        std::vector<std::string> recentScripts;
        // Puts `path` first in recentScripts (once), dropping the oldest past kRecentScripts.
        void addRecentScript(const std::string& path);
        // GD-14: the node types (and assets) last added by hand in the graph, newest first, once each, at most kRecentNodes; file group
        // graph, key recentNodes. Not a preference, so a page reset keeps it.
        static constexpr std::size_t kRecentNodes = 8;
        std::vector<std::string> recentNodes;
        // Puts `type` first in recentNodes (once), dropping the oldest past kRecentNodes.
        void addRecentNode(const std::string& type);
        // GD-16: the node browser shows icon tiles instead of the list and detail pane (the view it was last switched to); file group graph.
        bool nodeBrowserTiles = false;
        // GD-17: the node types (and assets) starred in the node browser, in the order they were starred; file group graph, key
        // favouriteNodes. Not a preference, so a page reset keeps it.
        std::vector<std::string> favouriteNodes;
        // TX-14: the font families last given to a text, newest first, at most kRecentFonts, and those starred in the font card, in the order they
        // were starred; file group fonts. Not preferences, so a page reset keeps them.
        static constexpr std::size_t kRecentFonts = 12;
        std::vector<std::string> recentFonts;
        std::vector<std::string> favouriteFonts;
        // Puts `family` first in recentFonts (once), dropping the oldest past kRecentFonts.
        void addRecentFont(const std::string& family);
        // How often each tool (by id) was chosen, leaning on recent use: the current tool button's list of the most used (docs/shell-plan.md S2).
        std::map<std::string, double> toolUsage;
        static constexpr double kToolUsageDecay = 0.98;
        // A choice of a tool: it gets 1 more and every other tool's count is multiplied by kToolUsageDecay (a count too small to matter goes).
        void useTool(const std::string& toolId);
        // The ids with the highest counts, the most used first (equal counts by id), at most `count` of them.
        std::vector<std::string> mostUsedTools(std::size_t count) const;
        // The fill and stroke the next shape a drawing tool makes gets (the colour button shows them with no shape selected; docs/shell-plan.md
        // S3); nullopt is none. File group nextShape, keys fill / stroke, each "#RRGGBBAA" or "none".
        std::optional<newui::Color> nextFill;
        std::optional<newui::Color> nextStroke = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
        // The look of the next shape (SketchDocument::addShape, addPath): nextFill and nextStroke, the stroke `strokeWidth` wide.
        SketchDocument::PathLook nextShapeLook(float strokeWidth = 1.0f) const;
        WindowPlacement window;
        DockArea docks[dockCount];
        std::vector<PanelState> panels;

        Settings();

        // Puts one page back to the defaults.
        void resetPage(SettingsPage page);

        // Whether the UI should be dark under this choice (FollowWindows asks the system).
        bool darkTheme() const;

        std::string toText() const;
        void fromText(const std::string& text);

        static std::string defaultPath();
        // The folder defaultPath() and everything kept beside the settings file lives in: <local app data>/curvy, unless setDataFolder()
        // named another ("" goes back to that).
        static std::string dataFolder();
        static void setDataFolder(const std::string& folder);
        static Settings load(const std::string& path);
        bool save(const std::string& path) const;
    };

}
