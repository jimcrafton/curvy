#include "curvy/ui/dialogs/newdocumentdialog.h"

#include "curvy/ui/dialogs/newdocumentdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/controls.h>
#include <newui/dialogs.h>

#include <vector>

namespace curvy {

    using namespace newui;

    namespace {
        enum class Use { NewDocument, Setup, Artboard };

        bool showDialog(Frame& owner, NewDocumentModel& model, Use use, bool nameEditable = true) {
            Dialog dialog;
            dialog.setName("newdocument");
            if (!Bundle::instance().loadDialog(dialog)) {
                return false;
            }
            NewDocumentModel working;
            working.assign(model);
            newdocdialog::Session session(dialog.rootView(), working);
            session.wire([&dialog](DialogResult result) { dialog.close(result); });
            session.start();
            if (use != Use::NewDocument) {
                dialog.setTitle(use == Use::Setup ? "Document Setup" : "New Artboard");
                auto* ok = dynamic_cast<Button*>(dialog.rootView().findView("createButton"));
                if (ok != nullptr && use == Use::Setup) {
                    ok->setText("OK");
                }
                std::vector<const char*> disabled = {"categoryControl", "presetList"};
                if (use == Use::Artboard) {
                    disabled.insert(disabled.end(), {"colorModeControl", "ppiField", "ppiPresetCombo"});
                }
                for (const char* name : disabled) {
                    if (auto* control = dynamic_cast<Control*>(dialog.rootView().findView(name))) {
                        control->setEnabled(false);
                    }
                }
                if (auto* nameBox = dynamic_cast<Control*>(dialog.rootView().findView("newDocumentName"))) {
                    nameBox->setEnabled(nameEditable);
                }
            }
#ifdef CURVY_GUI_AUTOMATION
            dialog.rootView().setName("newDocumentRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
            Automation::expose(dialog.rootView());   // so a GUI test can reach the dialog's views while it is open
#endif
            if (dialog.showModal(&owner) != DialogResult::Ok) {
                return false;
            }
            model.assign(working);
            return true;
        }
    }

    bool newdocdialog::runSetup(Frame& owner, NewDocumentModel& model, bool nameEditable) {
        return showDialog(owner, model, Use::Setup, nameEditable);
    }

    bool newdocdialog::runArtboard(Frame& owner, NewDocumentModel& model) {
        return showDialog(owner, model, Use::Artboard);
    }

    bool newdocdialog::run(Frame& owner, NewDocumentModel& model) {
        return showDialog(owner, model, Use::NewDocument);
    }

}
