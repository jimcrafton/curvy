#include "curvy/ui/dialogs/pdfpagesdialog.h"

#include "curvy/io/fileformat.h"
#include "curvy/ui/dialogs/pdfpagesdialogsession.h"

#ifdef CURVY_GUI_AUTOMATION
#include <newui/automation.h>
#endif
#include <newui/bundle.h>
#include <newui/dialogs.h>

#include <numeric>

namespace curvy {

    using namespace newui;

    bool pdfpagesdialog::pagesFor(Mode mode, const std::string& text, std::size_t pageCount, std::vector<int>& pages, std::string& problem) {
        problem.clear();
        if (mode == Mode::all) {
            pages.clear();
            return true;
        }
        std::vector<int> read;
        std::string why;
        const bool reads = parsePageList(text, pageCount, read, why);
        if (mode == Mode::listed) {
            if (!reads) {
                problem = "The page list cannot be used: " + why + ".";
                return false;
            }
            pages = read;
            return true;
        }
        if (text.find_first_not_of(" 0123456789") != std::string::npos || text.find_first_of("0123456789") == std::string::npos) {
            problem = "Enter how many pages to import, for example 5.";
            return false;
        }
        if (!reads || read.size() != 1) {
            problem = "The file has " + std::to_string(pageCount) + " pages; enter a number from 1 to " + std::to_string(pageCount) + ".";
            return false;
        }
        pages.resize(std::size_t(read.front()));
        std::iota(pages.begin(), pages.end(), 1);
        return true;
    }

    bool pdfpagesdialog::run(Frame& owner, const std::string& fileName, std::size_t pageCount, std::vector<int>& pages) {
        Dialog dialog;
        dialog.setName("pdfpagesdialog");
        if (!Bundle::instance().loadDialog(dialog)) {
            return false;
        }
        dialog.setTitle("Import PDF Pages");
        pdfpagesdialog::Session session(dialog.rootView(), fileName, pageCount);
        session.wire([&dialog](DialogResult result) { dialog.close(result); });
#ifdef CURVY_GUI_AUTOMATION
        dialog.rootView().setName("pdfPagesRoot");   // the workspace's own root is "rootview" too, and the driver finds the first
        Automation::expose(dialog.rootView());
#endif
        if (dialog.showModal(&owner) != DialogResult::Ok) {
            return false;
        }
        pages = session.pages();
        return true;
    }

}
