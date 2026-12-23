#pragma once

#include "curvy/ui/dialogs/newdocumentmodel.h"

#include <newui/frame.h>

// The New Document dialog (Resources/newdocument.newui, generated from mockup/new-document-dialog.html):
// loads it into a newui::Dialog, mirrors `model` into its controls and the controls' edits back into
// the model, and runs it modally over `owner`.
namespace curvy::newdocdialog {

    // True when the user pressed Create (model then holds the choices); false on Cancel/close or if the
    // dialog file cannot be loaded. `model` is the starting state either way.
    bool run(newui::Frame& owner, NewDocumentModel& model);

    // Document Setup: the same dialog changing an existing document's page - titled "Document Setup", the
    // button says OK, and the name and the starting shapes are disabled (they only make sense for a new one).
    // The name box is editable only when `nameEditable` (an unsaved document; a saved one is named by its file).
    bool runSetup(newui::Frame& owner, NewDocumentModel& model, bool nameEditable);

    // New Artboard: the same dialog asking for an artboard's name, size and background; what belongs to the document (the starting
    // shapes, colour mode and resolution) is disabled.
    bool runArtboard(newui::Frame& owner, NewDocumentModel& model);

}
