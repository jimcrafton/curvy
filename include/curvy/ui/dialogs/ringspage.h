#pragma once

#include "curvy/services/commandregistry.h"
#include "curvy/services/ringset.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Rings page of the Settings dialog (docs/mockups/settingsRings.html, Resources/settingsRings.newui loaded in place of pageRings): what
    // differs from the shipped rings, resetting one or all, a ring file in and out, and a button to the ring designer. It edits the RingSet it
    // is given (the dialog's working copy) and raises onChanged after every edit, so the rings follow live like the rest of the dialog.
    //
    // The page is a view: it takes the place of the loaded pageRings (takePlaceOf) and belongs to the dialog's view tree.
    // @reflect ignore=true
    class RingsPage : public newui::SubView {
    public:
        RingsPage(const CommandRegistry& commands, RingSet& rings);

        // Stands in for the loaded page and loads its content into it. False, changing nothing, when the placeholder has no parent or the
        // content does not load.
        bool takePlaceOf(newui::SubView& placeholder);

        // After every edit of the rings.
        newui::Delegate<RingsPage> onChanged;
        // "Open designer" was pressed: the dialog closes as with OK, then the designer opens.
        newui::Delegate<RingsPage> onOpenDesigner;
        // Asks for a ring file to import (false) or export to (true); the path stays "" when the user cancels. Nobody answers: no file.
        newui::Delegate<RingsPage, bool, std::string&> choosePath;

        void refresh();
        const std::vector<RingSet::Difference>& differences() const { return differences_; }
        void select(std::size_t row);
        std::optional<std::size_t> selected() const { return selected_; }
        // Each says what it did in the file note or the detail line.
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

        const CommandRegistry& commands_;
        RingSet& rings_;
        newui::ListView* list_ = nullptr;
        std::vector<RingSet::Difference> differences_;
        std::optional<std::size_t> selected_;
        std::string fileNote_;
        bool updating_ = false;
    };

}
