#include "curvy/ui/dialogs/exportoptionsdialog.h"

#include "curvy/ui/dialogs/exportoptionsdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/controls.h>
#include <newui/dialogs.h>

namespace curvy {

    using namespace newui;

    bool exportoptionsdialog::run(Frame& owner, const std::string& heading, const std::string& target, const std::vector<FormatOption>& options,
                                  FormatOptions& values) {
        Dialog dialog;
        dialog.setName("exportOptions");
        if (!Bundle::instance().loadDialog(dialog)) {
            return false;
        }
        dialog.setTitle("Export");
        exportoptionsdialog::Session session(dialog.rootView(), options, values);
        session.wire([&dialog](DialogResult result) { dialog.close(result); });
        dialog.rootView().updateLayout();   // the rows take the options area's width
        session.start(heading, target);
        RECT outer{};   // a dialog's bounds are its outer window, so an empty client area gives what the title bar and borders take
        ::AdjustWindowRectEx(&outer, WS_POPUPWINDOW | WS_CAPTION, FALSE, WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE);
        if (const float grow = session.overflow(float(outer.bottom - outer.top)); grow > 0.0f) {
            const Rect bounds = dialog.getBounds();
            dialog.setBounds(Rect(bounds.left(), bounds.top(), bounds.width(), bounds.height() + grow));
        }
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("exportOptionsRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(dialog.rootView());
#endif
        if (dialog.showModal(&owner) != DialogResult::Ok) {
            return false;
        }
        values = session.values();
        return true;
    }

}
