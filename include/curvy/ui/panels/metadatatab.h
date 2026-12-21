#pragma once

#include "curvy/document/sketchdocument.h"

#include <newui/controls.h>
#include <newui/subview.h>

#include <string>
#include <vector>

namespace curvy {

    // The Metadata tab of the Document panel (docs/io-plan.md MD-2; docs/mockups/documentMetadata.html, Resources/documentMetadata.newui in a
    // ScrollView of its own). Each field is one of SketchDocument's undoable metadata edits, made on Enter or when the field loses the keyboard;
    // the fields read the document again after every metadata change (an edit, undo, redo), a save and refresh().
    // @reflect ignore=true
    class MetadataTab : public newui::SubView {
    public:
        explicit MetadataTab(SketchDocument& document);

        // Reads the document into the fields (after New or Open, which replace the metadata without telling the tab).
        void refresh();
        // Places the form in a page of this size; the form scrolls when it is taller.
        void layoutFor(float width, float height);
        // How tall the form is at the width last laid out.
        float contentHeight() const { return contentHeight_; }

        // What Enter or losing the keyboard does in the field with this name (metaTitle, metaAuthors, metaCoordinates, metaCustomValue0, ...).
        void commit(const std::string& fieldName);
        // The Add field button: the new field's name, type and value from the fields under the custom rows.
        void addField();
        void removeField(std::size_t row);
        void clearLocation();

        // The lines under the custom fields and the location: why the last edit there was refused, empty when it was not.
        std::string customNote() const;
        std::string locationNote() const;
        std::size_t customRowCount() const { return shownRows_; }

        // Fires when contentHeight() changed, so the panel can fit it.
        newui::Delegate<MetadataTab> onContentHeightChanged;

    private:
        // @reflect ignore=true
        struct CustomRow {
            newui::SubView* holder = nullptr;
            newui::Label* name = nullptr;
            newui::TextField* value = nullptr;
            newui::Button* remove = nullptr;
        };

        void wireField(const char* name);
        void buildCustomRows();
        void layoutCustomRows();
        void setText(const char* name, const std::string& text);
        std::string textOf(const std::string& name) const;
        void setNote(const char* name, const std::string& text);
        void measure();

        SketchDocument& document_;
        newui::ScrollView* scroll_ = nullptr;
        newui::SubView* root_ = nullptr;
        newui::SubView* form_ = nullptr;
        newui::SubView* customArea_ = nullptr;
        newui::DropDownList* newType_ = nullptr;
        std::vector<CustomRow> customRows_;   // the first shownRows_ show the document's fields, the rest are hidden
        std::size_t shownRows_ = 0;
        float width_ = 0.0f;
        float height_ = 0.0f;
        float contentHeight_ = 0.0f;
        bool refreshing_ = false;
    };

}
