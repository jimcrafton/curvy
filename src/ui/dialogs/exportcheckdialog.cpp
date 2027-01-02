#include "curvy/ui/dialogs/exportcheckdialog.h"

#include "curvy/ui/dialogs/exportcheckdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/dialogs.h>

namespace curvy {

    using namespace newui;

    exportcheckdialog::Choice exportcheckdialog::run(Frame& owner, const std::string& format, const std::string& target, const DrawnPictures& pictures,
                                                     int resolution) {
        Dialog dialog;
        dialog.setName("exportCheck");
        if (!Bundle::instance().loadDialog(dialog)) {
            return Choice();
        }
        dialog.setTitle("Export");
        exportcheckdialog::Session session(dialog.rootView(), format, target, pictures, resolution);
        session.wire([&dialog](DialogResult result) { dialog.close(result); });
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("exportCheckRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(dialog.rootView());
#endif
        return dialog.showModal(&owner) == DialogResult::Ok ? session.choice() : Choice();
    }

}
