#pragma once

#include "curvy/document/noderef.h"
#include "curvy/services/scrubdesignmodel.h"
#include "curvy/services/settings.h"

#include <newui/controls.h>
#include <newui/delegate.h>
#include <newui/subview.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace jitnodes {
    class NodeRegistry;
}

namespace curvy {

    class CanvasView;
    class SelectScrub;
    class SelectionModel;
    class SketchDocument;

    // The scrub designer's sample (docs/scrub-designer-plan.md, stage 3): a blank document with a filled and stroked circle; a generator type
    // (a node with no inputs) takes the circle's place, any other type goes between the circle and the stroke. Returns the fill node; invalid
    // when the type cannot go into a shape (the circle stays as it is then).
    NodeRef buildScrubSample(SketchDocument& document, const std::string& type);

    // The scrub designer's content (Resources/scrubDesigner.newui, docs/mockups/scrubDesigner.html): the node types on the left, a sample shape
    // of the picked type in the middle with the real chip (SelectScrub on a canvas of its own) and the type's entries under it, and the
    // entry's inspector, problems and coverage on the right. It edits its own ScrubDesignModel (a draft); whoever shows it saves the draft
    // (onSave). Owned by the window it sits in.
    // @reflect ignore=true
    class ScrubDesigner : public newui::SubView {
    public:
        explicit ScrubDesigner(const jitnodes::NodeRegistry& nodeTypes);

        ScrubDesignModel& model() { return *model_; }
        CanvasView& preview() { return *canvas_; }
        SketchDocument& sample() { return *sample_; }
        SelectScrub& scrub() { return *scrub_; }

        // Draws everything again from the model.
        void refresh();
        // The type list's rows, as node types ("" for a heading).
        const std::vector<std::string>& listedTypes() const { return typeIds_; }
        void setFilter(const std::string& text);
        // Lists every type of the three groups with something to scrub, not only those with entries.
        void setShowAll(bool all);
        // Try it: a key the sample's chip shows scrubs while held, as on the canvas. Off, the chip only shows.
        void setTrying(bool trying);
        bool trying() const { return trying_; }
        void setHints(Settings::ScrubHints hints);
        // The inspector's fields go to the picked entry (what Enter or leaving a field does); "" or why not.
        std::string applyInspector();
        // The entry list's "add" choices, as ids (ScrubSet::availableIds).
        const std::vector<std::string>& addable() const { return addIds_; }
        // A line in the footer.
        void say(const std::string& text);
        // "This shape adds" (stage 4): the keys the shape named `shape` gives through its own nodes' tags, read-only. Hidden with no shape.
        void setShapeAdds(const std::optional<std::string>& shape, const std::vector<std::string>& rows);
        const std::vector<std::string>& shapeAdds() const { return shapeAdds_; }

        newui::Delegate<ScrubDesigner> onSave;
        newui::Delegate<ScrubDesigner> onRevert;
        newui::Delegate<ScrubDesigner> onShowFile;
        newui::Delegate<ScrubDesigner> onSaveDefault;

    protected:
        void beforeDestruction() override;

    private:
        newui::View* find(const char* name) const;
        template <typename T> T* control(const char* name) const { return dynamic_cast<T*>(find(name)); }
        std::string text(const char* name) const;
        void setText(const char* name, const std::string& value);
        void setPlaceholder(const char* name, const std::string& value);
        void setLabel(const char* name, const std::string& value);
        void click(const char* name, void (ScrubDesigner::*handler)());
        void act(const std::string& error);
        void wireLists();
        void wireButtons();
        void wireInspector();
        void wireFooter();
        void wirePreview();
        void focusSample();
        void showTab(int tab);
        void refreshTypes();
        void refreshEntries();
        void refreshInspector();
        void refreshProblems();
        void refreshCoverage();
        void refreshSample();
        void refreshFooter();
        void undo();
        void redo();
        void resetType();
        void addEntry();
        void moveUp();
        void moveDown();
        void removeEntry();
        void toggleKey();
        void resetEntry();
        void toggleShowAll();
        void toggleTry();
        void hintsFull();
        void hintsKeys();
        void tabProblems();
        void tabCoverage();

        const jitnodes::NodeRegistry& nodeTypes_;
        newui::SubView* content_ = nullptr;
        ScrubDesignModel* model_ = nullptr;
        SketchDocument* sample_ = nullptr;
        SelectionModel* selection_ = nullptr;
        CanvasView* canvas_ = nullptr;
        Settings settings_;
        std::unique_ptr<SelectScrub> scrub_;   // the sample canvas's chip, as the Select tool has it
        newui::ListView* typeList_ = nullptr;
        newui::ListView* entryList_ = nullptr;
        newui::ListView* problemList_ = nullptr;
        newui::ListView* coverageList_ = nullptr;
        std::vector<std::string> shapeAdds_;
        newui::DropDownList* addWhat_ = nullptr;
        newui::DropDownList* part_ = nullptr;
        std::vector<std::string> typeIds_;
        std::vector<std::string> addIds_;
        std::vector<std::string> problemTypes_;
        std::string filter_;
        std::string sampleType_;   // the type the sample was built for
        bool showAll_ = false;
        bool trying_ = false;
        bool updating_ = false;
        int tab_ = 0;
    };

}
