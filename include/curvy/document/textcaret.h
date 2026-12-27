#pragma once

#include "curvy/document/textlayout.h"

#include <blend2d/blend2d.h>

#include <cstddef>
#include <vector>

namespace curvy {

    // Where the characters of a laid out text are, with its kerning overrides as the Glyphs node applies them: what the caret, the selection
    // and a click on the text go by. Characters are code points of the whole text; places are the layout's. What nodes between the Text and
    // the Glyphs node move is not followed.
    // @reflect ignore=true
    class TextCarets {
    public:
        explicit TextCarets(const TextLayout& layout);

        // The caret before `character` (at most the end of the text), as an upright line of no width.
        BLBox caretAt(std::size_t character) const;
        // The line it is on; one a row was wrapped before is on the next row.
        std::size_t lineAt(std::size_t character) const;
        // The caret's character nearest to a point: in the line at its height, or the first or last one.
        std::size_t characterAt(const BLPoint& at) const;
        // The same in one line.
        std::size_t characterInLine(std::size_t line, double x) const;
        // Where a caret at the end of the line goes: before what it was wrapped at.
        std::size_t endOfLine(std::size_t line) const;
        std::size_t startOfLine(std::size_t line) const { return lines_[line].first; }
        std::size_t lineCount() const { return lines_.size(); }
        // What a selection of [from, to) covers, a box or more per line. A selected line break shows as a bit of space.
        std::vector<BLBox> boxes(std::size_t from, std::size_t to) const;

    private:
        struct Place {
            double left = 0.0;
            double right = 0.0;
            bool leftwards = false;   // read from right to left
        };
        struct Line {
            std::size_t first = 0;
            std::size_t end = 0;
            double left = 0.0;        // for a line with nothing in it
            double top = 0.0;
            double bottom = 0.0;
            bool wrapped = false;
            std::vector<Place> places;   // of [first, end)
        };

        double xIn(const Line& line, std::size_t character) const;

        std::vector<Line> lines_;   // never empty
        double breakWidth_ = 0.0;
    };

}
