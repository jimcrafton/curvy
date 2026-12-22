#pragma once

#include <newui/frame.h>

#include <cstddef>
#include <string>
#include <vector>

// The page dialog (Resources/pdfpagesdialog.newui, from docs/mockups/pdfpagesdialog.html), asked before a file with more than one page is
// opened or placed: all pages, the first N, or a list such as "1,5,10" or "2-4, 9". Runs modally over `owner`.
namespace curvy::pdfpagesdialog {

    enum class Mode { all, first, listed };

    // True when the user pressed Import; `pages` then holds the page numbers (empty for all pages). False on Cancel or when the dialog file
    // cannot be loaded.
    bool run(newui::Frame& owner, const std::string& fileName, std::size_t pageCount, std::vector<int>& pages);

    // What a choice in the dialog means: the page numbers for `mode` and the text of its field (empty for Mode::all). False, with
    // `problem` saying what is wrong, when the text cannot be used.
    bool pagesFor(Mode mode, const std::string& text, std::size_t pageCount, std::vector<int>& pages, std::string& problem);

}
