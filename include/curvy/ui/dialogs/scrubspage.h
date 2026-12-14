#pragma once

#include "curvy/services/scrubset.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Scrubbing page of the Settings dialog (docs/mockups/settingsScrubbing.html, Resources/settingsScrubbing.newui loaded in place of
    // pageScrubbing; docs/scrub-designer-plan.md stage 4). The four scrub switches at its top are the dialog session's (they edit Settings);
    // the page itself shows what differs from the shipped scrub keys, resets one type or all, moves a scrub file in and out, and opens the
    // scrub designer. It edits the ScrubSet it is given (the dialog's working copy) and raises onChanged after every edit.
    //
    // The page is a view: it takes the place of the loaded pageScrubbing (takePlaceOf) and belongs to the dialog's view tree.
    // @reflect ignore=true
    class ScrubsPage : public newui::SubView {
    public:
        explicit ScrubsPage(ScrubSet& scrubs);

        // Stands in for the loaded page and loads its content into it. False, changing nothing, when the placeholder has no parent or the
        // content does not load.
        bool takePlaceOf(newui::SubView& placeholder);

        // After every edit of the scrub set.
        newui::Delegate<ScrubsPage> onChanged;
        // "Open designer" was pressed: the dialog closes as with OK, then the designer opens.
        newui::Delegate<ScrubsPage> onOpenDesigner;
        // Asks for a scrub file to import (false) or export to (true); the path stays "" when the user cancels. Nobody answers: no file.
        newui::Delegate<ScrubsPage, bool, std::string&> choosePath;

        void refresh();
        const std::vector<ScrubSet::Difference>& differences() const { return differences_; }
        void select(std::size_t row);
        std::optional<std::size_t> selected() const { return selected_; }
        void resetSelected();
        void resetAll();
        void importFrom(const std::string& path);
        void exportTo(const std::string& path);
        // The line under the file buttons: what the last import or export did.
        const std::string& fileNote() const { return fileNote_; }

    private:
        void wire();
        void setLabel(const char* name, const std::string& text);
        void edited();

        ScrubSet& scrubs_;
        newui::ListView* list_ = nullptr;
        std::vector<ScrubSet::Difference> differences_;
        std::optional<std::size_t> selected_;
        std::string fileNote_;
        bool updating_ = false;
    };

}
