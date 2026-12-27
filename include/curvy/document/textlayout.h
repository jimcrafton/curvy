#pragma once

#include <blend2d/blend2d.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace curvy {

    // The outline of a glyph for text of size 1, its origin at (0, 0), y down: closed cubic contours, 3n points each (anchor, out handle, in
    // handle, anchor ...). Empty for a space.
    // @reflect ignore=true
    struct GlyphOutline {
        std::vector<BLPoint> points;
        std::vector<std::uint32_t> contours;   // how many points each has
    };

    // One glyph of a laid out text.
    // @reflect ignore=true
    struct LaidGlyph {
        std::uint32_t id = 0;
        std::size_t face = 0;        // in TextLayout::faces
        double size = 0.0;
        double x = 0.0, y = 0.0;     // its origin, for a text that starts at (0, 0)
        double advance = 0.0;        // to where the next one starts, tracking included
        std::size_t character = 0;   // code points of the text before it, line breaks included
        std::size_t word = 0;        // words are separated by white space, which counts to the word before it
        std::size_t line = 0;
        double kern = 0.0;           // the override before it, in 1/1000 of the size; x and advance do not have it
    };

    // A line as it is drawn: a paragraph (up to a \n), or one row of a paragraph wrapped in a box.
    // @reflect ignore=true
    struct LaidLine {
        std::size_t first = 0;     // the characters in it: [first, end), its \n not among them
        std::size_t end = 0;
        std::size_t filled = 0;    // the end without the white space it was wrapped at, which is not kerned
        double left = 0.0;       // where it starts and how wide it is, both without overrides; white space it was wrapped at does not count
        double width = 0.0;
        double baseline = 0.0;
        bool wrapped = false;      // the paragraph goes on in the next line
    };

    // @reflect ignore=true
    struct TextLayout {
        std::vector<std::string> faces;   // names for textfonts::face()
        std::vector<LaidGlyph> glyphs;
        std::vector<LaidLine> lines;
        double ascent = 0.0;              // of the font, at the text's size
        double descent = 0.0;
        double xHeight = 0.0;
        double capHeight = 0.0;
        double tracking = 0.0;            // points between letters
        double align = 0.0;               // TextStyle::align
        std::size_t shown = 0;            // the lines that fit the box; the rest are laid out but not to be drawn
        bool missingFont = false;

        bool overflows() const { return shown < lines.size(); }
    };

    // @reflect ignore=true
    struct TextStyle {
        std::string font;
        bool bold = false;
        bool italic = false;
        double size = 48.0;
        double tracking = 0.0;   // 1/1000 of the size, between letters
        double leading = 1.2;    // from baseline to baseline, times the size
        double baseline = 0.0;   // points the lines are raised by; what fits a box goes by the lines unraised
        double align = 0.0;      // 0 left, 0.5 centre, 1 right of x = 0, or in the box
        bool justify = false;    // in a box: wrapped lines are spread to its width
        bool autoKern = true;    // the font's own pair kerning
        bool area = false;       // wrapped in a box of width by height
        double width = 0.0;
        double height = 0.0;
    };

    // Overrides of pair kerning: the character (code point of the whole text) a gap is before, and how much wider it is in 1/1000 of the size.
    using KerningOverrides = std::vector<std::pair<std::size_t, double>>;

    // "3:-40,7:20"; sorted by character. What cannot be read is skipped.
    KerningOverrides kerningFromText(const std::string& text);
    std::string kerningToText(const KerningOverrides& overrides);
    // How far the editor lets a gap be kerned by hand.
    inline constexpr double kLowestKerning = -500.0;
    inline constexpr double kHighestKerning = 1000.0;
    // What the gap before a character is changed by; 0 without an override.
    double kerningAt(const KerningOverrides& overrides, std::size_t character);
    // The overrides with that gap's set to a whole number of thousandths; 0 takes it out.
    KerningOverrides kerningWith(KerningOverrides overrides, std::size_t character, double amount);
    // The overrides of a text in which `removed` characters from `at` gave way to `inserted` others: those after go along, and those of
    // pairs that are no longer beside each other are gone.
    KerningOverrides kerningAfterEdit(const KerningOverrides& overrides, std::size_t at, std::size_t removed, std::size_t inserted);

    // Point text: lines end at \n, the first baseline is y = 0. In a box: lines also wrap at its width, and the box's top left corner is
    // (0, 0), the first line hanging from its top. Without a character there is still one line.
    TextLayout layoutText(const std::string& text, const TextStyle& style, const KerningOverrides& overrides = {});

    // The faces and shapes that text is made of, kept for the life of the program. Any thread may call these.
    namespace textfonts {

        // Whether a font family is there; one that is not is drawn in substitute().
        bool available(const std::string& family);
        const std::string& substitute();
        // The installed families by name, each once.
        const std::vector<std::string>& families();

        // The face named in TextLayout::faces, or by a font's full name; invalid when there is none.
        BLFontFace face(const std::string& name);
        std::shared_ptr<const GlyphOutline> outline(const std::string& face, std::uint32_t glyph);

        // How many lines have been shaped and outlines read, rather than found again.
        std::size_t shapedCount();
        std::size_t outlinedCount();

    }

}
