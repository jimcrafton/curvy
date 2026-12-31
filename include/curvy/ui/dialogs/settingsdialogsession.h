#pragma once

// Private to the Settings dialog (settingsdialog.cpp) and its tests: one run of the dialog, which keeps its controls and a working copy of
// the settings in step. It lives in a header so the tests can drive it without showing a window.

#include "curvy/base/utf8.h"
#include "curvy/document/rendernode.h"
#include "curvy/ui/scripting/editorfonts.h"
#include "curvy/ui/dialogs/keyboardpage.h"
#include "curvy/ui/dialogs/ringspage.h"
#include "curvy/ui/dialogs/scrubspage.h"
#include "curvy/ui/scripting/pythonhighlight.h"
#include "curvy/services/settings.h"
#include "curvy/ui/workspace/theme.h"

#include <newui/controls.h>
#include <newui/dialogs.h>
#include <newui/layout.h>
#include <newui/models.h>
#include <newui/rootview.h>
#include <newui/uicolormanager.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy::settingsdialog {

    // @reflect ignore=true
    struct PageInfo {
        const char* nav;
        const char* page;
        SettingsPage id;
    };
    inline const PageInfo kPages[] = {
        {"navAppearance", "pageAppearance", SettingsPage::Appearance},
        {"navWorkspace", "pageWorkspace", SettingsPage::Workspace},
        {"navUnits", "pageUnits", SettingsPage::Units},
        {"navPen", "pagePen", SettingsPage::Pen},
        {"navDrawing", "pageDrawing", SettingsPage::Drawing},
        {"navFiles", "pageFiles", SettingsPage::Files},
        {"navScriptEditor", "pageScriptEditor", SettingsPage::ScriptEditor},
        {"navKeyboard", "pageKeyboard", SettingsPage::Keyboard},
        {"navRings", "pageRings", SettingsPage::Rings},
        {"navScrubbing", "pageScrubbing", SettingsPage::Scrubbing}};

    constexpr int leftDock = 1, rightDock = 2;   // Settings::docks indexes: top, left, right, bottom

    inline std::string hex(std::uint32_t rgb) {
        char text[16];
        std::snprintf(text, sizeof(text), "#%06X", unsigned(rgb & 0xFFFFFF));
        return text;
    }

    inline bool parseHex(const std::string& text, std::uint32_t& rgb) {
        if (text.size() != 7 || text[0] != '#') {
            return false;
        }
        char* end = nullptr;
        const unsigned long value = std::strtoul(text.c_str() + 1, &end, 16);
        if (*end != '\0') {
            return false;
        }
        rgb = std::uint32_t(value);
        return true;
    }

    // Finds the controls once, keeps them and the working settings in step, and reports every change.
    // @reflect ignore=true
    // @ui role=session: holds the Settings dialog's controls for one run of the modal dialog, on the stack beside it
    class Session {
    public:
        Session(newui::RootView& root, Settings& working, std::function<void(const Settings&)> changed)
            : root_(root), working_(working), changed_(std::move(changed)) {}
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        newui::RootView& root() { return root_; }

        // Puts the Keyboard page in place of the loaded pageKeyboard with the commands and a working copy of the key map; `changed` is called after
        // each edit. A dialog without the page gets none.
        void setKeyboard(const CommandRegistry& commands, KeyMap& keys, const newui::ActionContextTree& tree, std::function<void()> changed) {
            auto* placeholder = find<newui::SubView>("pageKeyboard");
            if (placeholder == nullptr) {
                return;
            }
            auto* page = new KeyboardPage(commands, keys, tree);
            if (!page->takePlaceOf(*placeholder)) {
                page->free();
                return;
            }
            keyboard_ = page;
            keyboardChanged_ = keyboard_->onChanged.add([changed = std::move(changed)](KeyboardPage&) {
                changed();
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }
        KeyboardPage* keyboard() { return keyboard_; }

        // Puts the Rings page in place of the loaded pageRings with a working copy of the rings; `changed` is called after each edit,
        // `openDesigner` when its "Open designer" button is pressed, `choosePath` (save, path) to ask for a ring file.
        void setRings(const CommandRegistry& commands, RingSet& rings, std::function<void()> changed, std::function<void()> openDesigner,
                      std::function<void(bool, std::string&)> choosePath) {
            auto* placeholder = find<newui::SubView>("pageRings");
            if (placeholder == nullptr) {
                return;
            }
            auto* page = new RingsPage(commands, rings);
            if (!page->takePlaceOf(*placeholder)) {
                page->free();
                return;
            }
            rings_ = page;
            ringsChanged_ = rings_->onChanged.add([changed = std::move(changed)](RingsPage&) {
                changed();
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            ringsDesigner_ = rings_->onOpenDesigner.add([openDesigner = std::move(openDesigner)](RingsPage&) {
                openDesigner();
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            ringsPath_ = rings_->choosePath.add([choosePath = std::move(choosePath)](RingsPage&, bool save, std::string& path) {
                choosePath(save, path);
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }
        RingsPage* rings() { return rings_; }

        // Puts the Scrubbing page in place of the loaded pageScrubbing with a working copy of the scrub set; the arguments as setRings'.
        // Call it before wire: the page's scrub switches are wired with the other settings.
        void setScrubs(ScrubSet& scrubs, std::function<void()> changed, std::function<void()> openDesigner,
                       std::function<void(bool, std::string&)> choosePath) {
            auto* placeholder = find<newui::SubView>("pageScrubbing");
            if (placeholder == nullptr) {
                return;
            }
            auto* page = new ScrubsPage(scrubs);
            if (!page->takePlaceOf(*placeholder)) {
                page->free();
                return;
            }
            scrubs_ = page;
            scrubsChanged_ = scrubs_->onChanged.add([changed = std::move(changed)](ScrubsPage&) {
                changed();
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            scrubsDesigner_ = scrubs_->onOpenDesigner.add([openDesigner = std::move(openDesigner)](ScrubsPage&) {
                openDesigner();
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
            scrubsPath_ = scrubs_->choosePath.add([choosePath = std::move(choosePath)](ScrubsPage&, bool save, std::string& path) {
                choosePath(save, path);
                return newui::SyncReturn(newui::SyncReturn::Handled);
            });
        }
        ScrubsPage* scrubs() { return scrubs_; }

        void wire(const std::function<void(newui::DialogResult)>& closeWith) {
            using namespace newui;
            for (std::size_t i = 0; i < std::size(kPages); ++i) {
                if (auto* nav = find<Button>(kPages[i].nav)) {
                    nav->onClick += [this, i](Control&) { showPage(i); return SyncReturn::Handled; };
                }
            }
            if (auto* reset = find<Button>("settingsReset")) {
                reset->onClick += [this](Control&) {
                    working_.resetPage(kPages[page_].id);
                    if (keyboard_ != nullptr && kPages[page_].id == SettingsPage::Keyboard) {
                        keyboard_->resetAll();
                    }
                    if (rings_ != nullptr && kPages[page_].id == SettingsPage::Rings) {
                        rings_->resetAll();
                    }
                    if (scrubs_ != nullptr && kPages[page_].id == SettingsPage::Scrubbing) {
                        scrubs_->resetAll();
                    }
                    refresh();
                    changed_(working_);
                    return SyncReturn::Handled;
                };
            }
            if (auto* cancel = find<Button>("settingsCancel")) {
                cancel->onClick += [closeWith](Control&) { closeWith(DialogResult::Cancel); return SyncReturn::Handled; };
            }
            if (auto* ok = find<Button>("settingsOk")) {
                ok->onClick += [closeWith](Control&) { closeWith(DialogResult::Ok); return SyncReturn::Handled; };
            }
            // Rows for things the app does not have yet: the welcome card and the new-shape colours.
            for (const char* name : {"showWelcome", "defaultFillWell"}) {
                if (View* control = root_.findView(name)) {
                    if (control->parent() != nullptr) {
                        control->parent()->setVisible(false);
                    }
                }
            }
            if (View* control = root_.findView("viewRenderer"); control != nullptr && control->parent() != nullptr) {
                control->parent()->setVisible(RenderNode::drawsFloat());
            }
            if (auto* browse = find<Button>("exportFolderBrowse")) {
                browse->setEnabled(false);
            }
            if (auto* search = find<TextField>("settingsSearch")) {
                search->setEnabled(false);
            }

            dropDown("themeChoice", {"Dark", "Light", "Follow Windows"},
                [this] { return int(working_.theme); }, [this](int v) { working_.theme = Settings::ThemeChoice(v); });
            dropDown("uiTextSize", {"Small", "Medium", "Large"},
                [this] { return int(working_.uiTextSize); }, [this](int v) { working_.uiTextSize = Settings::UiTextSize(v); });
            dropDown("viewRenderer", {"8-bit", "Float when still"},
                [this] { return int(working_.viewRenderer); }, [this](int v) { working_.viewRenderer = Settings::ViewRenderer(v); });
            dropDown("scrubAxis", {"Vertical", "Horizontal"},
                [this] { return int(working_.scrubAxis); }, [this](int v) { working_.scrubAxis = Settings::ScrubAxis(v); });
            dropDown("scrubHints", {"Full", "Keys only"},
                [this] { return int(working_.scrubHints); }, [this](int v) { working_.scrubHints = Settings::ScrubHints(v); });
            toggle("scrubKeys", [this] { return working_.scrubKeys; }, [this](bool v) { working_.scrubKeys = v; });
            dropDown("barrelButton", {"Open the rings", "Pan", "Nothing"},
                [this] { return int(working_.barrelButton); }, [this](int v) { working_.barrelButton = Settings::PenButton(v); });
            dropDown("eraserEnd", {"Erase", "Undo", "Nothing"},
                [this] { return int(working_.eraserEnd); }, [this](int v) { working_.eraserEnd = Settings::EraserAction(v); });
            std::vector<std::string> lengthNames;
            for (int i = 0; i < units::kLengthCount; ++i) {
                lengthNames.push_back(units::name(LengthUnit(i)));
            }
            dropDown("defaultLength", lengthNames,
                [this] { return int(working_.defaultUnits.length); }, [this](int v) { working_.defaultUnits.length = LengthUnit(v); });
            dropDown("defaultAngle", {"deg", "rad"},
                [this] { return int(working_.defaultUnits.angle); }, [this](int v) { working_.defaultUnits.angle = AngleUnit(v); });
            dropDown("toolDefaultsScope", {"Remember per user", "Store in the document"},
                [this] { return working_.toolDefaultsInDocument ? 1 : 0; }, [this](int v) { working_.toolDefaultsInDocument = v == 1; });

            toggle("canvasFollowsTheme", [this] { return working_.canvasFollowsTheme; }, [this](bool v) { working_.canvasFollowsTheme = v; });
            toggle("toolbarVisible", [this] { return !working_.docks[leftDock].collapsed; }, [this](bool v) { working_.docks[leftDock].collapsed = !v; });
            toggle("propertiesVisible", [this] { return !working_.docks[rightDock].collapsed; }, [this](bool v) { working_.docks[rightDock].collapsed = !v; });
            toggle("rulersVisible", [this] { return working_.rulersVisible; }, [this](bool v) { working_.rulersVisible = v; });
            toggle("showDimensions", [this] { return working_.showDimensions; }, [this](bool v) { working_.showDimensions = v; });
            toggle("hintsFade",[this] { return working_.hintsFade; }, [this](bool v) { working_.hintsFade = v; });
            toggle("snapGrid", [this] { return working_.snap.grid; }, [this](bool v) { working_.snap.grid = v; });
            toggle("snapGuides", [this] { return working_.snap.guides; }, [this](bool v) { working_.snap.guides = v; });
            toggle("scaleShapeSize", [this] { return working_.scaleShapeSize; }, [this](bool v) { working_.scaleShapeSize = v; });
            toggle("pickThroughClear", [this] { return working_.pickThroughClear; }, [this](bool v) { working_.pickThroughClear = v; });
            toggle("autosave", [this] { return working_.autosave; }, [this](bool v) { working_.autosave = v; });

            slider("propertyTextSize", "propertyTextSizeValue", 10, 20, working_.propertyTextSize);
            slider("scrubSensitivity", "scrubSensitivityValue", 25, 400, working_.scrubSensitivity);

            number("recentLength", 0, 50, [this](double v) { working_.recentLength = int(v); }, [this] { return double(working_.recentLength); });
            number("spaceTap", 100, 1000, [this](double v) { working_.spaceTapMs = int(v); }, [this] { return double(working_.spaceTapMs); });
            number("gridSize", 0.1, 1000, [this](double v) { working_.snap.gridSize = v; }, [this] { return working_.snap.gridSize; });
            number("duplicateOffset", -1000, 1000, [this](double v) { working_.duplicateOffset = v; }, [this] { return working_.duplicateOffset; });
            number("nudgeDistance", 0.001, 1000, [this](double v) { working_.nudgeDistance = v; }, [this] { return working_.nudgeDistance; });
            number("autosaveMinutes", 1, 120, [this](double v) { working_.autosaveMinutes = int(v); }, [this] { return double(working_.autosaveMinutes); });

            number("undoMemoryMegabytes", Settings::kMinUndoMemory, Settings::kMaxUndoMemory,
                   [this](double v) { working_.undoMemoryMegabytes = int(v); }, [this] { return double(working_.undoMemoryMegabytes); });

            colorRow("traceLineHex", "traceLineWell", working_.traceLook.lineColor);
            colorRow("traceGuideHex", "traceGuideWell", working_.traceLook.guideColor);
            colorRow("snapMarkerHex", "snapMarkerWell", working_.traceLook.snapColor);
            number("traceLineOpacity", 0, 100, [this](double v) { working_.traceLook.lineOpacity = v / 100.0; },
                   [this] { return std::round(working_.traceLook.lineOpacity * 100.0); });
            number("traceGuideOpacity", 0, 100, [this](double v) { working_.traceLook.guideOpacity = v / 100.0; },
                   [this] { return std::round(working_.traceLook.guideOpacity * 100.0); });
            number("snapMarkerSize", TraceLook::kMinSnapSize, TraceLook::kMaxSnapSize, [this](double v) { working_.traceLook.snapSize = v; },
                   [this] { return working_.traceLook.snapSize; });

            wireScriptEditor();

            if (auto* hexField = find<TextField>("canvasBackgroundHex")) {
                auto commit = [this, hexField] {
                    std::uint32_t rgb = 0;
                    if (!updating_ && parseHex(utf16ToUtf8(hexField->text()), rgb)) {
                        working_.canvasBackground = rgb;
                        working_.canvasFollowsTheme = false;
                        refresh();
                        changed_(working_);
                    }
                };
                hexField->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
                hexField->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            }
            if (auto* folder = find<TextField>("exportFolder")) {
                auto commit = [this, folder] {
                    if (!updating_) {
                        working_.exportFolder = utf16ToUtf8(folder->text());
                        changed_(working_);
                    }
                };
                folder->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
                folder->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            }
            if (auto* author = find<TextField>("defaultAuthor")) {
                auto commit = [this, author] {
                    if (!updating_) {
                        working_.defaultAuthor = utf16ToUtf8(author->text());
                        changed_(working_);
                    }
                };
                author->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
                author->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            }
        }

        void start() {
            showPage(0);
            refresh();
        }

        std::size_t page() const { return page_; }

        // The pages are the cards of one CardLayout: the shown one fills the area, the others are hidden.
        // A page hidden while the dialog loaded was skipped by layout, and its size doesn't change when it is shown, so lay out
        // its subtree explicitly.
        static void layoutTree(newui::View& view) {
            view.updateLayout();
            for (newui::SubView* child : view.childViews()) {
                layoutTree(*child);
            }
        }

        void showPage(std::size_t index) {
            using namespace newui;
            page_ = index;
            if (View* pages = root_.findView("settingsPages")) {
                if (dynamic_cast<CardLayout*>(pages->layout()) == nullptr) {
                    pages->setLayout(std::make_unique<CardLayout>());
                }
                static_cast<CardLayout*>(pages->layout())->show(index);
                for (SubView* page : pages->childViews()) {
                    if (page->isVisible()) {
                        layoutTree(*page);
                    }
                }
            }
            root_.updateLayout();
        }

        // What the canvas shows: the theme's pasteboard while it follows the theme, otherwise the chosen colour.
        void showCanvasColour() {
            using namespace newui;
            const std::uint32_t rgb = working_.canvasFollowsTheme ? Theme::current().bgCanvas : working_.canvasBackground;
            const bool wasUpdating = updating_;
            updating_ = true;
            if (auto* hexField = find<TextField>("canvasBackgroundHex")) {
                hexField->setText(utf8ToUtf16(hex(rgb)));
            }
            updating_ = wasUpdating;
            if (auto* well = root_.findView("canvasBackgroundWell")) {
                well->style().setBackgroundColor(Color(std::uint32_t(0xFF000000u | rgb), true));
                well->redraw();
            }
        }

        // Working settings -> controls.
        void refresh() {
            using namespace newui;
            updating_ = true;
            for (const auto& sync : syncs_) {
                sync();
            }
            showCanvasColour();
            if (auto* folder = find<TextField>("exportFolder")) {
                folder->setText(utf8ToUtf16(working_.exportFolder));
            }
            if (auto* author = find<TextField>("defaultAuthor")) {
                author->setText(utf8ToUtf16(working_.defaultAuthor));
            }
            refreshSyntaxColors();
            updating_ = false;
            updatePreview();
        }

    private:
        // The Script editor page: the font (a list of the installed monospace faces, "Automatic" first), its size, the tab width, one hex
        // field and colour well per syntax style, and a preview that follows all of it.
        void wireScriptEditor() {
            using namespace newui;
            auto fonts = std::make_shared<std::vector<std::string>>();
            fonts->push_back("Automatic");
            for (const std::string& font : installedMonospaceFonts()) {
                fonts->push_back(font);
            }
            if (!working_.editorFont.empty() && std::find(fonts->begin(), fonts->end(), working_.editorFont) == fonts->end()) {
                fonts->push_back(working_.editorFont);   // a face from a hand-edited file that the heuristic did not list
            }
            dropDown("editorFont", *fonts,
                [this, fonts] {
                    const auto found = std::find(fonts->begin() + 1, fonts->end(), working_.editorFont);
                    return working_.editorFont.empty() || found == fonts->end() ? 0 : int(found - fonts->begin());
                },
                [this, fonts](int v) { working_.editorFont = v <= 0 ? std::string() : (*fonts)[std::size_t(v)]; });
            number("editorFontSize", 8, 32, [this](double v) { working_.editorFontSize = int(v); }, [this] { return double(working_.editorFontSize); });
            number("editorTabWidth", 2, 8, [this](double v) { working_.editorTabWidth = int(v); }, [this] { return double(working_.editorTabWidth); });
            toggle("scriptTimeout", [this] { return working_.scriptTimeout; }, [this](bool v) { working_.scriptTimeout = v; });
            number("scriptTimeoutSeconds", 1, 86400, [this](double v) { working_.scriptTimeoutSeconds = int(v); },
                   [this] { return double(working_.scriptTimeoutSeconds); });
            number("pythonNodeSeconds", 0, 86400, [this](double v) { working_.pythonNodeSeconds = int(v); },
                   [this] { return double(working_.pythonNodeSeconds); });

            for (const SyntaxStyleInfo& info : editorColorRows()) {
                const std::string style = info.name;
                auto* hex = find<TextField>(("syntaxHex_" + style).c_str());
                if (hex == nullptr) {
                    continue;
                }
                auto commit = [this, hex, style] {
                    if (updating_) {
                        return;
                    }
                    const std::string typed = utf16ToUtf8(hex->text());
                    std::uint32_t rgb = 0;
                    if (typed.empty() || (parseHex(typed, rgb) && rgb == pythonDefaultColor(style, working_.darkTheme()))) {
                        working_.editorColors.erase(style);   // back to the theme's colour
                    } else if (parseHex(typed, rgb)) {
                        working_.editorColors[style] = rgb;
                    }
                    refresh();
                    edited();
                };
                hex->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
                hex->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            }

            if (auto* preview = find<TextControl>("editorPreview")) {
                preview->inputTraits().setReadOnly(true);
                preview->setText(utf8ToUtf16(kPreviewCode));
            }
        }

        // Every colour row of the page: the syntax styles, then the text and background colours.
        static std::vector<SyntaxStyleInfo> editorColorRows() {
            std::vector<SyntaxStyleInfo> rows = pythonSyntaxStyles();
            rows.insert(rows.end(), pythonBaseColors().begin(), pythonBaseColors().end());
            return rows;
        }

        static constexpr const char* kPreviewCode =
            "@decorator\n"
            "def draw(shape, count=3):\n"
            "    # one circle per step\n"
            "    for i in range(count):\n"
            "        shape.add(i * 10.5, \"ok\", True)\n"
            "    return None";

        void refreshSyntaxColors() {
            const bool dark = working_.darkTheme();
            for (const SyntaxStyleInfo& info : editorColorRows()) {
                const std::string style = info.name;
                const auto chosen = working_.editorColors.find(style);
                const std::uint32_t rgb = chosen != working_.editorColors.end() ? chosen->second : pythonDefaultColor(style, dark);
                if (auto* field = find<newui::TextField>(("syntaxHex_" + style).c_str())) {
                    field->setText(utf8ToUtf16(hex(rgb)));
                }
                if (auto* well = root_.findView(("syntaxWell_" + style).c_str())) {
                    well->style().setBackgroundColor(newui::Color(std::uint32_t(0xFF000000u | rgb), true));
                    well->redraw();
                }
            }
        }

        // The preview shows the editor as the working settings would draw it.
        void updatePreview() {
            auto* preview = find<newui::TextControl>("editorPreview");
            if (preview == nullptr) {
                return;
            }
            const bool dark = working_.darkTheme();
            preview->setFont(scriptEditorFont(working_.editorFont, working_.editorFontSize));
            preview->setStyleSheet(pythonStyleSheet(dark, working_.editorColors));
            preview->setStyledRanges(pythonStyleRanges(utf8ToUtf16(kPreviewCode)));
            const auto colorOf = [this, dark](const char* name) {
                const auto chosen = working_.editorColors.find(name);
                return chosen != working_.editorColors.end() ? chosen->second : pythonDefaultColor(name, dark);
            };
            preview->setTextColor(BLRgba32(0xFF000000u | colorOf("text")));
            preview->style().setBackgroundColor(newui::Color(std::uint32_t(0xFF000000u | colorOf("background")), true));
            preview->style().markDirty();
        }

        // A colour well and the hex field beside it, for one 0xRRGGBB field of the working settings.
        void colorRow(const char* hexName, const char* wellName, std::uint32_t& field) {
            using namespace newui;
            auto* hexField = find<TextField>(hexName);
            if (hexField == nullptr) {
                return;
            }
            auto commit = [this, hexField, &field] {
                std::uint32_t rgb = 0;
                if (!updating_ && parseHex(utf16ToUtf8(hexField->text()), rgb)) {
                    field = rgb;
                }
                refresh();
                edited();
            };
            hexField->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
            hexField->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            const std::string well = wellName;
            syncs_.push_back([this, hexField, well, &field] {
                hexField->setText(utf8ToUtf16(hex(field)));
                if (auto* view = root_.findView(well.c_str())) {
                    view->style().setBackgroundColor(Color(std::uint32_t(0xFF000000u | field), true));
                    view->redraw();
                }
            });
        }

        template <typename T>
        T* find(const char* name) const {
            return dynamic_cast<T*>(root_.findView(name));
        }

        void edited() {
            if (!updating_) {
                updatePreview();
                changed_(working_);
                showCanvasColour();   // the app has applied the theme by now
            }
        }

        void dropDown(const char* name, std::vector<std::string> items, std::function<int()> get, std::function<void(int)> set) {
            using namespace newui;
            auto* combo = find<DropDownList>(name);
            if (combo == nullptr) {
                return;
            }
            auto* model = new StringListModel();
            for (const std::string& item : items) {
                model->addItem(item);
            }
            combo->setModel(model);
            combo->onSelectionChanged += [this, set](DropDownList& changed) {
                std::optional<std::size_t> index = changed.selectedIndex();
                if (!updating_ && index.has_value()) {
                    set(int(*index));
                    edited();
                }
                return SyncReturn::Handled;
            };
            syncs_.push_back([combo, get] { combo->setSelectedIndex(std::size_t(get())); });
        }

        void toggle(const char* name, std::function<bool()> get, std::function<void(bool)> set) {
            using namespace newui;
            auto* box = find<Toggle>(name);
            if (box == nullptr) {
                return;
            }
            box->onCheckedChanged += [this, set](Toggle& changed) {
                if (!updating_) {
                    set(changed.isChecked());
                    edited();
                }
                return SyncReturn::Handled;
            };
            syncs_.push_back([box, get] { box->setChecked(get()); });
        }

        // A slider and the text box beside it, both for one whole number.
        void slider(const char* sliderName, const char* fieldName, int low, int high, int& field) {
            using namespace newui;
            auto* bar = find<Slider>(sliderName);
            auto* text = find<TextField>(fieldName);
            if (bar == nullptr || text == nullptr) {
                return;
            }
            bar->setRange(float(low), float(high));
            bar->setInteger(true);
            bar->onValueChanged += [this, &field, text](Slider& changed) {
                if (!updating_) {
                    field = int(changed.value());
                    updating_ = true;
                    text->setText(utf8ToUtf16(std::to_string(field)));
                    updating_ = false;
                    edited();
                }
                return SyncReturn::Handled;
            };
            auto commit = [this, &field, low, high, text] {
                if (updating_) {
                    return;
                }
                const double value = std::atof(utf16ToUtf8(text->text()).c_str());
                if (value >= low && value <= high) {
                    field = int(value);
                }
                refresh();
                edited();
            };
            text->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
            text->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            syncs_.push_back([bar, text, &field] {
                bar->setValue(float(field));
                text->setText(utf8ToUtf16(std::to_string(field)));
            });
        }

        void number(const char* name, double low, double high, std::function<void(double)> set, std::function<double()> get) {
            using namespace newui;
            auto* text = find<TextField>(name);
            if (text == nullptr) {
                return;
            }
            auto format = [](double value) {
                char buffer[32];
                std::snprintf(buffer, sizeof(buffer), "%g", value);
                return std::string(buffer);
            };
            auto commit = [this, low, high, set, text] {
                if (updating_) {
                    return;
                }
                const std::string typed = utf16ToUtf8(text->text());
                char* end = nullptr;
                const double value = std::strtod(typed.c_str(), &end);
                if (end != typed.c_str() && *end == '\0' && value >= low && value <= high) {
                    set(value);
                }
                refresh();
                edited();
            };
            text->onReturnPressed += [commit](TextField&) { commit(); return SyncReturn::Handled; };
            text->onLostFocus += [commit](View&) { commit(); return SyncReturn::Handled; };
            syncs_.push_back([text, get, format] { text->setText(utf8ToUtf16(format(get()))); });
        }

        newui::RootView& root_;
        Settings& working_;
        std::function<void(const Settings&)> changed_;
        std::vector<std::function<void()>> syncs_;
        KeyboardPage* keyboard_ = nullptr;   // the dialog's view tree owns it
        newui::ScopedConnection keyboardChanged_;
        RingsPage* rings_ = nullptr;   // the dialog's view tree owns it
        newui::ScopedConnection ringsChanged_;
        newui::ScopedConnection ringsDesigner_;
        newui::ScopedConnection ringsPath_;
        ScrubsPage* scrubs_ = nullptr;   // the dialog's view tree owns it
        newui::ScopedConnection scrubsChanged_;
        newui::ScopedConnection scrubsDesigner_;
        newui::ScopedConnection scrubsPath_;
        std::size_t page_ = 0;
        bool updating_ = false;
    };

}
