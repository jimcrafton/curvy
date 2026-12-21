#pragma once

#include "curvy/io/fileformat.h"

#include <newui/frame.h>

#include <string>
#include <vector>

// The export options dialog (Resources/exportOptions.newui, from docs/mockups/exportOptions.html): one dialog for every format, a row per
// FormatOption the format describes. Runs modally over `owner`.
namespace curvy::exportoptionsdialog {

    // True when the user pressed Export: `values` then holds every option as chosen. False on Cancel or when the dialog file cannot be
    // loaded; `values` is the starting state either way. `heading` names the format ("SVG options"), `target` the file.
    bool run(newui::Frame& owner, const std::string& heading, const std::string& target, const std::vector<FormatOption>& options,
             FormatOptions& values);

}
