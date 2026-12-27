#pragma once

// A PDF font dictionary: which glyph, character and width each code of a text string stands for.

#include "curvy/document/textlayout.h"
#include "curvy/io/pdf/fontprogram.h"
#include "curvy/io/pdf/pdfobjects.h"

#include <blend2d/blend2d.h>

#include <map>
#include <memory>
#include <string>

namespace curvy::pdf {

    // @reflect ignore=true
    class Font {
    public:
        Font(const File& file, const Object& dict);

        bool wide() const { return wide_; }              // two-byte codes (Type0)
        bool type3() const { return type3_; }            // glyphs are drawings, not outlines
        bool embedded() const { return program_ != nullptr; }

        // The character `code` shows, as UTF-8; empty when the font does not say.
        std::string character(unsigned code) const;
        // The advance, in thousandths of the font size.
        double width(unsigned code) const;
        // The outline in em units, y up; null when the embedded font has none for the code.
        const BLPath* glyph(unsigned code);

        // Whether character() is what the file says rather than a guess: a symbolic font without an encoding may show anything.
        bool tells(unsigned code) const;
        // The font to write its text in: its family, bold, italic and weight. The fonts every PDF reader has (Helvetica, Times, Courier)
        // become the installed ones with their widths.
        const TextStyle& style() const { return style_; }
        // Whether that font is here, in this weight; without it the text is drawn in a substitute.
        bool installed() const { return installed_; }

    private:
        void readName(const File& file, const Object& dict, const Object& descendant);
        void readProgram(const File& file, const Object& descendant);
        void readWideWidths(const File& file, const Object& descendant);
        void readSimple(const File& file, const Object& dict);
        void readToUnicode(const std::string& map);
        unsigned glyphIndex(unsigned code) const;

        struct Glyph {
            bool found = false;
            BLPath path;
        };

        bool wide_ = false;
        bool type3_ = false;
        bool macRoman_ = false;
        bool encoded_ = false;       // the file names an encoding, or says the font has the standard characters
        bool installed_ = false;
        TextStyle style_;
        double missingWidth_ = 500.0;
        std::map<unsigned, std::string> characters_;   // from ToUnicode, then /Differences
        std::map<unsigned, double> widths_;
        std::map<unsigned, std::string> glyphNames_;   // from /Differences
        std::string cidToGid_;                         // a CIDToGIDMap stream; empty is the identity
        std::shared_ptr<FontProgram> program_;
        std::map<unsigned, Glyph> glyphs_;
    };

}
