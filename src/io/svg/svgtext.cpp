#include "curvy/io/svg/svgtext.h"

#include "curvy/base/utf8.h"
#include "curvy/io/svg/svgsyntax.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <map>
#include <sstream>
#include <utility>

namespace curvy::svg {

    namespace {

        constexpr double kMostKern = 1000.0;    // 1/1000 of the size; a wider gap starts another text
        constexpr double kLeastKern = 1.0;
        constexpr std::size_t kMostEmptyLines = 5;

        // The characters [first, last) of one format on one baseline.
        struct Run {
            TextBlock block;
            bool chunkStart = false;   // text-anchor aligns the runs from one of these to the next together
        };

        bool blank(const std::string& text) {
            return text.find_first_not_of(" \n") == std::string::npos;
        }

        class BlockBuilder {
        public:
            BlockBuilder(const std::vector<TextCharacter>& characters, const std::vector<TextFormat>& formats)
                : characters_(characters), formats_(formats) {}

            std::vector<TextBlock> build() {
                for (std::size_t first = 0; first < characters_.size();) {
                    first = addRun(first);
                }
                alignChunks();
                return joinedLines();
            }

        private:
            // Whether the text goes on past this character: the same line, and any place of its own is a matter of kerning.
            bool goesOn(std::size_t at) const {
                const TextCharacter& before = characters_[at - 1];
                const TextCharacter& c = characters_[at];
                if (c.format != before.format || c.path != before.path || c.dy.value_or(0.0) != 0.0) {
                    return false;
                }
                const TextStyle& style = formats_[c.format].style;
                if (c.y && std::fabs(*c.y - penY_) > 1e-4 * style.size) {
                    return false;
                }
                return !(c.x || c.y) || (c.x && style.align == 0.0 && c.path < 0);
            }

            std::size_t addRun(std::size_t first) {
                const TextCharacter& start = characters_[first];
                const TextFormat& format = formats_[start.format];
                const TextStyle& style = format.style;
                const bool newPath = start.path >= 0 && (first == 0 || characters_[first - 1].path != start.path);
                if (newPath) {
                    penX_ = 0.0;
                    penY_ = 0.0;
                }
                const bool placed = start.path < 0 && (start.x || start.y);
                if (placed) {
                    penX_ = start.x.value_or(penX_);
                    penY_ = start.y.value_or(penY_);
                }
                penX_ += start.dx.value_or(0.0);
                penY_ += start.dy.value_or(0.0);

                std::size_t last = first + 1;
                while (last < characters_.size() && goesOn(last)) {
                    ++last;
                }
                std::string text;
                for (std::size_t i = first; i < last; ++i) {
                    text += characters_[i].bytes;
                }
                const TextLayout layout = layoutText(text, style);
                std::map<std::size_t, double> natural;   // where each character's glyph starts, unkerned
                for (const LaidGlyph& glyph : layout.glyphs) {
                    natural.emplace(glyph.character, glyph.x - layout.lines[glyph.line].left);
                }

                Run run;
                run.chunkStart = first == 0 || newPath || placed || characters_[first - 1].path != start.path;
                TextBlock& block = run.block;
                double moved = 0.0;
                for (std::size_t i = first + 1; i < last; ++i) {
                    const TextCharacter& c = characters_[i];
                    double by = c.dx.value_or(0.0) + (characters_[i - 1].bytes == " " ? format.wordSpacing : 0.0);
                    if (const auto at = natural.find(i - first); at != natural.end() && c.x) {
                        by = *c.x + c.dx.value_or(0.0) - penX_ - at->second - moved;
                    }
                    const double kern = std::round(by / style.size * 1e5) / 100.0;
                    if (std::fabs(kern) < kLeastKern) {
                        continue;
                    }
                    if (std::fabs(kern) > kMostKern && c.x) {
                        last = i;
                        break;
                    }
                    block.kerning.emplace_back(i - first, kern);
                    moved += kern / 1000.0 * style.size;
                }
                for (std::size_t i = first; i < last; ++i) {
                    block.text += characters_[i].bytes;
                }
                block.format = start.format;
                block.path = start.path;
                block.leading = style.leading;
                block.align = style.align;
                block.x = penX_;
                block.y = penY_ - format.raise;
                double advance = layout.lines.empty() ? 0.0 : layout.lines.back().width + layout.tracking;
                if (const auto next = natural.find(last - first); next != natural.end()) {
                    advance = next->second;
                }
                block.width = advance + moved;
                penX_ += block.width;
                runs_.push_back(std::move(run));
                return last;
            }

            // Runs aligned together become runs aligned on their left; a single one keeps its alignment.
            void alignChunks() {
                for (std::size_t first = 0, last = 0; first < runs_.size(); first = last) {
                    double total = 0.0;
                    for (last = first; last == first || (last < runs_.size() && !runs_[last].chunkStart); ++last) {
                        total += runs_[last].block.width;
                    }
                    const double align = formats_[runs_[first].block.format].style.align;
                    if (last - first == 1) {
                        continue;
                    }
                    for (std::size_t i = first; i < last; ++i) {
                        runs_[i].block.x -= align * total;
                        runs_[i].block.align = 0.0;
                    }
                }
            }

            // A text that goes on after another look starts at its first letter rather than at the space before it.
            void dropLeadingSpaces(TextBlock& block) const {
                const std::size_t spaces = std::min(block.text.find_first_not_of(' '), block.text.size());
                if (spaces == 0 || spaces == block.text.size() || block.align != 0.0) {
                    return;
                }
                const TextStyle& style = formats_[block.format].style;
                const TextLayout layout = layoutText(block.text, style);
                const auto letter = std::find_if(layout.glyphs.begin(), layout.glyphs.end(), [spaces](const LaidGlyph& g) { return g.character == spaces; });
                if (letter == layout.glyphs.end()) {
                    return;
                }
                double moved = letter->x - layout.lines[letter->line].left;
                KerningOverrides kept;
                for (const auto& [character, kern] : block.kerning) {
                    if (character <= spaces) {
                        moved += kern / 1000.0 * style.size;
                    } else {
                        kept.emplace_back(character - spaces, kern);
                    }
                }
                block.kerning = std::move(kept);
                block.text.erase(0, spaces);
                block.x += moved;
                block.width -= moved;
            }

            bool alone(std::size_t at) const {
                return runs_[at].chunkStart && (at + 1 == runs_.size() || runs_[at + 1].chunkStart);
            }

            // Lines one under another at an even distance become one text.
            std::vector<TextBlock> joinedLines() {
                std::vector<TextBlock> blocks;
                double lastY = 0.0;
                std::size_t lines = 0;   // in the last block; 0 when nothing can be added to it
                for (std::size_t i = 0; i < runs_.size(); ++i) {
                    TextBlock next = std::move(runs_[i].block);
                    if (!formats_[next.format].preserve) {
                        while (!next.text.empty() && next.text.back() == ' ') {
                            next.text.pop_back();
                        }
                        dropLeadingSpaces(next);
                    }
                    if (blank(next.text)) {
                        continue;
                    }
                    const bool can = alone(i) && next.path < 0 && next.text.find('\n') == std::string::npos;
                    const std::size_t down = can && lines > 0 ? linesDown(blocks.back(), next, lines, lastY) : 0;
                    lastY = next.y;
                    if (down == 0) {
                        blocks.push_back(std::move(next));
                        lines = can ? 1 : 0;
                        continue;
                    }
                    TextBlock& block = blocks.back();
                    block.text += std::string(down, '\n');
                    const std::size_t before = utf8Length(block.text);
                    block.text += next.text;
                    for (const auto& [character, kern] : next.kerning) {
                        block.kerning.emplace_back(character + before, kern);
                    }
                    block.width = next.width;
                    lines += down;
                }
                return blocks;
            }

            // How many lines below the block's last one `next` is; 0 when it is no line of the same text. The second line sets the distance.
            std::size_t linesDown(TextBlock& block, const TextBlock& next, std::size_t lines, double lastY) const {
                const double size = formats_[block.format].style.size, down = next.y - lastY;
                if (next.format != block.format || std::fabs(next.x - block.x) > 0.01 * size || down < 0.5 * size) {
                    return 0;
                }
                if (lines == 1) {
                    if (down > 3.0 * size) {
                        return 0;
                    }
                    block.leading = down / size;
                    return 1;
                }
                const double count = down / (block.leading * size);
                const double whole = std::round(count);
                return whole >= 1.0 && whole <= double(kMostEmptyLines) && std::fabs(count - whole) < 0.02 ? std::size_t(whole) : 0;
            }

            static std::size_t utf8Length(const std::string& text) {
                return std::size_t(std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
            }

            const std::vector<TextCharacter>& characters_;
            const std::vector<TextFormat>& formats_;
            std::vector<Run> runs_;
            double penX_ = 0.0, penY_ = 0.0;
        };

        const std::map<std::string, double>& sizeNames() {
            static const std::map<std::string, double> names = {{"xx-small", 9.0}, {"x-small", 10.0}, {"small", 13.0},   {"medium", 16.0}, {"large", 18.0},
                                                                {"x-large", 24.0}, {"xx-large", 32.0}, {"larger", 1.2}, {"smaller", 1.0 / 1.2}};
            return names;
        }

        double fontWidthFrom(const std::string& text) {
            static const std::map<std::string, double> names = {
                {"ultra-condensed", 50.0}, {"extra-condensed", 62.5}, {"condensed", 75.0},      {"semi-condensed", 87.5}, {"normal", 100.0},
                {"semi-expanded", 112.5},  {"expanded", 125.0},       {"extra-expanded", 150.0}, {"ultra-expanded", 200.0}};
            if (const auto found = names.find(text); found != names.end()) {
                return found->second;
            }
            const double number = text.find('%') != std::string::npos ? std::strtod(text.c_str(), nullptr) : 0.0;
            return number > 0.0 ? number : 100.0;
        }

        // font-variation-settings: "GRAD" 80, "opsz" 12.
        void readAxes(const std::string& text, TextStyle& style) {
            for (std::size_t start = 0; start < text.size();) {
                const std::size_t end = std::min(text.find(',', start), text.size());
                const std::string item = trim(text.substr(start, end - start));
                start = end + 1;
                if (item.size() < 7 || (item[0] != '"' && item[0] != '\'') || item[5] != item[0]) {
                    continue;
                }
                const std::string tag = item.substr(1, 4);
                char* stop = nullptr;
                const double value = std::strtod(item.c_str() + 6, &stop);
                if (stop == item.c_str() + 6 || !std::isfinite(value)) {
                    continue;
                }
                if (tag == "wght") {
                    style.weight = value;
                } else if (tag == "wdth") {
                    style.fontWidth = value;
                } else if (tag == "slnt") {
                    style.slant = value;
                } else if (tag == "opsz") {
                    style.opticalSize = value;
                } else {
                    style.axes.emplace_back(tag, value);
                }
            }
        }

        struct Generic {
            const char* name;
            std::initializer_list<const char*> families;
        };

        const Generic* genericOf(const std::string& name) {
            static const Generic generics[] = {
                {"serif", {"Times New Roman", "Times", "Liberation Serif", "DejaVu Serif"}},
                {"sans-serif", {"Arial", "Helvetica", "Liberation Sans", "DejaVu Sans"}},
                {"monospace", {"Courier New", "Courier", "Liberation Mono", "DejaVu Sans Mono"}},
                {"cursive", {"Comic Sans MS", "Apple Chancery"}},
                {"fantasy", {"Impact"}},
                {"system-ui", {}},
                {"ui-sans-serif", {}},
                {"ui-serif", {"Times New Roman", "Times"}},
                {"ui-monospace", {"Consolas", "Menlo", "Courier New"}},
            };
            const auto found = std::find_if(std::begin(generics), std::end(generics), [&name](const Generic& each) { return name == each.name; });
            return found == std::end(generics) ? nullptr : found;
        }

    }

    std::vector<TextBlock> textBlocks(const std::vector<TextCharacter>& characters, const std::vector<TextFormat>& formats) {
        return BlockBuilder(characters, formats).build();
    }

    void expandFont(const std::string& font, Properties& properties) {
        // The size is the first word that is one; the family is all that comes after it.
        std::istringstream words(font);
        std::string word, style = "normal", weight = "normal", width = "normal";
        while (words >> word) {
            const std::string low = asciiLower(word);
            const std::size_t slash = low.find('/');
            const std::string size = low.substr(0, slash);
            if (low == "italic" || low == "oblique") {
                style = low;
            } else if (low == "bold" || low == "bolder" || low == "lighter" ||
                       (low.size() == 3 && low.find_first_not_of("0123456789") == std::string::npos)) {
                weight = low;
            } else if (low.find("condensed") != std::string::npos || low.find("expanded") != std::string::npos) {
                width = low;
            } else if (low != "normal" && low != "small-caps") {
                double ignored = 0.0;
                std::string family;
                std::getline(words, family);
                if ((!lengthInFont(size, 1.0, ignored) && sizeNames().count(size) == 0) || trim(family).empty()) {
                    return;
                }
                properties["font-size"] = size;
                properties["font-family"] = trim(family);
                properties["font-style"] = style;
                properties["font-weight"] = weight;
                properties["font-stretch"] = width;
                properties["line-height"] = slash == std::string::npos ? "normal" : low.substr(slash + 1);
                return;
            }
        }
    }

    double fontSizeFrom(const std::string& text, double parent) {
        const std::string low = asciiLower(trim(text));
        if (const auto named = sizeNames().find(low); named != sizeNames().end()) {
            return low == "larger" || low == "smaller" ? parent * named->second : named->second;
        }
        double size = parent;
        return lengthInFont(low, parent, size, parent) && size > 0.0 ? size : parent;
    }

    double fontWeightFrom(const std::string& text, double parent) {
        const std::string low = asciiLower(trim(text));
        if (low == "normal") {
            return 400.0;
        }
        if (low == "bold") {
            return 700.0;
        }
        if (low == "bolder") {
            return parent < 350.0 ? 400.0 : parent < 550.0 ? 700.0 : 900.0;
        }
        if (low == "lighter") {
            return parent < 550.0 ? 100.0 : parent < 750.0 ? 400.0 : 700.0;
        }
        const double number = std::strtod(low.c_str(), nullptr);
        return number >= 1.0 && number <= 1000.0 ? number : parent;
    }

    bool lengthInFont(const std::string& text, double size, double& out, double percentBase) {
        const std::string low = asciiLower(trim(text));
        char* end = nullptr;
        const double number = std::strtod(low.c_str(), &end);
        const std::string unit = end == low.c_str() ? std::string() : trim(std::string(end));
        const double each = unit == "em" ? size : unit == "ex" ? size * 0.5 : unit == "rem" ? 16.0 : 0.0;
        if (each > 0.0 && std::isfinite(number)) {
            out = number * each;
            return true;
        }
        return parseLength(low, out, percentBase);
    }

    TextFormat formatFrom(const Properties& properties) {
        const auto get = [&properties](const char* name) {
            const auto found = properties.find(name);
            return found == properties.end() ? std::string() : found->second;
        };
        TextFormat format;
        TextStyle& style = format.style;
        style.font = familyFrom(get("font-family"));
        style.size = fontSizeFrom(get("font-size"), 16.0);
        const double weight = fontWeightFrom(get("font-weight"), 400.0);
        if (weight != kBoldWeight && textfonts::variable(style.font)) {
            style.weight = weight;
        } else {
            style.bold = weight >= 600.0;
        }
        const std::string slope = asciiLower(get("font-style"));
        style.italic = slope.rfind("italic", 0) == 0 || slope.rfind("oblique", 0) == 0;
        style.fontWidth = fontWidthFrom(asciiLower(get("font-stretch")));
        readAxes(get("font-variation-settings"), style);
        style.autoKern = get("font-kerning") != "none";

        double length = 0.0;
        if (lengthInFont(get("letter-spacing"), style.size, length)) {
            style.tracking = length / style.size * 1000.0;
        }
        if (lengthInFont(get("word-spacing"), style.size, length)) {
            format.wordSpacing = length;
        }
        const std::string height = get("line-height");
        char* end = nullptr;
        const double number = std::strtod(height.c_str(), &end);
        if (end != height.c_str() && *end == '\0' && number > 0.0) {
            style.leading = number;
        } else if (lengthInFont(height, style.size, length, style.size) && length > 0.0) {
            style.leading = length / style.size;
        }
        const std::string anchor = get("text-anchor");
        style.align = anchor == "middle" ? 0.5 : (anchor == "end") != (get("direction") == "rtl") ? 1.0 : 0.0;
        const std::string space = get("white-space");
        format.preserve = space.rfind("pre", 0) == 0;

        std::string line = get("alignment-baseline");
        if (line.empty() || line == "auto" || line == "baseline") {
            line = get("dominant-baseline");
        }
        if (!line.empty() && line != "auto" && line != "alphabetic") {
            const TextLayout layout = layoutText("x", style);
            if (line == "middle") {
                format.raise = -layout.xHeight * 0.5;
            } else if (line == "central") {
                format.raise = (layout.descent - layout.ascent) * 0.5;
            } else if (line == "hanging") {
                format.raise = -layout.ascent * 0.8;
            } else if (line == "text-before-edge" || line == "before-edge" || line == "text-top") {
                format.raise = -layout.ascent;
            } else if (line == "text-after-edge" || line == "after-edge" || line == "text-bottom" || line == "ideographic") {
                format.raise = layout.descent;
            }
        }
        const std::string shift = get("baseline-shift");
        if (shift == "super") {
            format.raise += style.size * 0.4;
        } else if (shift == "sub") {
            format.raise -= style.size * 0.2;
        } else if (lengthInFont(shift, style.size, length, style.size)) {
            format.raise += length;
        }
        return format;
    }

    std::string familyFrom(const std::string& list) {
        std::string named;
        const Generic* generic = nullptr;
        for (std::size_t start = 0; start <= list.size();) {
            const std::size_t end = std::min(list.find(',', start), list.size());
            std::string name = trim(list.substr(start, end - start));
            start = end + 1;
            const bool quoted = name.size() > 1 && (name.front() == '\'' || name.front() == '"') && name.back() == name.front();
            if (quoted) {
                name = trim(name.substr(1, name.size() - 2));
            }
            if (name.empty()) {
                continue;
            }
            if (const Generic* found = quoted ? nullptr : genericOf(asciiLower(name))) {
                generic = generic != nullptr ? generic : found;
                continue;
            }
            if (textfonts::available(name)) {
                return name;
            }
            named = named.empty() ? name : named;
        }
        if (!named.empty()) {
            return named;
        }
        for (const char* family : (generic != nullptr ? generic : genericOf("serif"))->families) {
            if (textfonts::available(family)) {
                return family;
            }
        }
        return textfonts::substitute();
    }

    std::string familyList(const std::string& family) {
        const char* generic = "sans-serif";
        switch (textfonts::kind(family)) {
        case textfonts::Kind::Serif:
            generic = "serif";
            break;
        case textfonts::Kind::Mono:
            generic = "monospace";
            break;
        case textfonts::Kind::Script:
            generic = "cursive";
            break;
        default:
            break;
        }
        std::string name;
        std::copy_if(family.begin(), family.end(), std::back_inserter(name), [](char c) { return c != '\'' && c != '\\'; });
        return "'" + name + "', " + generic;
    }

}
