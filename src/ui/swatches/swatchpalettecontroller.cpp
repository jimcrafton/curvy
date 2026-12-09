#include "curvy/ui/swatches/swatchpalettecontroller.h"

#include <stdexcept>

namespace curvy {

    using newui::SyncReturn;

    SwatchPaletteController::SwatchPaletteController(SketchDocument& document, SwatchStrip& strip) : document_(document), strip_(strip) {
        connect(document_.onPalettesChanged, [this](SketchDocument&) {
            refresh();
            return SyncReturn::Handled;
        });
        connectStrip();
        refresh();
    }

    void SwatchPaletteController::connectStrip() {
        connect(strip_.onSelectPalette, [this](SwatchStrip&, std::size_t index) {
            guarded([&]() {
                recent_ = index == 0;
                if (!recent_) {
                    document_.setActivePalette(index - 1);
                }
                refresh();
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onUse, [this](SwatchStrip&, std::size_t index) {
            const std::vector<Swatch>& list = shown();
            if (index < list.size()) {
                const Swatch chosen = list[index];   // using it notes a recent colour, which can reorder the list
                onUse.syncCall(*this, chosen);
            }
            return SyncReturn::Handled;
        });
        connect(strip_.onAdd, [this](SwatchStrip&) {
            guarded([&]() {
                if (!recent_) {
                    Swatch added = current_;
                    added.name.clear();
                    document_.addSwatch(document_.activePalette(), added);
                }
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onReplace, [this](SwatchStrip&, std::size_t index) {
            guarded([&]() {
                Swatch replacement = current_;
                replacement.name.clear();
                document_.replaceSwatch(document_.activePalette(), index, replacement);
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onSetLinked, [this](SwatchStrip&, std::size_t index, bool linked) {
            guarded([&]() {
                document_.setSwatchLinked(document_.activePalette(), index, linked);
                say(linked ? "Linked: using it on a colour ties the colour to the swatch" : "Unlinked: colours keep their values");
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onRenameSwatch, [this](SwatchStrip&, std::size_t index, const std::string& name) {
            guarded([&]() { document_.renameSwatch(document_.activePalette(), index, name); });
            return SyncReturn::Handled;
        });
        connect(strip_.onDeleteSwatch, [this](SwatchStrip&, std::size_t index) {
            guarded([&]() { document_.deleteSwatch(document_.activePalette(), index); });
            return SyncReturn::Handled;
        });
        connect(strip_.onMove, [this](SwatchStrip&, std::size_t from, std::size_t to) {
            guarded([&]() { document_.moveSwatch(document_.activePalette(), from, to); });
            return SyncReturn::Handled;
        });
        connect(strip_.onSaveToPalette, [this](SwatchStrip&, std::size_t index) {
            guarded([&]() {
                const std::vector<Swatch>& recent = document_.recentColors();
                if (index < recent.size()) {
                    document_.addSwatch(document_.activePalette(), recent[index]);
                    say("Saved to the palette " + document_.palettes()[document_.activePalette()].name);
                }
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onNewPalette, [this](SwatchStrip&) {
            guarded([&]() {
                const std::size_t added = document_.addPalette("Palette");
                recent_ = false;
                document_.setActivePalette(added);
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onDuplicatePalette, [this](SwatchStrip&) {
            guarded([&]() {
                const std::size_t copy = document_.duplicatePalette(document_.activePalette());
                recent_ = false;
                document_.setActivePalette(copy);
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onRenamePalette, [this](SwatchStrip&, const std::string& name) {
            guarded([&]() { document_.renamePalette(document_.activePalette(), name); });
            return SyncReturn::Handled;
        });
        connect(strip_.onDeletePalette, [this](SwatchStrip&) {
            guarded([&]() { document_.deletePalette(document_.activePalette()); });
            return SyncReturn::Handled;
        });
        connect(strip_.onImportPalette, [this](SwatchStrip&) {
            if (onImportPalette) {
                onImportPalette();
            }
            return SyncReturn::Handled;
        });
        connect(strip_.onPaletteFromImage, [this](SwatchStrip&) {
            if (onPaletteFromImage) {
                onPaletteFromImage();
            }
            return SyncReturn::Handled;
        });
        connect(strip_.onAddColorsInUse, [this](SwatchStrip&) {
            guarded([&]() {
                std::vector<Swatch> missing;
                for (const ColorUse& use : document_.colorsInUse(true)) {
                    missing.push_back(use.color);
                }
                if (missing.empty()) {
                    say("Every colour in use is already in a palette");
                    return;
                }
                document_.addSwatches(document_.activePalette(), missing);
                say("Added " + std::to_string(missing.size()) + (missing.size() == 1 ? " colour" : " colours") + " that were in use");
            });
            return SyncReturn::Handled;
        });
        connect(strip_.onSelectUsers, [this](SwatchStrip&, std::size_t index) {
            guarded([&]() {
                if (recent_) {
                    say("Save the colour to a palette first, then select the shapes that use it");
                    return;
                }
                std::vector<NodeRef> users;
                const ColorUse use = document_.swatchUse(document_.activePalette(), index, &users);
                if (users.empty()) {
                    say("No shape uses this colour");
                    return;
                }
                if (onSelectUsers) {
                    onSelectUsers(users);
                }
                say("Selected " + std::to_string(use.rows) + (use.rows == 1 ? " colour row" : " colour rows") + " in " + std::to_string(use.groups) +
                    (use.groups == 1 ? " group" : " groups"));
            });
            return SyncReturn::Handled;
        });
    }

    void SwatchPaletteController::guarded(const std::function<void()>& edit) {
        try {
            edit();
        } catch (const std::runtime_error& problem) {
            say(problem.what());
            refresh();
        }
    }

    void SwatchPaletteController::say(const std::string& message) {
        onMessage.syncCall(*this, message);
    }

    const std::vector<Swatch>& SwatchPaletteController::shown() const {
        return recent_ ? document_.recentColors() : document_.palettes()[document_.activePalette()].swatches;
    }

    void SwatchPaletteController::setCurrent(const Swatch& color) {
        current_ = color;
        strip_.setCurrent(color.r, color.g, color.b, color.a);
    }

    void SwatchPaletteController::refresh() {
        if (refreshing_) {
            return;
        }
        refreshing_ = true;
        std::vector<StripPalette> palettes;
        palettes.push_back(StripPalette{"Recent", true});
        for (const Palette& palette : document_.palettes()) {
            palettes.push_back(StripPalette{palette.name, false});
        }
        strip_.setPalettes(std::move(palettes), recent_ ? 0 : document_.activePalette() + 1);
        std::vector<StripSwatch> swatches;
        for (const Swatch& swatch : shown()) {
            swatches.push_back(StripSwatch{swatch.r, swatch.g, swatch.b, swatch.a, swatch.name, swatch.link != 0});
        }
        strip_.setSwatches(std::move(swatches));
        strip_.setCurrent(current_.r, current_.g, current_.b, current_.a);
        refreshing_ = false;
    }

}
