#include "curvy/ui/workspace/settingscontroller.h"

#include "curvy/ui/dialogs/settingsdialog.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "curvy/ui/workspace/scrubscontroller.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/document/tracelook.h"

#include <newui/fontmanager.h>
#include <newui/system.h>
#include <newui/themedata.h>
#include <newui/uicolormanager.h>
#include <newui/uiinputmanager.h>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace curvy {

    using namespace newui;

    SettingsController::SettingsController(Frame& frame, Settings& settings, RunLoop& loop, const std::string& path)
        : frame_(frame), settings_(settings), loop_(loop), path_(path) {
        // A script (curvy.set_ui_text_size) changes the scale directly: the setting follows, so the choice is saved like the dialog's.
        connect(FontManager::instance().onUiFontChanged, [this](FontManager&) {
            for (Settings::UiTextSize size : {Settings::UiTextSize::Small, Settings::UiTextSize::Medium, Settings::UiTextSize::Large}) {
                if (FontManager::uiScale() == Settings::uiScale(size) && size != settings_.uiTextSize) {
                    settings_.uiTextSize = size;
                    save();
                }
            }
            return SyncReturn(SyncReturn::Ignored);
        });
    }

    void SettingsController::applyTheme(bool dark) {
        // The mode first, then the roles the .theme file does not carry; the rest comes from Resources/Themes/{dark,light}.theme.
        const Theme& theme = dark ? Theme::dark() : Theme::light();
        Theme::setCurrent(theme);
        UIColorManager::setDarkModeOverride(dark);
        const std::pair<UIColorRole, std::uint32_t> roles[] = {
            {UIColorRole::WindowBackground, theme.bgApp},
            {UIColorRole::ControlBackground, theme.bgSurface},
            {UIColorRole::TitleBackground, theme.slot},
            {UIColorRole::ContentBackground, theme.bgCanvas},
            {UIColorRole::ControlBorder, theme.border},
            {UIColorRole::WindowText, theme.textPrimary},
            {UIColorRole::ControlText, theme.textPrimary},
            {UIColorRole::MutedText, theme.textMuted},
            {UIColorRole::IconColor, theme.iconNeutral},
            {UIColorRole::DimensionColor, theme.dimension},
            {UIColorRole::HighlightBackground, theme.accent},
            {UIColorRole::HighlightText, theme.onAccent},
            {UIColorRole::LinkHoverText, theme.accentHover},
        };
        for (const auto& [role, rgb] : roles) {
            UIColorManager::setColorOverride(role, Color(rgb, false));
        }
        ThemeData::instance().reloadForCurrentMode();
        UIColorManager::instance().notifyThemeChanged();   // every window's views take the new roles
    }

    void SettingsController::applyContentBackground() {
        const Theme& theme = Theme::current();
        UIColorManager::setColorOverride(UIColorRole::ContentBackground, Color(settings_.canvasFollowsTheme ? theme.bgCanvas : settings_.canvasBackground, false));
        UIColorManager::instance().notifyThemeChanged();
    }

    void SettingsController::setDarkTheme(bool dark) {
        applyTheme(dark);
        settings_.theme = dark ? Settings::ThemeChoice::Dark : Settings::ThemeChoice::Light;
        save();
        applyContentBackground();
    }

    void SettingsController::apply(const Settings& settings) {
        const bool dark = settings.darkTheme();
        const bool themeChanged = dark != Theme::current().isDark;
        settings_ = settings;
        TraceLook::setCurrent(settings_.traceLook);
        FontManager::setUiScale(settings_.uiScale());   // live: the open views relayout through FontManager::onUiFontChanged
        if (themeChanged) {
            applyTheme(dark);
        }
        applyContentBackground();
        onApplied(*this);
    }

    bool SettingsController::runDialog(CommandsController& commands, WorkspaceModel& model, RingsController* rings, ScrubsController* scrubs) {
        const ActionContextTree contexts = UIInputManager::instance().contexts();
        const settingsdialog::Keyboard keyboard{commands.registry(), commands.keyMap(), contexts,
                                                [&commands](const KeyMap& keys) { commands.applyKeyMap(keys); }};
        RingSet ringsInUse = rings != nullptr ? rings->rings() : RingSet();
        const settingsdialog::Rings ringPage{commands.registry(), ringsInUse, [rings](const RingSet& set) { rings->useRings(set); },
                                             [rings] { rings->openDesigner(); }};
        std::optional<ScrubSet> scrubsInUse;
        std::optional<settingsdialog::Scrubs> scrubPage;
        if (scrubs != nullptr) {
            scrubsInUse.emplace(scrubs->scrubs());
            scrubPage.emplace(settingsdialog::Scrubs{*scrubsInUse, [scrubs](const ScrubSet& set) { scrubs->useScrubs(set); },
                                                     [scrubs] { scrubs->openScrubDesigner(); }});
        }
        if (!settingsdialog::run(frame_, settings_, [this](const Settings& settings) { apply(settings); }, &keyboard,
                                 rings != nullptr ? &ringPage : nullptr, scrubPage ? &*scrubPage : nullptr)) {
            return false;
        }
        apply(settings_);
        save();
        commands.saveKeyMap();
        model.say("Settings saved");
        return true;
    }

    void SettingsController::save() const {
        if (!path_.empty()) {
            settings_.save(path_);
        }
    }

    void SettingsController::restoreWindow() {
        const Settings::WindowPlacement& placed = settings_.window;
        if (!placed.known()) {
            return;
        }
        int x = placed.x, y = placed.y, width = placed.width, height = placed.height;
        const Rect where{float(x), float(y), float(width), float(height)};
        const std::vector<Screen> attached = screens();
        const auto its = std::find_if(attached.begin(), attached.end(), [&placed](const Screen& screen) { return screen.name == placed.monitor; });
        if (!placed.monitor.empty() && its != attached.end()) {
            // The screen it was on is still there: the window stays on it, moved in (and shrunk to fit) when that screen has changed since.
            const Rect& work = its->workArea;
            if (!where.intersects(work)) {
                const int workWidth = int(work.width()), workHeight = int(work.height());
                width = width < workWidth ? width : workWidth;
                height = height < workHeight ? height : workHeight;
                x = int(work.left()) + (workWidth - width) / 2;
                y = int(work.top()) + (workHeight - height) / 2;
            }
        } else if (std::none_of(attached.begin(), attached.end(), [&where](const Screen& screen) { return screen.bounds.intersects(where); })) {
            return;   // that screen is gone and nothing else holds the window
        }
        frame_.setBounds(Rect(float(x), float(y), float(width), float(height)));
        if (placed.maximized) {
            loop_.post([&frame = frame_]() { frame.maximize(); });   // the window exists once the loop runs
        }
    }

    void SettingsController::saveWindow() {
        if (frame_.frameHandle() == nullptr) {
            return;
        }
        const Rect rect = frame_.normalRect();
        Settings::WindowPlacement placed;
        placed.x = int(rect.left());
        placed.y = int(rect.top());
        placed.width = int(rect.width());
        placed.height = int(rect.height());
        placed.maximized = frame_.isMaximized();
        placed.monitor = frame_.screenName();
        onSavingWindow(*this);
        if (placed.known()) {
            settings_.window = placed;
            save();
        }
    }

    void SettingsController::registerDialogCommand(CommandsController& commands, WorkspaceModel& model, RingsController* rings,
                                                   ScrubsController* scrubs) {
        commands.add(*this, "dialog.settings", "Settings...", "File", [this, &commands, &model, rings, scrubs] { runDialog(commands, model, rings, scrubs); });
    }

    void SettingsController::registerThemeCommand(CommandsController& commands, WorkspaceModel& model) {
        commands.add(*this, "view.theme", "Toggle dark / light theme", "View", [this, &model] {
            setDarkTheme(!Theme::current().isDark);
            model.say(Theme::current().isDark ? "Dark theme" : "Light theme");
        }).allowedWhileBusy = true;
    }

}
