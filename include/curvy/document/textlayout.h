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
        BLBox box = BLBox(0.0, 0.0, 0.0, 0.0);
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

    // One axis of a variable font: its tag ("wght", "wdth", "slnt", "opsz", or one of the font's own such as "GRAD"), its name and its range.
    // @reflect ignore=true
    struct TextAxis {
        std::string tag;
        std::string name;
        double lowest = 0.0;
        double standard = 0.0;
        double highest = 0.0;
        bool hidden = false;   // the font asks not to offer it
    };

    // Values of a font's axes by tag.
    using AxisValues = std::vector<std::pair<std::string, double>>;
    // "GRAD:80,CASL:0.5"; sorted by tag, each once. What cannot be read is skipped.
    AxisValues axisValuesFromText(const std::string& text);
    std::string axisValuesToText(const AxisValues& values);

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
        // What a variable font is set to, each kept in the font's range; a font without the axis takes no notice.
        double weight = 400.0;       // wght; bold makes it at least kBoldWeight
        double fontWidth = 100.0;    // wdth, percent
        double slant = 0.0;          // slnt, degrees; most fonts lean right below 0
        double opticalSize = 0.0;    // opsz, points; 0 leaves the font's own
        AxisValues axes;             // the axes that are the font's own
    };

    // The weight bold stands for in a variable font.
    inline constexpr double kBoldWeight = 700.0;
    // The weight a text is drawn with where its font has that axis.
    double weightOf(const TextStyle& style);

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
    // The same for a text (UTF-8) that became another, when only the two are known: what they begin and end with alike stayed. Where more than one
    // place fits (an A typed beside an A), it is the one that keeps the most overrides.
    KerningOverrides kerningAfterChange(const KerningOverrides& overrides, const std::string& before, const std::string& after);

    // Point text: lines end at \n, the first baseline is y = 0. In a box: lines also wrap at its width, and the box's top left corner is
    // (0, 0), the first line hanging from its top. Without a character there is still one line.
    TextLayout layoutText(const std::string& text, const TextStyle& style, const KerningOverrides& overrides = {});

    // The faces that text is made of, kept for the life of the program, and its shaped lines and outlines, kept up to a limit. Any thread may
    // call these.
    namespace textfonts {

        // Whether a font family is there; one that is not is drawn in substitute().
        bool available(const std::string& family);
        const std::string& substitute();
        // The installed families by name, each once.
        const std::vector<std::string>& families();

        // The axes of the face a text of this style is drawn with; empty when that is no variable font.
        std::vector<TextAxis> axes(const TextStyle& style);
        // What the style sets one of them to, kept in its range.
        double axisValue(const TextStyle& style, const TextAxis& axis);

        // What kind of letters a family has, as the font itself says or else its name. Other when neither does.
        enum class Kind { Other, Serif, Sans, Mono, Script, Display, Symbol };
        Kind kind(const std::string& family);
        // Whether the family has an axis to set.
        bool variable(const std::string& family);

        // The face named in TextLayout::faces, or by a font's full name; invalid when there is none. A name of TextLayout::faces may end in the
        // axis values the face is drawn with ("Bahnschrift@wght:700"), which outline() applies and a BLFontFace does not have.
        BLFontFace face(const std::string& name);
        std::shared_ptr<const GlyphOutline> outline(const std::string& face, std::uint32_t glyph);
        // The glyphs a face has for characters (UTF-8), each on its own; those it lacks are left out.
        std::vector<std::uint32_t> glyphsFor(const std::string& face, const std::string& characters);

        // How many lines have been shaped and outlines read, rather than found again.
        std::size_t shapedCount();
        std::size_t outlinedCount();

        // The lines and outlines kept now, about how many bytes they take, and how many they may: past that the ones not used for the longest go.
        // @reflect ignore=true
        struct CacheUse {
            std::size_t lines = 0;
            std::size_t outlines = 0;
            std::size_t bytes = 0;
            std::size_t limit = 0;
        };
        CacheUse cacheUse();

    }

}
