#pragma once

// A PDF font dictionary: which glyph, character and width each code of a text string stands for.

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

    private:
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
        double missingWidth_ = 500.0;
        std::map<unsigned, std::string> characters_;   // from ToUnicode, then /Differences
        std::map<unsigned, double> widths_;
        std::map<unsigned, std::string> glyphNames_;   // from /Differences
        std::string cidToGid_;                         // a CIDToGIDMap stream; empty is the identity
        std::shared_ptr<FontProgram> program_;
        std::map<unsigned, Glyph> glyphs_;
    };

}
