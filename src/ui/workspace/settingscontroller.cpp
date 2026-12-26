#include "curvy/ui/workspace/settingscontroller.h"

#include "curvy/ui/dialogs/settingsdialog.h"
#include "curvy/ui/workspace/ringscontroller.h"
#include "curvy/ui/workspace/scrubscontroller.h"
#include "curvy/ui/workspace/theme.h"
#include "curvy/document/tracelook.h"

#include <newui/fontmanager.h>
#include <newui/themedata.h>
#include <newui/uicolormanager.h>
#include <newui/uiinputmanager.h>
#include <newui/win32/nativehandles.h>

#include <optional>
#include <utility>

namespace curvy {

    using namespace newui;

    namespace {

        struct MonitorSearch {
            const std::string* name;
            MONITORINFOEXW* found;
            bool hit;
        };

        BOOL CALLBACK checkMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
            auto* search = reinterpret_cast<MonitorSearch*>(data);
            MONITORINFOEXW info = {};
            info.cbSize = sizeof(info);
            if (!::GetMonitorInfoW(monitor, &info)) {
                return TRUE;
            }
            std::string device;
            for (const wchar_t* c = info.szDevice; *c != 0; ++c) {
                device.push_back(char(*c));
            }
            if (device == *search->name) {
                *search->found = info;
                search->hit = true;
                return FALSE;
            }
            return TRUE;
        }

        // The screen with this device name, when it is still attached.
        bool monitorNamed(const std::string& name, MONITORINFOEXW& out) {
            MonitorSearch search{&name, &out, false};
            ::EnumDisplayMonitors(nullptr, nullptr, checkMonitor, reinterpret_cast<LPARAM>(&search));
            return search.hit;
        }

    }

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
        const RECT where = {x, y, x + width, y + height};
        MONITORINFOEXW screen = {};
        if (!placed.monitor.empty() && monitorNamed(placed.monitor, screen)) {
            // The screen it was on is still there: the window stays on it, moved in (and shrunk to fit) when that screen has changed since.
            RECT overlap = {};
            if (!::IntersectRect(&overlap, &where, &screen.rcWork)) {
                const int workWidth = screen.rcWork.right - screen.rcWork.left, workHeight = screen.rcWork.bottom - screen.rcWork.top;
                width = width < workWidth ? width : workWidth;
                height = height < workHeight ? height : workHeight;
                x = screen.rcWork.left + (workWidth - width) / 2;
                y = screen.rcWork.top + (workHeight - height) / 2;
            }
        } else if (MonitorFromRect(&where, MONITOR_DEFAULTTONULL) == nullptr) {
            return;   // that screen is gone and nothing else holds the window
        }
        frame_.setBounds(Rect(float(x), float(y), float(width), float(height)));
        if (placed.maximized) {
            loop_.post([&frame = frame_]() {
                if (HWND handle = win32::toHWND(frame.frameHandle())) {
                    ::ShowWindow(handle, SW_MAXIMIZE);   // the window exists once the loop runs
                }
            });
        }
    }

    void SettingsController::saveWindow() {
        HWND handle = win32::toHWND(frame_.frameHandle());
        WINDOWPLACEMENT placement = {};
        placement.length = sizeof(placement);
        if (handle == nullptr || !::GetWindowPlacement(handle, &placement)) {
            return;
        }
        Settings::WindowPlacement placed;
        RECT rect = {};
        if (placement.showCmd == SW_SHOWNORMAL && ::GetWindowRect(handle, &rect)) {
            placed.x = rect.left;
            placed.y = rect.top;
            placed.width = rect.right - rect.left;
            placed.height = rect.bottom - rect.top;
        } else {
            // Maximized or minimized: the normal rectangle is in workspace coordinates, relative to the primary work area.
            RECT work = {};
            ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            rect = placement.rcNormalPosition;
            placed.x = rect.left + work.left;
            placed.y = rect.top + work.top;
            placed.width = rect.right - rect.left;
            placed.height = rect.bottom - rect.top;
        }
        placed.maximized = placement.showCmd == SW_SHOWMAXIMIZED || (placement.showCmd == SW_SHOWMINIMIZED && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0);
        MONITORINFOEXW screen = {};
        screen.cbSize = sizeof(screen);
        if (::GetMonitorInfoW(::MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &screen)) {
            for (const wchar_t* c = screen.szDevice; *c != 0; ++c) {
                placed.monitor.push_back(char(*c));   // device names are plain ASCII ("\\.\DISPLAY1")
            }
        }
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
