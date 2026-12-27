#include "curvy/io/pdf/pdffont.h"

#include "curvy/base/utf8.h"
#include "curvy/io/textobject.h"

#include <algorithm>
#include <cctype>
#include <utility>
#include <vector>

namespace curvy::pdf {

    namespace {

        unsigned windowsAnsi(unsigned code) {
            static const unsigned high[32] = {0x20AC, 0x20,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                              0x2039, 0x0152, 0x20,   0x017D, 0x20,   0x20,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                              0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x20,   0x017E, 0x0178};
            return code >= 0x80 && code < 0xA0 ? high[code - 0x80] : code;
        }

        unsigned macRoman(unsigned code) {
            static const unsigned high[128] = {
                0xC4,   0xC5,   0xC7,   0xC9,   0xD1,   0xD6,   0xDC,   0xE1,   0xE0,   0xE2,   0xE4,   0xE3,   0xE5,   0xE7,   0xE9,   0xE8,
                0xEA,   0xEB,   0xED,   0xEC,   0xEE,   0xEF,   0xF1,   0xF3,   0xF2,   0xF4,   0xF6,   0xF5,   0xFA,   0xF9,   0xFB,   0xFC,
                0x2020, 0xB0,   0xA2,   0xA3,   0xA7,   0x2022, 0xB6,   0xDF,   0xAE,   0xA9,   0x2122, 0xB4,   0xA8,   0x2260, 0xC6,   0xD8,
                0x221E, 0xB1,   0x2264, 0x2265, 0xA5,   0xB5,   0x2202, 0x2211, 0x220F, 0x3C0,  0x222B, 0xAA,   0xBA,   0x3A9,  0xE6,   0xF8,
                0xBF,   0xA1,   0xAC,   0x221A, 0x192,  0x2248, 0x2206, 0xAB,   0xBB,   0x2026, 0xA0,   0xC0,   0xC3,   0xD5,   0x152,  0x153,
                0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0xF7,   0x25CA, 0xFF,   0x178,  0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
                0x2021, 0xB7,   0x201A, 0x201E, 0x2030, 0xC2,   0xCA,   0xC1,   0xCB,   0xC8,   0xCD,   0xCE,   0xCF,   0xCC,   0xD3,   0xD4,
                0xF8FF, 0xD2,   0xDA,   0xDB,   0xD9,   0x131,  0x2C6,  0x2DC,  0xAF,   0x2D8,  0x2D9,  0x2DA,  0xB8,   0x2DD,  0x2DB,  0x2C7};
            return code >= 0x80 && code < 0x100 ? high[code - 0x80] : code;
        }

        unsigned codeOf(const std::string& bytes) {
            unsigned code = 0;
            for (const char c : bytes) {
                code = code * 256u + (unsigned char)c;
            }
            return code;
        }

        // A code from a file, as an unsigned number a two-byte code can have.
        unsigned codeOf(const Object& number) {
            return unsigned(std::clamp(numberOf(&number, 0.0), 0.0, 65535.0));
        }

        // A font's name to compare by: lower case, letters and digits only, without the "PS" and "MT" of PostScript names.
        std::string plainName(const std::string& name) {
            std::string plain;
            for (const char c : asciiLower(name)) {
                if (std::isalnum(static_cast<unsigned char>(c)) != 0 || (static_cast<unsigned char>(c) & 0x80) != 0) {
                    plain += c;
                }
            }
            for (const char* ending : {"mt", "ps"}) {
                const std::string tail(ending);
                if (plain.size() > tail.size() + 2 && plain.compare(plain.size() - tail.size(), tail.size(), tail) == 0) {
                    plain.resize(plain.size() - tail.size());
                }
            }
            return plain;
        }

        const std::map<std::string, std::string>& installedFamilies() {
            static const std::map<std::string, std::string> families = [] {
                std::map<std::string, std::string> found;
                for (const std::string& family : textfonts::families()) {
                    found.emplace(plainName(family), family);
                }
                return found;
            }();
            return families;
        }

        struct NamedFace {
            std::string family;
            double weight = 400.0;
            bool italic = false;
        };

        // "TimesNewRomanPS-BoldItalicMT" and "Calibri,Bold": a family, then what the face is.
        NamedFace faceOf(const std::string& name) {
            NamedFace face;
            const std::size_t cut = name.find_first_of("-,");
            face.family = name.substr(0, cut);
            const std::string kind = cut == std::string::npos ? std::string() : asciiLower(name.substr(cut + 1));
            const auto says = [&kind](const char* word) { return kind.find(word) != std::string::npos; };
            face.italic = says("italic") || says("oblique") || kind == "it" || says("boldit") || says("lightit") || says("mediumit");
            static const std::pair<const char*, double> weights[] = {{"semibold", 600.0}, {"demi", 600.0},     {"extrabold", 800.0}, {"ultrabold", 800.0},
                                                                     {"extralight", 200.0}, {"ultralight", 200.0}, {"thin", 100.0},      {"light", 300.0},
                                                                     {"medium", 500.0},   {"black", 900.0},    {"heavy", 900.0},     {"bold", 700.0}};
            for (const auto& [word, weight] : weights) {
                if (says(word)) {
                    face.weight = weight;
                    break;
                }
            }
            return face;
        }

        // "TimesNewRomanPSMT" -> "Times New Roman": how the family is most likely called.
        std::string spacedName(std::string name) {
            for (const char* ending : {"MT", "PS"}) {
                const std::string tail(ending);
                if (name.size() > tail.size() + 2 && name.compare(name.size() - tail.size(), tail.size(), tail) == 0) {
                    name.resize(name.size() - tail.size());
                }
            }
            std::string spaced;
            for (std::size_t i = 0; i < name.size(); ++i) {
                const auto upper = [&name](std::size_t at) { return std::isupper(static_cast<unsigned char>(name[at])) != 0; };
                if (i > 0 && upper(i) && std::islower(static_cast<unsigned char>(name[i - 1])) != 0) {
                    spaced += ' ';
                }
                spaced += name[i];
            }
            return spaced;
        }

    }

    Font::Font(const File& file, const Object& dict) {
        const Object& subtype = file.get(dict, "Subtype");
        wide_ = subtype.isName("Type0");
        type3_ = subtype.isName("Type3");
        const Object& descendants = file.get(dict, "DescendantFonts");
        const Object& source = wide_ && !descendants.a.empty() ? file.resolve(descendants.a[0]) : dict;
        const Object& encoding = file.get(dict, "Encoding");
        macRoman_ = encoding.isName("MacRomanEncoding") || file.get(encoding, "BaseEncoding").isName("MacRomanEncoding");
        readProgram(file, source);
        std::string map, rest;
        const Object* toUnicode = dict.find("ToUnicode");
        if (toUnicode != nullptr && file.streamOf(*toUnicode, map, rest) && rest.empty()) {
            readToUnicode(map);
        }
        if (wide_) {
            readWideWidths(file, source);
        } else {
            readSimple(file, dict);
        }
        readName(file, dict, source);
    }

    void Font::readName(const File& file, const Object& dict, const Object& descendant) {
        const Object& descriptor = file.get(descendant, "FontDescriptor");
        const Object& encoding = file.get(dict, "Encoding");
        const unsigned flags = unsigned(std::clamp(numberOf(&file.get(descriptor, "Flags"), 32.0), 0.0, 4294967295.0));
        encoded_ = encoding.type == Object::Name || file.get(encoding, "BaseEncoding").type == Object::Name || (flags & 4u) == 0;

        std::string name = file.get(dict, "BaseFont").s;
        if (name.size() > 7 && name[6] == '+') {   // a subset's tag
            name = name.substr(7);
        }
        const std::string plain = plainName(name);
        if (plain == "symbol" || plain == "zapfdingbats") {
            encoded_ = false;   // each has an encoding of its own
        }
        const NamedFace face = faceOf(name);
        style_.bold = face.weight >= 600.0;
        style_.italic = face.italic || (flags & 64u) != 0;
        const std::string given = file.get(descriptor, "FontFamily").s;
        std::vector<std::string> candidates = {plain, plainName(face.family)};
        if (!given.empty()) {
            candidates.push_back(plainName(given));
        }
        static const std::pair<const char*, const char*> twins[] = {{"helvetica", "arial"}, {"times", "timesnewroman"}, {"courier", "couriernew"}};
        for (const auto& [standard, twin] : twins) {
            if (candidates[1] == standard) {
                candidates.emplace_back(twin);
            }
        }
        for (std::size_t i = 0; i < candidates.size() && !installed_; ++i) {
            const auto found = installedFamilies().find(candidates[i]);
            if (candidates[i].empty() || found == installedFamilies().end()) {
                continue;
            }
            style_.font = found->second;
            const bool variable = textfonts::variable(style_.font);
            if (i == 0) {   // the family has the weight in its name, or the face is the plain one
                style_.bold = false;
                installed_ = true;
            } else if (face.weight == 400.0 || face.weight == kBoldWeight) {
                installed_ = true;
            } else if (variable) {
                style_.bold = false;
                style_.weight = face.weight;
                installed_ = true;
            }
        }
        if (!installed_) {
            style_.font = given.empty() ? spacedName(face.family) : given;
        }
    }

    bool Font::tells(unsigned code) const {
        return characters_.count(code) != 0 || (!wide_ && !type3_ && code >= 32 && encoded_);
    }

    void Font::readProgram(const File& file, const Object& descendant) {
        const Object& descriptor = file.get(descendant, "FontDescriptor");
        missingWidth_ = numberOf(&file.get(descriptor, "MissingWidth"), missingWidth_);
        for (const char* key : {"FontFile2", "FontFile3", "FontFile"}) {
            const Object* ref = descriptor.find(key);
            std::string bytes, rest;
            if (ref != nullptr && file.streamOf(*ref, bytes, rest) && rest.empty()) {
                program_ = FontProgram::load(bytes);
            }
            if (program_) {
                break;
            }
        }
        const Object* map = descendant.find("CIDToGIDMap");
        std::string rest;
        if (wide_ && map != nullptr && (!file.streamOf(*map, cidToGid_, rest) || !rest.empty())) {
            cidToGid_.clear();
        }
    }

    void Font::readWideWidths(const File& file, const Object& descendant) {
        missingWidth_ = numberOf(&file.get(descendant, "DW"), 1000.0);
        const Object& widths = file.get(descendant, "W");
        std::size_t i = 0;
        while (i + 1 < widths.a.size()) {   // "first [w w w]" or "first last w"
            const unsigned first = codeOf(file.resolve(widths.a[i]));
            const Object& second = file.resolve(widths.a[i + 1]);
            if (second.type == Object::Arr) {
                for (std::size_t j = 0; j < second.a.size(); ++j) {
                    widths_[first + unsigned(j)] = numberOf(&file.resolve(second.a[j]), 0.0);
                }
                i += 2;
            } else if (i + 2 < widths.a.size()) {
                const double width = numberOf(&file.resolve(widths.a[i + 2]), 0.0);
                for (unsigned code = first; code <= codeOf(second); ++code) {
                    widths_[code] = width;
                }
                i += 3;
            } else {
                break;
            }
        }
    }

    void Font::readSimple(const File& file, const Object& dict) {
        unsigned code = 0;
        for (const Object& item : file.get(file.get(dict, "Encoding"), "Differences").a) {
            const Object& entry = file.resolve(item);
            if (entry.isNum()) {
                code = codeOf(entry);
            } else if (entry.type == Object::Name) {
                glyphNames_[code] = entry.s;
                if (const unsigned known = glyphNameToUnicode(entry.s)) {
                    std::string character;
                    appendUtf8(character, known);
                    characters_.emplace(code, character);
                }
                ++code;
            }
        }
        double unit = 1.0;
        if (type3_) {   // its widths are in a glyph space of its own
            const Object& matrix = file.get(dict, "FontMatrix");
            unit = matrix.a.empty() ? 1.0 : numberOf(&file.resolve(matrix.a[0]), 0.001) * 1000.0;
        }
        const unsigned first = codeOf(file.get(dict, "FirstChar"));
        const Object& widths = file.get(dict, "Widths");
        for (std::size_t i = 0; i < widths.a.size(); ++i) {
            widths_[first + unsigned(i)] = numberOf(&file.resolve(widths.a[i]), 0.0) * unit;
        }
    }

    void Font::readToUnicode(const std::string& map) {
        Lexer lexer(map);
        while (!lexer.atEnd()) {
            const Object word = lexer.parse(false);
            if (word.type != Object::Op) {
                continue;
            }
            const bool ranges = word.s == "beginbfrange";
            if (!ranges && word.s != "beginbfchar") {
                continue;
            }
            while (!lexer.atEnd()) {
                const Object low = lexer.parse(false);
                if (low.type != Object::Str) {
                    break;
                }
                const Object high = ranges ? lexer.parse(false) : low;
                const Object target = lexer.parse(false);
                const unsigned first = codeOf(low.s);
                const unsigned count = (std::min)(codeOf(high.s) - first, 65535u) + 1u;
                for (unsigned i = 0; i < count; ++i) {
                    if (target.type == Object::Str) {
                        characters_[first + i] = utf16beToUtf8(target.s, i);
                    } else if (i < target.a.size()) {
                        characters_[first + i] = utf16beToUtf8(target.a[i].s);
                    } else {
                        break;
                    }
                }
            }
        }
    }

    std::string Font::character(unsigned code) const {
        const auto known = characters_.find(code);
        if (known != characters_.end()) {
            return known->second;
        }
        std::string text;
        if (!wide_ && !type3_ && code >= 32) {
            appendUtf8(text, macRoman_ ? macRoman(code) : windowsAnsi(code));
        }
        return text;
    }

    double Font::width(unsigned code) const {
        const auto known = widths_.find(code);
        if (known != widths_.end()) {
            return known->second;
        }
        if (widths_.empty() && !wide_ && !embedded() && installed_ && tells(code)) {   // the fonts every reader has come without widths
            TextStyle style = style_;
            style.size = 1000.0;
            return advanceOf(character(code), style);
        }
        return missingWidth_;
    }

    unsigned Font::glyphIndex(unsigned code) const {
        if (wide_) {
            if (cidToGid_.empty()) {
                return program_->glyphForCid(code);
            }
            const std::size_t at = 2 * std::size_t(code);
            return at + 1 < cidToGid_.size() ? ((unsigned char)cidToGid_[at] << 8) | (unsigned char)cidToGid_[at + 1] : 0u;
        }
        unsigned unicode = macRoman_ ? macRoman(code) : windowsAnsi(code);
        const auto name = glyphNames_.find(code);
        if (name != glyphNames_.end()) {
            if (const unsigned glyph = program_->glyphForName(name->second)) {
                return glyph;
            }
            if (const unsigned known = glyphNameToUnicode(name->second)) {
                unicode = known;
            }
        }
        const unsigned glyph = unicode >= 32 ? program_->glyphForUnicode(unicode) : 0u;
        return glyph != 0 ? glyph : program_->glyphForCode(code);
    }

    const BLPath* Font::glyph(unsigned code) {
        if (!program_) {
            return nullptr;
        }
        const auto known = glyphs_.find(code);
        if (known != glyphs_.end()) {
            return known->second.found ? &known->second.path : nullptr;
        }
        Glyph& glyph = glyphs_[code];
        const unsigned index = glyphIndex(code);
        glyph.found = index != 0 && program_->outline(index, glyph.path);
        return glyph.found ? &glyph.path : nullptr;
    }

}
