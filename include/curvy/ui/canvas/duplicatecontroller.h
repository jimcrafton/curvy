#pragma once

#include "curvy/document/noderef.h"
#include "curvy/document/sketchdocument.h"

#include <newui/component.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    class SelectionModel;

    // edit.duplicate (ED-02, docs/editing-and-shapes-plan.md): duplicates the selection, selects the copies and remembers them. When the
    // next step only moves exactly those copies (their translation, by the same amount each), the next duplicate of them repeats that
    // move: it uses the copies' whole offset from their originals, and keeps it while it is pressed again. Any other step, a selection
    // change or an undo forgets it. Owned by the CanvasInputController.
    // @reflect ignore=true
    class DuplicateController : public newui::Component {
    public:
        DuplicateController(SketchDocument& document, SelectionModel& selection);

        // Duplicates the selected items (SketchDocument::duplicateItems) by the remembered offset when the selection is the copies made
        // last and nothing but their move came after, otherwise by (dx, dy), and selects the copies.
        SketchDocument::DuplicateResult duplicateSelection(float dx, float dy);
        // Copies made elsewhere (the Select tool's Alt-drag, one undo step) that now stand (dx, dy) from their originals and are selected:
        // the next duplicate of them repeats that offset, as after duplicateSelection and a move.
        void remember(const std::vector<NodeRef>& copies, float dx, float dy);
        // The offset the next duplicate of the selected copies uses; none when nothing is remembered.
        std::optional<std::pair<float, float>> repeatOffset() const;

    private:
        // The translation of each copy and the rest of its transform, read now; false when a copy is gone.
        bool readTransforms(std::vector<std::map<std::string, float>>& out);
        void stepRecorded();
        void forget();

        SketchDocument& document_;
        SelectionModel& selection_;
        bool tracking_ = false;
        bool selecting_ = false;
        std::vector<NodeRef> copies_;
        std::vector<NodeRef> selected_;                          // the items selected right after the copies were (itemOf each)
        std::vector<std::map<std::string, float>> transforms_;   // each copy's transform when last checked
        std::size_t depth_ = 0;                                  // the undo depth when last checked
        float dx_ = 0.0f;                                        // the copies' offset from their originals
        float dy_ = 0.0f;
    };

}
