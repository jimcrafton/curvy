#include "testsupport.h"

#include "curvy/ui/workspace/theme.h"

using curvytest::WorkspaceTest;

TEST_F(WorkspaceTest, StartsWithNothingOpen) {
    EXPECT_FALSE(window().workspace().documentOpen());
    EXPECT_EQ(nullptr, window().canvas().document()) << "the canvas shows no page at start";
}

TEST_F(WorkspaceTest, TheNewRingStartsADocument) {
    window().openRing(false);
    ASSERT_TRUE(window().menu().isOpen());
    EXPECT_EQ("New", window().menu().ring().title);
    EXPECT_TRUE(window().menu().handleKey("2")) << "slot key 2 is taken";
    EXPECT_TRUE(window().workspace().documentOpen());
    EXPECT_EQ(&window().document(), window().canvas().document());
    EXPECT_EQ("A4", window().document().name());
    EXPECT_EQ(595.0f, window().document().pageWidth());
    EXPECT_EQ(842.0f, window().document().pageHeight());
    EXPECT_FALSE(window().menu().isOpen());
}

TEST_F(WorkspaceTest, TheDocumentRingLeadsBackToTheNewRingAndReplacesTheDocument) {
    window().newDocument("A4", 595.0f, 842.0f);
    window().openRing(false);
    ASSERT_TRUE(window().menu().isOpen());
    EXPECT_EQ("Document", window().menu().ring().title);
    window().runCommand("ring.new");
    ASSERT_TRUE(window().menu().isOpen());
    EXPECT_EQ("New", window().menu().ring().title);
    EXPECT_TRUE(window().menu().handleKey("3"));
    EXPECT_EQ("Full HD", window().document().name());
    EXPECT_EQ(1920.0f, window().document().pageWidth());
}

TEST_F(WorkspaceTest, TheBarsAndPanelsUseTheirControlSizesAndTheUiFont) {
    using newui::ControlSize;
    using newui::FontManager;
    window().runCommand("view.timeline");
    frame_.rootView().updateLayout();
    newui::View& root = frame_.rootView();
    const auto view = [&root](const char* name) -> newui::View& {
        newui::View* found = root.findView(name);
        EXPECT_NE(found, nullptr) << name;
        return *found;
    };

    EXPECT_EQ(view("topBar").effectiveControlSize(), ControlSize::Regular);
    EXPECT_EQ(view("hintKeys").effectiveControlSize(), ControlSize::Mini);
    EXPECT_TRUE(view("hintKeys").style().font().isAutomatic()) << "the files no longer name Segoe UI";
    EXPECT_FLOAT_EQ(view("hintKeys").style().resolvedFont().size(), FontManager::uiFontSize(ControlSize::Mini));

    EXPECT_EQ(view("timelineBox").effectiveControlSize(), ControlSize::Regular) << "the timeline spans the bottom area, not a dock";
    EXPECT_EQ(view("panelBody").effectiveControlSize(), ControlSize::Small) << "dock panel bodies";
    newui::View& play = view("timelinePlay");
    EXPECT_EQ(play.effectiveControlSize(), ControlSize::Mini) << "the timeline bar";
    EXPECT_FLOAT_EQ(play.desiredSize().height, FontManager::uiFont(ControlSize::Mini).controlHeight(ControlSize::Mini));
    EXPECT_FLOAT_EQ(view("panelTitle").style().resolvedFont().size(), FontManager::uiFontSize(ControlSize::Mini)) << "dock captions";

    auto* assetRows = dynamic_cast<newui::ListView*>(window().assetPanel().findView("assetRows"));
    ASSERT_NE(assetRows, nullptr);
    EXPECT_EQ(assetRows->rowHeight(), 0.0f) << "automatic";
    EXPECT_FLOAT_EQ(assetRows->resolvedRowHeight(), FontManager::uiControlHeight(ControlSize::Mini)) << "the asset list is Mini";

    const float before = view("hintKeys").style().resolvedFont().size();
    FontManager::setUiScale(1.5f);
    EXPECT_GT(view("hintKeys").style().resolvedFont().size(), before) << "the text size setting reaches the loaded views";
    FontManager::setUiScale(1.0f);
}

TEST_F(WorkspaceTest, TheBarsAndLabelsFollowTheThemeWithoutAnyRestyleCall) {
    const auto background = [this](const char* name) {
        return frame_.rootView().findView(name)->style().backgroundFill().color();
    };
    const auto text = [this](const char* name) {
        return dynamic_cast<newui::LabelStyle&>(frame_.rootView().findView(name)->style()).textColor();
    };
    for (bool dark : {false, true}) {
        window().setDarkTheme(dark);
        const curvy::Theme& theme = curvy::Theme::current();
        EXPECT_EQ(background("topBar"), newui::Color(theme.bgSurface, false)) << dark;
        EXPECT_EQ(background("hintBar"), newui::Color(theme.bgSurface, false)) << dark;
        EXPECT_EQ(frame_.rootView().style().backgroundFill().color(), newui::Color(theme.bgApp, false)) << dark;
        EXPECT_EQ(text("hintKeys"), newui::Color(theme.textMuted, false)) << dark;
        EXPECT_EQ(text("documentName"), newui::Color(theme.textMuted, false)) << dark;
        auto* logo = dynamic_cast<newui::ToolbarButton*>(frame_.rootView().findView("appLogo"));
        ASSERT_NE(nullptr, logo);
        EXPECT_EQ("HighlightBackground", logo->textRole()) << "the accent colour, from the theme";
        EXPECT_EQ(newui::UIColorManager::colorFor(newui::UIColorRole::ContentBackground), newui::Color(theme.bgCanvas, false)) << dark;
    }
}
