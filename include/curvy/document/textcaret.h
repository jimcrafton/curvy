#pragma once

#include "curvy/document/textlayout.h"

#include <blend2d/blend2d.h>

#include <cstddef>
#include <string>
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

        // The space between two letters that stand beside each other in a line.
        struct Gap {
            std::size_t character = 0;   // whose kerning override it is
            std::size_t left = 0;        // the characters at its sides, as drawn
            std::size_t right = 0;
            std::size_t line = 0;
            double x = 0.0;              // its middle
            double space = 0.0;          // what tracking and the override put in it
            double beside = 0.0;         // how wide the narrower letter at its sides is
            double top = 0.0;
            double bottom = 0.0;
        };
        // One letter, or those a font draws as one.
        struct Letter {
            std::size_t first = 0;
            std::size_t end = 0;
            std::size_t line = 0;
            double moved = 0.0;   // by the overrides, from where the layout has its glyphs
            BLBox box;
        };
        const std::vector<Gap>& gaps() const { return gaps_; }
        const std::vector<Letter>& letters() const { return letters_; }
        const Gap* gapOf(std::size_t character) const;
        // The gap a caret before `character` stands in; null at the ends of a line and inside letters drawn as one.
        const Gap* gapAtCaret(std::size_t character) const;
        // The gap whose middle is within `reach` of the point, less between narrow letters so that they can still be pointed at.
        const Gap* gapAt(const BLPoint& at, double reach) const;
        const Letter* letterAt(const BLPoint& at) const;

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
        std::size_t lineAtHeight(double y) const;

        std::vector<Line> lines_;   // never empty
        std::vector<Gap> gaps_;
        std::vector<Letter> letters_;
        double breakWidth_ = 0.0;
    };

    // The two letters of a gap, "A|V" (a space as an open box).
    std::string kerningPair(const std::string& text, const TextCarets::Gap& gap);
    // "A|V +20", or "A|V -40" with a minus sign.
    std::string kerningLabel(const std::string& text, const TextCarets::Gap& gap, double amount);

}
