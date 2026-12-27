#include "curvy/document/textlayout.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/textshaping.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <unordered_map>

namespace curvy {

    namespace {

        constexpr float kShapeSize = 1000.0f;
        constexpr std::size_t kMaxLines = 4096;
        constexpr std::size_t kMaxOutlines = 65536;

        std::atomic<std::size_t> shaped{0};
        std::atomic<std::size_t> outlined{0};

        // A line at kShapeSize; every size scales it.
        struct FlatLine {
            std::vector<std::string> faces;
            newui::ShapedLine line;
        };

        struct Style {
            std::string name;
            BLFont font;   // at kShapeSize
        };

        struct Cache {
            std::mutex mutex;
            std::unordered_map<std::string, BLFontFace> faces;
            std::unordered_map<std::string, Style> styles;
            std::unordered_map<std::string, std::shared_ptr<const FlatLine>> lines;
            std::map<std::pair<std::string, std::uint32_t>, std::shared_ptr<const GlyphOutline>> outlines;
        };

        Cache& cache() {
            static Cache instance;
            return instance;
        }

        // The names a family's face may be installed under, the best first.
        std::vector<std::string> faceNames(const std::string& family, bool bold, bool italic) {
            std::vector<std::string> names;
            if (bold && italic) {
                names.push_back(family + " Bold Italic");
            }
            if (bold) {
                names.push_back(family + " Bold");
            }
            if (italic) {
                names.push_back(family + " Italic");
            }
            names.push_back(family);
            return names;
        }

        std::string remember(Cache& held, const BLFontFace& face) {
            std::string name = face.full_name().data();
            if (name.empty()) {
                name = face.family_name().data();
            }
            held.faces.emplace(name, face);
            return name;
        }

        Style styleOf(const std::string& family, bool bold, bool italic) {
            Cache& held = cache();
            const std::string key = family + (bold ? "\nb" : "\n") + (italic ? "i" : "");
            const std::lock_guard<std::mutex> lock(held.mutex);
            const auto known = held.styles.find(key);
            if (known != held.styles.end()) {
                return known->second;
            }
            Style style;
            for (const std::string& name : faceNames(family, bold, italic)) {
                if (newui::FontManager::isAvailable(name) && newui::FontManager::createFont(name, kShapeSize, style.font)) {
                    style.name = remember(held, style.font.face());
                    break;
                }
            }
            held.styles[key] = style;
            return style;
        }

        std::shared_ptr<const FlatLine> shapedLine(const Style& style, const std::string& text, bool kerning, bool ligatures) {
            Cache& held = cache();
            const std::string key = style.name + "\n" + (kerning ? "k" : "") + (ligatures ? "l" : "") + "\n" + text;
            {
                const std::lock_guard<std::mutex> lock(held.mutex);
                const auto known = held.lines.find(key);
                if (known != held.lines.end()) {
                    return known->second;
                }
            }
            auto made = std::make_shared<FlatLine>();
            newui::ShapingOptions options;
            options.kerning = kerning;
            options.ligatures = ligatures;
            made->line = newui::shapeLine(style.font, text, options);
            ++shaped;
            const std::lock_guard<std::mutex> lock(held.mutex);
            for (const BLFont& font : made->line.fonts) {
                made->faces.push_back(remember(held, font.face()));
            }
            if (held.lines.size() >= kMaxLines) {
                held.lines.clear();
            }
            held.lines[key] = made;
            return made;
        }

        bool isSpace(std::uint32_t c) {
            return c == 0x20 || c == 0x09 || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A);
        }

        double overrideIn(const KerningOverrides& overrides, std::size_t from, std::size_t to) {
            double total = 0.0;
            for (auto it = std::lower_bound(overrides.begin(), overrides.end(), std::make_pair(from, -HUGE_VAL)); it != overrides.end() && it->first < to; ++it) {
                total += it->second;
            }
            return total;
        }

        std::shared_ptr<const GlyphOutline> readOutline(const BLFontFace& face, std::uint32_t glyph) {
            auto outline = std::make_shared<GlyphOutline>();
            BLFont font;
            BLPath path;
            if (!face.is_valid() || font.create_from_face(face, kShapeSize) != BL_SUCCESS || font.get_glyph_outlines(glyph, path) != BL_SUCCESS) {
                return outline;
            }
            std::vector<BLPoint> points;   // of the contour being read: anchor, two handles, anchor ...
            const auto cubic = [&points](const BLPoint& a, const BLPoint& b, const BLPoint& to) {
                points.push_back(a);
                points.push_back(b);
                points.push_back(to);
            };
            const auto lineTo = [&points, &cubic](const BLPoint& to) {
                const BLPoint from = points.back();
                cubic(BLPoint(from.x + (to.x - from.x) / 3.0, from.y + (to.y - from.y) / 3.0), BLPoint(from.x + (to.x - from.x) * 2.0 / 3.0, from.y + (to.y - from.y) * 2.0 / 3.0), to);
            };
            const auto finish = [&]() {
                if (points.size() > 3) {
                    const BLPoint first = points.front(), last = points.back();
                    if (std::fabs(first.x - last.x) > 1e-3 || std::fabs(first.y - last.y) > 1e-3) {
                        lineTo(first);
                    }
                    points.pop_back();   // the last curve ends where the contour starts
                    for (const BLPoint& p : points) {
                        outline->points.push_back(BLPoint(p.x / kShapeSize, p.y / kShapeSize));
                    }
                    outline->contours.push_back(std::uint32_t(points.size()));
                }
                points.clear();
            };
            const BLPathView view = path.view();
            const BLPoint* v = view.vertex_data;
            for (std::size_t i = 0; i < view.size;) {
                switch (view.command_data[i]) {
                case BL_PATH_CMD_MOVE:
                    finish();
                    points.push_back(v[i]);
                    i += 1;
                    break;
                case BL_PATH_CMD_ON:
                    if (!points.empty()) {
                        lineTo(v[i]);
                    }
                    i += 1;
                    break;
                case BL_PATH_CMD_QUAD:
                    if (!points.empty() && i + 1 < view.size) {
                        const BLPoint from = points.back(), c = v[i], to = v[i + 1];
                        cubic(BLPoint(from.x + (c.x - from.x) * 2.0 / 3.0, from.y + (c.y - from.y) * 2.0 / 3.0),
                              BLPoint(to.x + (c.x - to.x) * 2.0 / 3.0, to.y + (c.y - to.y) * 2.0 / 3.0), to);
                    }
                    i += 2;
                    break;
                case BL_PATH_CMD_CUBIC:
                    if (!points.empty() && i + 2 < view.size) {
                        cubic(v[i], v[i + 1], v[i + 2]);
                    }
                    i += 3;
                    break;
                default:
                    finish();
                    i += 1;
                    break;
                }
            }
            finish();
            return outline;
        }

    }

    KerningOverrides kerningFromText(const std::string& text) {
        std::map<std::size_t, double> found;
        for (std::size_t start = 0; start < text.size();) {
            const std::size_t end = std::min(text.find(',', start), text.size());
            const std::string item = text.substr(start, end - start);
            const std::size_t colon = item.find(':');
            if (colon != std::string::npos) {
                char* stop = nullptr;
                const long character = std::strtol(item.c_str(), &stop, 10);
                const bool whole = stop == item.c_str() + colon && colon > 0;
                const double amount = std::strtod(item.c_str() + colon + 1, &stop);
                if (whole && character >= 0 && stop != item.c_str() + colon + 1 && std::isfinite(amount)) {
                    found[std::size_t(character)] = amount;
                }
            }
            start = end + 1;
        }
        return KerningOverrides(found.begin(), found.end());
    }

    std::string kerningToText(const KerningOverrides& overrides) {
        std::string text;
        for (const auto& [character, amount] : overrides) {
            if (amount == 0.0) {
                continue;
            }
            char item[64];
            std::snprintf(item, sizeof(item), "%s%zu:%.6g", text.empty() ? "" : ",", character, amount);
            text += item;
        }
        return text;
    }

    TextLayout layoutText(const std::string& text, const TextStyle& style, const KerningOverrides& overrides) {
        TextLayout layout;
        layout.missingFont = !textfonts::available(style.font);
        const Style face = styleOf(layout.missingFont ? textfonts::substitute() : style.font, style.bold, style.italic);
        if (!face.font.is_valid() || text.empty()) {
            return layout;
        }
        const double scale = style.size / double(kShapeSize);
        const double tracking = style.tracking / 1000.0 * style.size;
        std::size_t character = 0;   // where the line starts
        std::size_t word = 0;
        bool inSpace = false;
        std::size_t lineIndex = 0;
        for (std::size_t start = 0; start <= text.size(); ++lineIndex) {
            const std::size_t end = std::min(text.find('\n', start), text.size());
            std::string content = text.substr(start, end - start);
            const bool carriage = !content.empty() && content.back() == '\r';
            if (carriage) {
                content.pop_back();
            }
            const std::shared_ptr<const FlatLine> flat = shapedLine(face, content, style.autoKern, style.tracking == 0.0);
            const std::vector<std::uint32_t> characters = newui::textCharacters(content);
            std::vector<std::size_t> words(characters.size());
            for (std::size_t i = 0; i < characters.size(); ++i) {
                const bool space = isSpace(characters[i]);
                word += inSpace && !space ? 1 : 0;
                inSpace = space;
                words[i] = word;
            }
            std::vector<std::size_t> faces;
            for (const std::string& name : flat->faces) {
                const auto known = std::find(layout.faces.begin(), layout.faces.end(), name);
                faces.push_back(std::size_t(known - layout.faces.begin()));
                if (known == layout.faces.end()) {
                    layout.faces.push_back(name);
                }
            }
            std::vector<std::size_t> starts;   // of the clusters, in the order of the characters
            for (const newui::TextGlyph& glyph : flat->line.glyphs) {
                starts.push_back(glyph.character);
            }
            std::sort(starts.begin(), starts.end());

            const std::size_t first = layout.glyphs.size();
            double x = 0.0;
            for (std::size_t i = 0; i < flat->line.glyphs.size(); ++i) {
                const newui::TextGlyph& glyph = flat->line.glyphs[i];
                const bool clusterStart = i == 0 || flat->line.glyphs[i - 1].character != glyph.character;
                const bool clusterEnd = i + 1 == flat->line.glyphs.size() || flat->line.glyphs[i + 1].character != glyph.character;
                LaidGlyph laid;
                laid.id = glyph.id;
                laid.face = faces[glyph.font];
                laid.size = style.size * double(flat->line.fonts[glyph.font].size()) / double(kShapeSize);
                laid.advance = glyph.advance * scale + (clusterEnd && i + 1 < flat->line.glyphs.size() ? tracking : 0.0);
                laid.x = x + glyph.dx * scale;
                laid.y = double(lineIndex) * style.leading * style.size + glyph.dy * scale;
                laid.character = character + glyph.character;
                laid.word = words[glyph.character];
                laid.line = lineIndex;
                if (clusterStart && i > 0 && !overrides.empty()) {
                    const auto next = std::upper_bound(starts.begin(), starts.end(), glyph.character);
                    laid.kern = overrideIn(overrides, laid.character, character + (next == starts.end() ? characters.size() : *next));
                }
                x += laid.advance;
                layout.glyphs.push_back(laid);
            }
            for (std::size_t i = first; i < layout.glyphs.size(); ++i) {
                layout.glyphs[i].x -= style.align * x;
            }
            layout.widths.push_back(x);
            character += characters.size() + (carriage ? 1 : 0) + 1;
            inSpace = true;
            start = end + 1;
        }
        return layout;
    }

    bool textfonts::available(const std::string& family) {
        return !family.empty() && newui::FontManager::isAvailable(family);
    }

    const std::string& textfonts::substitute() {
        static const std::string name = [] {
            const std::string ui = newui::FontManager::uiFont().name();
            if (newui::FontManager::isAvailable(ui) || newui::FontManager::listFonts().empty()) {
                return ui;
            }
            return newui::FontManager::listFonts().front().name;
        }();
        return name;
    }

    BLFontFace textfonts::face(const std::string& name) {
        Cache& held = cache();
        const std::lock_guard<std::mutex> lock(held.mutex);
        const auto known = held.faces.find(name);
        if (known != held.faces.end()) {
            return known->second;
        }
        BLFont font;
        if (!name.empty() && newui::FontManager::isAvailable(name)) {
            newui::FontManager::createFont(name, kShapeSize, font);
        }
        const BLFontFace found = font.is_valid() ? font.face() : BLFontFace();
        held.faces.emplace(name, found);
        return found;
    }

    std::shared_ptr<const GlyphOutline> textfonts::outline(const std::string& face, std::uint32_t glyph) {
        Cache& held = cache();
        const std::pair<std::string, std::uint32_t> key(face, glyph);
        {
            const std::lock_guard<std::mutex> lock(held.mutex);
            const auto known = held.outlines.find(key);
            if (known != held.outlines.end()) {
                return known->second;
            }
        }
        std::shared_ptr<const GlyphOutline> made = readOutline(textfonts::face(face), glyph);
        ++outlined;
        const std::lock_guard<std::mutex> lock(held.mutex);
        if (held.outlines.size() >= kMaxOutlines) {
            held.outlines.clear();
        }
        held.outlines[key] = made;
        return made;
    }

    std::size_t textfonts::shapedCount() {
        return shaped.load();
    }

    std::size_t textfonts::outlinedCount() {
        return outlined.load();
    }

}
