#pragma once

#include "curvy/io/drawnpictures.h"

#include <newui/frame.h>

#include <cstddef>
#include <string>

// The export check (Resources/exportCheck.newui, from docs/mockups/exportCheck.html): what an export draws as a picture, asked about before its
// file is written. Runs modally over `owner`.
namespace curvy::exportcheckdialog {

    enum class Answer { Cancel, Export, Show };

    // @reflect ignore=true
    struct Choice {
        Answer answer = Answer::Cancel;
        int resolution = 144;     // of the pictures, in pixels to the inch; what it is now, and with Export what it is to be
        std::size_t shown = 0;    // with Show: which of the entries
    };

    // `format` is the format's name ("SVG"), `target` the file's. Cancel when the dialog file cannot be loaded.
    Choice run(newui::Frame& owner, const std::string& format, const std::string& target, const DrawnPictures& pictures, int resolution);

}
