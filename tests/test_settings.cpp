#include "curvy/services/settings.h"

#include "testsupport.h"

#include <filesystem>
#include <fstream>

using curvy::Settings;

namespace {

    Settings everythingChanged() {
        Settings changed;
        changed.theme = Settings::ThemeChoice::FollowWindows;
        changed.canvasBackground = 0x123456;
        changed.canvasFollowsTheme = false;
        changed.propertyTextSize = 14;
        changed.uiTextSize = Settings::UiTextSize::Large;
        changed.viewRenderer = Settings::ViewRenderer::Bits8;
        changed.rulersVisible = true;
        changed.showDimensions = true;
        changed.showKerning = true;
        changed.simplifyTolerance = 2.5;
        changed.simplifyCornerAngle = 45.0;
        changed.showTypeGuides = true;
        changed.hintsFade = false;
        changed.recentLength = 25;
        changed.topBarMiddle = Settings::MiddleMode::PathAndSearch;
        changed.scrubAxis = Settings::ScrubAxis::Vertical;
        changed.scrubSensitivity = 150;
        changed.spaceTapMs = 450;
        changed.barrelButton = Settings::PenButton::Pan;
        changed.eraserEnd = Settings::EraserAction::Undo;
        changed.gridVisible = true;
        changed.duplicateOffset = -4.5;
        changed.nudgeDistance = 2.5;
        changed.scaleShapeSize = true;
        changed.pickThroughClear = true;
        changed.artboardsMoveArtwork = false;
        changed.snap ={false, false, false, true, false, false, false, true, false, false, true, true, 12.5};
        changed.traceLook.lineColor = 0x112233;
        changed.traceLook.lineOpacity = 0.5;
        changed.traceLook.guideColor = 0x445566;
        changed.traceLook.guideOpacity = 0.25;
        changed.traceLook.snapColor = 0x778899;
        changed.traceLook.snapSize = 9.0;
        changed.toolDefaultsInDocument = true;
        changed.polygonSides = 7;
        changed.starPoints = 9;
        changed.cornerRadius = 30.5;
        changed.polygonCornerRadius = 4.5;
        changed.starCornerRadius = 2.25;
        changed.starInner = 35;
        changed.pencilSmoothing = 80;
        changed.pencilInputAsset = "inputPressureCurve";
        changed.paintbrushInputAsset = "inputSpeedToWidth";
        changed.scatterInputAsset = "inputWobbleWidth";
        changed.autosave = false;
        changed.autosaveMinutes = 15;
        changed.undoMemoryMegabytes = 64;
        changed.exportFolder = "D:/exports";
        changed.editorFont = "Hack-Regular";
        changed.editorFontSize = 16;
        changed.editorTabWidth = 2;
        changed.scriptTimeout = true;
        changed.scriptTimeoutSeconds = 120;
        changed.pythonNodeSeconds = 0;
        changed.editorColors = {{"keyword", 0xFF8800}, {"string", 0x00AA55}, {"text", 0xE0E0E0}, {"background", 0x101820}};
        changed.editorFile = "D:/scripts/my script.py";
        changed.window = {-1200, 80, 1100, 700, true, "\\\\.\\DISPLAY2"};
        changed.docks[0] = {90.0f, false};
        changed.docks[1] = {220.0f, true};
        changed.docks[2] = {300.0f, false};
        return changed;
    }
}

TEST(SettingsFile, AMissingFileGivesTheDefaults) {
    const auto file = curvytest::tempFile("curvy_test_missing.json5");
    std::filesystem::remove(file);
    const Settings loaded = Settings::load(file.u8string());
    EXPECT_EQ(Settings::ThemeChoice::Dark, loaded.theme);
    EXPECT_FALSE(loaded.window.known());
    EXPECT_FALSE(loaded.rulersVisible);
    EXPECT_FALSE(loaded.showDimensions);
    EXPECT_EQ(Settings::MiddleMode::RecentDocuments, loaded.topBarMiddle);
    EXPECT_FALSE(loaded.docks[1].collapsed) << "the left dock, with the toolbox, shows";
    EXPECT_TRUE(loaded.docks[2].collapsed);
}

TEST(SettingsFile, EverySettingRoundTrips) {
    const auto file = curvytest::tempFile("curvy_test_settings.json5");
    std::filesystem::remove(file);
    const Settings changed = everythingChanged();
    ASSERT_TRUE(changed.save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);

    EXPECT_EQ(changed.theme, back.theme);
    EXPECT_EQ(0x123456u, back.canvasBackground);
    EXPECT_FALSE(back.canvasFollowsTheme);
    EXPECT_EQ(14, back.propertyTextSize);
    EXPECT_EQ(Settings::UiTextSize::Large, back.uiTextSize);
    EXPECT_EQ(Settings::ViewRenderer::Bits8, back.viewRenderer);
    EXPECT_TRUE(back.rulersVisible);
    EXPECT_TRUE(back.showDimensions);
    EXPECT_TRUE(back.showKerning);
    EXPECT_DOUBLE_EQ(2.5, back.simplifyTolerance);
    EXPECT_DOUBLE_EQ(45.0, back.simplifyCornerAngle);
    EXPECT_TRUE(back.showTypeGuides);
    EXPECT_FALSE(back.hintsFade);
    EXPECT_EQ(25, back.recentLength);
    EXPECT_EQ(Settings::MiddleMode::PathAndSearch, back.topBarMiddle);
    EXPECT_EQ(Settings::ScrubAxis::Vertical, back.scrubAxis);
    EXPECT_EQ(150, back.scrubSensitivity);
    EXPECT_EQ(450, back.spaceTapMs);
    EXPECT_EQ(Settings::PenButton::Pan, back.barrelButton);
    EXPECT_EQ(Settings::EraserAction::Undo, back.eraserEnd);
    EXPECT_TRUE(back.gridVisible);
    EXPECT_TRUE(back.snap.grid);
    EXPECT_EQ(12.5, back.snap.gridSize);
    EXPECT_EQ(-4.5, back.duplicateOffset);
    EXPECT_EQ(2.5, back.nudgeDistance);
    EXPECT_TRUE(back.scaleShapeSize);
    EXPECT_TRUE(back.pickThroughClear);
    EXPECT_FALSE(Settings().scaleShapeSize) << "off by default";
    EXPECT_FALSE(back.artboardsMoveArtwork);
    EXPECT_TRUE(Settings().artboardsMoveArtwork) << "on by default";
    EXPECT_FALSE(back.snap.enabled);
    EXPECT_FALSE(back.snap.points);
    EXPECT_FALSE(back.snap.edges);
    EXPECT_TRUE(back.snap.crossings);
    EXPECT_FALSE(back.snap.guides);
    EXPECT_FALSE(back.snap.artboards);
    EXPECT_FALSE(back.snap.lineUp);
    EXPECT_FALSE(back.snap.artwork);
    EXPECT_FALSE(back.snap.smartGuides);
    EXPECT_TRUE(back.snap.lockedArtwork);
    EXPECT_TRUE(back.snap.perspective);
    EXPECT_EQ(0x112233u, back.traceLook.lineColor);
    EXPECT_EQ(0.5, back.traceLook.lineOpacity);
    EXPECT_EQ(0x445566u, back.traceLook.guideColor);
    EXPECT_EQ(0.25, back.traceLook.guideOpacity);
    EXPECT_EQ(0x778899u, back.traceLook.snapColor);
    EXPECT_EQ(9.0, back.traceLook.snapSize);
    EXPECT_TRUE(back.toolDefaultsInDocument);
    EXPECT_EQ(7, back.polygonSides);
    EXPECT_EQ(9, back.starPoints);
    EXPECT_EQ(30.5, back.cornerRadius);
    EXPECT_EQ(4.5, back.polygonCornerRadius);
    EXPECT_EQ(2.25, back.starCornerRadius);
    EXPECT_EQ(35, back.starInner);
    EXPECT_EQ(80, back.pencilSmoothing);
    EXPECT_EQ("inputPressureCurve", back.pencilInputAsset);
    EXPECT_EQ("inputSpeedToWidth", back.paintbrushInputAsset);
    EXPECT_EQ("inputWobbleWidth", back.scatterInputAsset);
    EXPECT_FALSE(back.autosave);
    EXPECT_EQ(15, back.autosaveMinutes);
    EXPECT_EQ(64, back.undoMemoryMegabytes);
    EXPECT_EQ("D:/exports", back.exportFolder);
    EXPECT_EQ("Hack-Regular", back.editorFont);
    EXPECT_EQ(16, back.editorFontSize);
    EXPECT_EQ(2, back.editorTabWidth);
    EXPECT_TRUE(back.scriptTimeout);
    EXPECT_EQ(120, back.scriptTimeoutSeconds);
    EXPECT_EQ(0, back.pythonNodeSeconds) << "0 (no limit) survives the file";
    EXPECT_EQ(changed.editorColors, back.editorColors);
    EXPECT_EQ("D:/scripts/my script.py", back.editorFile);
}

TEST(SettingsFile, TheWindowRoundTripsWithItsScreen) {
    const auto file = curvytest::tempFile("curvy_test_window.json5");
    std::filesystem::remove(file);
    ASSERT_TRUE(everythingChanged().save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);

    EXPECT_EQ(-1200, back.window.x) << "a negative x is a screen to the left";
    EXPECT_EQ(80, back.window.y);
    EXPECT_EQ(1100, back.window.width);
    EXPECT_EQ(700, back.window.height);
    EXPECT_TRUE(back.window.maximized);
    EXPECT_EQ("\\\\.\\DISPLAY2", back.window.monitor);
}

TEST(SettingsFile, TheDockAreasRoundTrip) {
    const auto file = curvytest::tempFile("curvy_test_docks.json5");
    std::filesystem::remove(file);
    ASSERT_TRUE(everythingChanged().save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);

    EXPECT_EQ(90.0f, back.docks[0].size);
    EXPECT_FALSE(back.docks[0].collapsed);
    EXPECT_TRUE(back.docks[1].collapsed);
    EXPECT_EQ(300.0f, back.docks[2].size);
    EXPECT_FALSE(back.docks[2].collapsed);
}

TEST(SettingsFile, aToolChoiceAddsOneAndTheOthersFadeSoTheListFollowsRecentHabits) {
    Settings settings;
    EXPECT_TRUE(settings.mostUsedTools(8).empty());
    settings.useTool("select");
    settings.useTool("select");
    settings.useTool("pencil");
    EXPECT_DOUBLE_EQ(2.0 * Settings::kToolUsageDecay, settings.toolUsage["select"]);
    EXPECT_DOUBLE_EQ(1.0, settings.toolUsage["pencil"]);
    EXPECT_EQ((std::vector<std::string>{"select", "pencil"}), settings.mostUsedTools(8));
    EXPECT_EQ((std::vector<std::string>{"select"}), settings.mostUsedTools(1));

    for (int i = 0; i < 3; ++i) {
        settings.useTool("pencil");
    }
    EXPECT_EQ("pencil", settings.mostUsedTools(8).front()) << "recent use wins over older";

    settings.useTool("dimension");
    for (int i = 0; i < 300; ++i) {
        settings.useTool("select");
    }
    EXPECT_EQ(0u, settings.toolUsage.count("dimension")) << "a tool not used for long is forgotten";
}

TEST(SettingsFile, theToolUsageRoundTripsAndBadValuesAreSkipped) {
    const auto file = curvytest::tempFile("curvy_test_toolusage.json5");
    std::filesystem::remove(file);
    Settings settings;
    settings.useTool("select");
    settings.useTool("paintbrush");
    ASSERT_TRUE(settings.save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);
    EXPECT_EQ(settings.toolUsage, back.toolUsage);

    Settings bad;
    bad.fromText("{ toolUsage: { select: 3, pencil: 'lots', zoom: -1 } }");
    EXPECT_EQ((std::map<std::string, double>{{"select", 3.0}}), bad.toolUsage);
}

TEST(SettingsFile, UnknownAndOutOfRangeValuesAreSkipped) {
    Settings bad;
    bad.fromText("{ appearance: { theme: 'neon', canvasBackground: 'red', propertyTextSize: 99, uiTextSize: 'huge' }, pen: { spaceTapMs: 5 }, "
                 "window: { x: 10, y: 10, width: 5, height: 5 }, docks: { left: { size: 10, collapsed: 'yes' } } }");
    EXPECT_EQ(Settings::ThemeChoice::Dark, bad.theme);
    EXPECT_EQ(0x2A2A2Au, bad.canvasBackground);
    EXPECT_EQ(11, bad.propertyTextSize);
    EXPECT_EQ(Settings::UiTextSize::Medium, bad.uiTextSize);
    EXPECT_EQ(300, bad.spaceTapMs);
    EXPECT_FALSE(bad.window.known()) << "a tiny window is skipped";
    EXPECT_EQ(220.0f, bad.docks[1].size) << "a tiny dock size is skipped";
    EXPECT_FALSE(bad.docks[1].collapsed) << "a flag that is not one keeps the default";
}

TEST(SettingsFile, theScriptEditorDefaultsAreAutomaticFontFourSpacesAndNoColourOverrides) {
    const Settings defaults;
    EXPECT_TRUE(defaults.editorFont.empty());
    EXPECT_EQ(14, defaults.editorFontSize);
    EXPECT_EQ(4, defaults.editorTabWidth);
    EXPECT_TRUE(defaults.editorColors.empty());
    EXPECT_FALSE(defaults.scriptTimeout) << "scripts run until they end unless the user opts in";
    EXPECT_EQ(60, defaults.scriptTimeoutSeconds);
    EXPECT_EQ(10, defaults.pythonNodeSeconds) << "a python node runs while the canvas draws, so it has a limit unless the user lifts it";
}

TEST(SettingsFile, badScriptEditorValuesAreSkipped) {
    Settings bad;
    bad.fromText("{ scriptEditor: { fontSize: 500, tabWidth: 0, scriptTimeoutSeconds: 0, colors: { keyword: '#FF0000', string: 'red', comment: '#12', number: 5 } } }");
    EXPECT_EQ(60, bad.scriptTimeoutSeconds);
    EXPECT_EQ(14, bad.editorFontSize);
    EXPECT_EQ(4, bad.editorTabWidth);
    ASSERT_EQ(1u, bad.editorColors.size()) << "only the well-formed #RRGGBB colour is kept";
    EXPECT_EQ(0xFF0000u, bad.editorColors.at("keyword"));
}

TEST(SettingsFile, resettingTheScriptEditorPageLeavesTheRestAlone) {
    Settings reset = everythingChanged();
    reset.resetPage(curvy::SettingsPage::ScriptEditor);
    EXPECT_TRUE(reset.editorFont.empty());
    EXPECT_EQ(14, reset.editorFontSize);
    EXPECT_EQ(4, reset.editorTabWidth);
    EXPECT_FALSE(reset.scriptTimeout);
    EXPECT_EQ(60, reset.scriptTimeoutSeconds);
    EXPECT_TRUE(reset.editorColors.empty());
    EXPECT_EQ(450, reset.spaceTapMs);
    EXPECT_EQ("D:/scripts/my script.py", reset.editorFile) << "the open file is state, not a preference: a page reset keeps it";
}

TEST(SettingsFile, ADamagedFileChangesNothing) {
    Settings broken;
    broken.fromText("{ appearance: { theme: 'light' ");
    EXPECT_EQ(Settings::ThemeChoice::Dark, broken.theme);
}

TEST(SettingsFile, ResettingAPagePutsBackOnlyThatPage) {
    Settings reset = everythingChanged();
    reset.resetPage(curvy::SettingsPage::Pen);
    EXPECT_EQ(300, reset.spaceTapMs);
    EXPECT_EQ(Settings::ThemeChoice::FollowWindows, reset.theme);
    EXPECT_EQ(Settings::MiddleMode::PathAndSearch, reset.topBarMiddle);
    reset.resetPage(curvy::SettingsPage::Workspace);
    EXPECT_EQ(Settings::MiddleMode::RecentDocuments, reset.topBarMiddle);
}

TEST(SettingsFile, theOldBodyHeightOfEveryPanelIsIgnoredSoAPanelsOwnPreferredHeightIsUsed) {
    const std::string text = R"({ panels: { document: { collapsed: false, bodyHeight: 120 }, transform: { userBodyHeight: 260 } } })";
    Settings back;
    back.fromText(text);
    ASSERT_EQ(2u, back.panels.size());
    for (const auto& panel : back.panels) {
        if (panel.id == "document") {
            EXPECT_FLOAT_EQ(0.0f, panel.bodyHeight) << "a height nobody chose was saved under the old name, and must not override the panel";
        } else {
            EXPECT_FLOAT_EQ(260.0f, panel.bodyHeight) << "a height the user dragged is kept";
        }
    }
}

TEST(SettingsFile, PanelStatesRoundTripInOrder) {
    Settings changed;
    changed.panels = {{"zeta", true, false, false, 0.0f, 0.0f, 0.0f}, {"alpha", false, true, true, 310.0f, -20.0f, 180.0f}};
    Settings back;
    back.fromText(changed.toText());
    ASSERT_EQ(2u, back.panels.size());
    EXPECT_EQ("zeta", back.panels[0].id);
    EXPECT_TRUE(back.panels[0].collapsed);
    EXPECT_EQ("alpha", back.panels[1].id);
    EXPECT_TRUE(back.panels[1].userHidden);
    EXPECT_TRUE(back.panels[1].floating);
    EXPECT_FLOAT_EQ(310.0f, back.panels[1].floatX);
    EXPECT_FLOAT_EQ(-20.0f, back.panels[1].floatY);
    EXPECT_FLOAT_EQ(180.0f, back.panels[1].bodyHeight);
}

TEST(Settings, theUnitsPageResetsOnlyTheDefaultUnits) {
    curvy::Settings changed;
    changed.defaultUnits = curvy::DocumentUnits{curvy::LengthUnit::Millimeters, curvy::AngleUnit::Radians};
    changed.rulersVisible = true;
    changed.resetPage(curvy::SettingsPage::Units);
    EXPECT_EQ(curvy::DocumentUnits(), changed.defaultUnits);
    EXPECT_TRUE(changed.rulersVisible) << "the rulers toggle belongs to the Workspace page";
}

TEST(SettingsFile, recentScriptsKeepTheNewestFirstOnceEachAndRoundTrip) {
    Settings settings;
    for (int i = 0; i < 7; ++i) {
        settings.addRecentScript("C:/scripts/s" + std::to_string(i) + ".py");
    }
    settings.addRecentScript("C:/scripts/s3.py");
    settings.addRecentScript("");
    const std::vector<std::string> expected = {"C:/scripts/s3.py", "C:/scripts/s6.py", "C:/scripts/s5.py", "C:/scripts/s4.py", "C:/scripts/s2.py"};
    EXPECT_EQ(expected, settings.recentScripts) << "s3 moved to the front, not repeated; the oldest fell off past five";

    const auto file = curvytest::tempFile("curvy_test_recent_scripts.json5");
    std::filesystem::remove(file);
    ASSERT_TRUE(settings.save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);
    EXPECT_EQ(expected, back.recentScripts);
}

TEST(SettingsFile, recentDocumentsKeepTheNewestFirstOnceEachUpToTheRecentLengthAndRoundTrip) {
    Settings settings;
    settings.recentLength = 3;
    for (int i = 0; i < 5; ++i) {
        settings.addRecentDocument("C:/art/d" + std::to_string(i) + ".curvy");
    }
    settings.addRecentDocument("C:/art/d3.curvy");
    settings.addRecentDocument("");
    const std::vector<std::string> expected = {"C:/art/d3.curvy", "C:/art/d4.curvy", "C:/art/d2.curvy"};
    EXPECT_EQ(expected, settings.recentDocuments);

    const auto file = curvytest::tempFile("curvy_test_recent_documents.json5");
    std::filesystem::remove(file);
    ASSERT_TRUE(settings.save(file.u8string()));
    const Settings back = Settings::load(file.u8string());
    std::filesystem::remove(file);
    EXPECT_EQ(expected, back.recentDocuments);

    Settings reset = back;
    reset.resetPage(curvy::SettingsPage::Workspace);
    EXPECT_EQ(expected, reset.recentDocuments) << "a list, not a preference: the Workspace page's reset keeps it";
    EXPECT_EQ(10, reset.recentLength);
}

TEST(SettingsFile, theRecentDocumentsShownDropTheFilesThatAreGoneAndThosePastALoweredLength) {
    const auto kept = curvytest::tempFile("curvy_test_recent_kept.curvy");
    const auto other = curvytest::tempFile("curvy_test_recent_other.curvy");
    const auto gone = curvytest::tempFile("curvy_test_recent_gone.curvy");
    std::filesystem::remove(gone);
    std::ofstream(kept) << "{}";
    std::ofstream(other) << "{}";
    Settings settings;
    settings.addRecentDocument(other.u8string());
    settings.addRecentDocument(gone.u8string());
    settings.addRecentDocument(kept.u8string());
    bool changed = false;
    EXPECT_EQ((std::vector<std::string>{kept.u8string(), other.u8string()}), settings.existingRecentDocuments(&changed));
    EXPECT_TRUE(changed);
    EXPECT_EQ(2u, settings.recentDocuments.size()) << "dropped from the list itself";
    settings.existingRecentDocuments(&changed);
    EXPECT_FALSE(changed);
    settings.recentLength = 1;
    EXPECT_EQ(std::vector<std::string>{kept.u8string()}, settings.existingRecentDocuments(&changed));
    EXPECT_TRUE(changed);
    std::filesystem::remove(kept);
    std::filesystem::remove(other);
}
