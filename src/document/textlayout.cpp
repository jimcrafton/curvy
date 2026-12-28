#include "curvy/document/textlayout.h"

#include "curvy/base/lrucache.h"
#include "curvy/base/utf8.h"

#include <newui/font.h>
#include <newui/fontmanager.h>
#include <newui/textshaping.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

namespace curvy {

    namespace {

        constexpr float kShapeSize = 1000.0f;
        constexpr double kFits = 1e-3;   // points: the box's sides are floats
        constexpr std::size_t kLineBytes = 64 << 20;   // what may be kept of each
        constexpr std::size_t kOutlineBytes = 32 << 20;
        constexpr char kAxesMark = '@';   // before the axis values in a face's name

        std::atomic<std::size_t> shaped{0};
        std::atomic<std::size_t> outlined{0};

        // A line at kShapeSize; every size scales it.
        struct FlatLine {
            std::vector<std::string> faces;
            newui::ShapedLine line;
        };

        struct Style {
            std::string name;   // with the axis values
            BLFont font;        // at kShapeSize
            std::vector<newui::FontAxis> axes;
            std::vector<newui::FontAxisValue> values;   // those that are not the font's own
        };

        struct Cache {
            std::mutex mutex;
            std::unordered_map<std::string, BLFontFace> faces;
            std::unordered_map<std::string, Style> styles;
            LruCache<std::string, std::shared_ptr<const FlatLine>> lines{kLineBytes};
            LruCache<std::string, std::shared_ptr<const GlyphOutline>> outlines{kOutlineBytes};   // by the face's name and the glyph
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

        const newui::FontAxis* axisNamed(const std::vector<newui::FontAxis>& axes, const char* tag) {
            const auto found = std::find_if(axes.begin(), axes.end(), [tag](const newui::FontAxis& axis) { return axis.tag == tag; });
            return found == axes.end() ? nullptr : &*found;
        }

        // The family's face for that style, at the font's own axis values.
        Style faceOf(const std::string& family, bool bold, bool italic) {
            Cache& held = cache();
            const std::string key = family + (bold ? "\nb" : "\n") + (italic ? "i" : "");
            const std::lock_guard<std::mutex> lock(held.mutex);
            const auto known = held.styles.find(key);
            if (known != held.styles.end()) {
                return known->second;
            }
            const auto load = [&held](const std::string& name, Style& style) {
                if (!newui::FontManager::isAvailable(name) || !newui::FontManager::createFont(name, kShapeSize, style.font)) {
                    return false;
                }
                style.name = remember(held, style.font.face());
                style.axes = newui::fontAxes(style.font.face());
                return true;
            };
            Style style;
            // A variable font with a weight is its own bold.
            Style plain;
            const bool weighted = bold && load(italic ? family + " Italic" : family, plain) && axisNamed(plain.axes, "wght") != nullptr;
            if (weighted) {
                style = plain;
            } else {
                for (const std::string& name : faceNames(family, bold, italic)) {
                    if (load(name, style)) {
                        break;
                    }
                }
            }
            held.styles[key] = style;
            return style;
        }

        Style faceOf(const TextStyle& style) {
            return faceOf(textfonts::available(style.font) ? style.font : textfonts::substitute(), style.bold, style.italic);
        }

        double wantedOf(const TextStyle& style, const std::string& tag, double standard) {
            if (tag == "wght") {
                return weightOf(style);
            }
            if (tag == "wdth") {
                return style.fontWidth;
            }
            if (tag == "slnt") {
                return style.slant;
            }
            if (tag == "opsz") {
                return style.opticalSize > 0.0 ? style.opticalSize : standard;
            }
            if (tag == "ital") {
                return style.italic ? 1.0 : 0.0;
            }
            const auto found = std::find_if(style.axes.begin(), style.axes.end(), [&tag](const auto& each) { return each.first == tag; });
            return found == style.axes.end() ? standard : found->second;
        }

        // Rounded, so that an animated axis meets the same lines and outlines again.
        double axisValueOf(const TextStyle& style, const std::string& tag, double lowest, double standard, double highest) {
            const double wanted = wantedOf(style, tag, standard);
            return std::isfinite(wanted) ? std::clamp(std::round(wanted * 100.0) / 100.0, lowest, highest) : standard;
        }

        Style styleOf(const TextStyle& wanted) {
            Style style = faceOf(wanted);
            AxisValues set;
            for (const newui::FontAxis& axis : style.axes) {
                const double value = axisValueOf(wanted, axis.tag, axis.lowest, axis.standard, axis.highest);
                if (value != axis.standard) {
                    set.emplace_back(axis.tag, value);
                    style.values.push_back({axis.tag, value});
                }
            }
            if (!set.empty()) {
                style.name += kAxesMark + axisValuesToText(set);
            }
            return style;
        }

        std::shared_ptr<const FlatLine> shapedLine(const Style& style, const std::string& text, bool kerning, bool ligatures) {
            Cache& held = cache();
            const std::string key = style.name + "\n" + (kerning ? "k" : "") + (ligatures ? "l" : "") + "\n" + text;
            {
                const std::lock_guard<std::mutex> lock(held.mutex);
                if (const std::shared_ptr<const FlatLine>* known = held.lines.find(key)) {
                    return *known;
                }
            }
            auto made = std::make_shared<FlatLine>();
            newui::ShapingOptions options;
            options.kerning = kerning;
            options.ligatures = ligatures;
            options.axes = style.values;
            made->line = newui::shapeLine(style.font, text, options);
            ++shaped;
            const std::lock_guard<std::mutex> lock(held.mutex);
            for (const BLFont& font : made->line.fonts) {
                const std::string name = remember(held, font.face());
                made->faces.push_back(font.face().unique_id() == style.font.face().unique_id() ? style.name : name);
            }
            std::size_t bytes = 2 * key.size() + sizeof(FlatLine) + 256;   // about what the cache itself needs for an entry
            bytes += made->line.glyphs.capacity() * sizeof(newui::TextGlyph) + made->line.fonts.capacity() * sizeof(BLFont);
            held.lines.put(key, made, bytes);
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

        // White space that a line may be wrapped at, and that then hangs over the edge of the box.
        bool hangs(std::uint32_t c) {
            return isSpace(c) && c != 0xA0;
        }

        // The characters that are drawn together (a ligature, a letter and its accents).
        struct Cluster {
            std::size_t end = 0;
            double advance = 0.0;   // points, tracking included
            double kern = 0.0;      // the overrides before it, 1/1000 of the size
        };

        // By the first character of each, counted in the paragraph; `character` is where that starts in the text.
        std::map<std::size_t, Cluster> clustersOf(const newui::ShapedLine& line, std::size_t count, double scale, double tracking,
                                                  const KerningOverrides& overrides, std::size_t character) {
            std::map<std::size_t, Cluster> clusters;
            for (const newui::TextGlyph& glyph : line.glyphs) {
                clusters[glyph.character].advance += glyph.advance * scale;
            }
            std::size_t end = count;
            for (auto it = clusters.rbegin(); it != clusters.rend(); ++it) {
                it->second.end = end;
                it->second.advance += tracking;
                it->second.kern = overrides.empty() ? 0.0 : overrideIn(overrides, character + it->first, character + end);
                end = it->first;
            }
            return clusters;
        }

        // Where the rows of a paragraph start: each takes what fits `width`, up to a break Unicode allows; a word wider than that is cut.
        std::vector<std::size_t> wrapped(const std::map<std::size_t, Cluster>& clusters, const std::vector<std::uint32_t>& characters,
                                         const std::vector<bool>& breaks, double tracking, double size, double width) {
            std::vector<std::size_t> rows{0};
            auto it = clusters.begin();
            while (it != clusters.end()) {
                const auto first = it;
                auto fallback = clusters.end();
                double x = 0.0;
                for (; it != clusters.end(); ++it) {
                    if (it != first && breaks[it->first]) {
                        fallback = it;
                    }
                    x += it->second.advance + (it != first ? it->second.kern / 1000.0 * size : 0.0);
                    if (it != first && !hangs(characters[it->first]) && x - tracking > width + kFits) {
                        it = fallback != clusters.end() ? fallback : it;
                        rows.push_back(it->first);
                        break;
                    }
                }
            }
            return rows;
        }

        // A face's name without its axis values, and those.
        std::pair<std::string, AxisValues> partsOf(const std::string& face) {
            const std::size_t mark = face.rfind(kAxesMark);
            const AxisValues values = mark == std::string::npos ? AxisValues() : axisValuesFromText(face.substr(mark + 1));
            return {values.empty() ? face : face.substr(0, mark), values};
        }

        std::shared_ptr<const GlyphOutline> readOutline(const BLFontFace& face, const AxisValues& axes, std::uint32_t glyph) {
            auto outline = std::make_shared<GlyphOutline>();
            BLFont font;
            BLPath path;
            if (!axes.empty()) {
                std::vector<newui::FontAxisValue> values;
                for (const auto& [tag, value] : axes) {
                    values.push_back({tag, value});
                }
                newui::addGlyphOutline(path, face, glyph, double(kShapeSize), values);
            } else if (!face.is_valid() || font.create_from_face(face, kShapeSize) != BL_SUCCESS || font.get_glyph_outlines(glyph, path) != BL_SUCCESS) {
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
            BLBox box;
            if (path.get_bounding_box(&box) == BL_SUCCESS) {
                outline->box = BLBox(box.x0 / kShapeSize, box.y0 / kShapeSize, box.x1 / kShapeSize, box.y1 / kShapeSize);
            }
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

    AxisValues axisValuesFromText(const std::string& text) {
        std::map<std::string, double> found;
        for (std::size_t start = 0; start < text.size();) {
            const std::size_t end = std::min(text.find(',', start), text.size());
            const std::string item = text.substr(start, end - start);
            // A tag is four printable characters.
            if (item.size() > 5 && item[4] == ':') {
                char* stop = nullptr;
                const double value = std::strtod(item.c_str() + 5, &stop);
                if (*stop == '\0' && std::isfinite(value)) {
                    found[item.substr(0, 4)] = value;
                }
            }
            start = end + 1;
        }
        return AxisValues(found.begin(), found.end());
    }

    std::string axisValuesToText(const AxisValues& values) {
        std::string text;
        for (const auto& [tag, value] : values) {
            char number[32];
            std::snprintf(number, sizeof(number), "%.6g", value);
            text += (text.empty() ? "" : ",") + tag + ":" + number;
        }
        return text;
    }

    double weightOf(const TextStyle& style) {
        return style.bold ? std::max(style.weight, kBoldWeight) : style.weight;
    }

    double kerningAt(const KerningOverrides& overrides, std::size_t character) {
        const auto found = std::find_if(overrides.begin(), overrides.end(), [character](const auto& each) { return each.first == character; });
        return found == overrides.end() ? 0.0 : found->second;
    }

    KerningOverrides kerningWith(KerningOverrides overrides, std::size_t character, double amount) {
        amount = std::round(amount);
        overrides.erase(std::remove_if(overrides.begin(), overrides.end(), [character](const auto& each) { return each.first == character; }),
                        overrides.end());
        if (amount != 0.0) {
            const auto after = std::find_if(overrides.begin(), overrides.end(), [character](const auto& each) { return each.first > character; });
            overrides.insert(after, {character, amount});
        }
        return overrides;
    }

    KerningOverrides kerningAfterEdit(const KerningOverrides& overrides, std::size_t at, std::size_t removed, std::size_t inserted) {
        if (removed == 0 && inserted == 0) {
            return overrides;
        }
        KerningOverrides kept;
        for (const auto& [character, amount] : overrides) {
            if (character < at) {
                kept.emplace_back(character, amount);
            } else if (character > at + removed) {
                kept.emplace_back(character - removed + inserted, amount);
            }
        }
        return kept;
    }

    namespace {

        std::u32string charactersOf(const std::string& text) {
            std::u32string characters;
            for (const char16_t unit : utf8ToUtf16(text)) {
                const bool second = unit >= 0xDC00 && unit <= 0xDFFF && !characters.empty() && characters.back() >= 0xD800 && characters.back() <= 0xDBFF;
                if (second) {
                    characters.back() = 0x10000 + ((characters.back() - 0xD800) << 10) + (char32_t(unit) - 0xDC00);
                } else {
                    characters += char32_t(unit);
                }
            }
            return characters;
        }

    }

    KerningOverrides kerningAfterChange(const KerningOverrides& overrides, const std::string& before, const std::string& after) {
        if (overrides.empty() || before == after) {
            return overrides;
        }
        const std::u32string from = charactersOf(before), to = charactersOf(after);
        const std::size_t shorter = std::min(from.size(), to.size());
        const std::size_t head = std::size_t(std::mismatch(from.begin(), from.begin() + std::ptrdiff_t(shorter), to.begin()).first - from.begin());
        const std::size_t tail = std::size_t(std::mismatch(from.rbegin(), from.rbegin() + std::ptrdiff_t(shorter), to.rbegin()).first - from.rbegin());
        const std::size_t alike = std::min(head + tail, shorter);
        const std::size_t removed = from.size() - alike, inserted = to.size() - alike;
        KerningOverrides best = kerningAfterEdit(overrides, head, removed, inserted);
        for (std::size_t at = head; at > alike - tail && best.size() < overrides.size();) {
            KerningOverrides kept = kerningAfterEdit(overrides, --at, removed, inserted);
            if (kept.size() > best.size()) {
                best = std::move(kept);
            }
        }
        return best;
    }

    TextLayout layoutText(const std::string& text, const TextStyle& style, const KerningOverrides& overrides) {
        TextLayout layout;
        layout.align = style.align;
        layout.missingFont = !textfonts::available(style.font);
        const Style face = styleOf(style);
        if (!face.font.is_valid()) {
            return layout;
        }
        const double scale = style.size / double(kShapeSize);
        const double tracking = style.tracking / 1000.0 * style.size;
        const BLFontMetrics metrics = face.font.metrics();
        layout.ascent = double(metrics.ascent) * scale;
        layout.descent = double(metrics.descent) * scale;
        layout.xHeight = double(metrics.x_height) * scale;
        layout.capHeight = double(metrics.cap_height) * scale;
        layout.tracking = tracking;
        const double top = style.area ? layout.ascent : 0.0;
        std::size_t character = 0;   // where the paragraph starts
        std::size_t word = 0;
        bool inSpace = false;
        for (std::size_t start = 0; start <= text.size();) {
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
            const std::map<std::size_t, Cluster> clusters = clustersOf(flat->line, characters.size(), scale, tracking, overrides, character);
            const std::vector<bool> breaks = style.area ? newui::lineBreaks(characters) : std::vector<bool>();
            const std::vector<std::size_t> rows =
                style.area ? wrapped(clusters, characters, breaks, tracking, style.size, style.width) : std::vector<std::size_t>{0};

            for (std::size_t row = 0; row < rows.size(); ++row) {
                LaidLine line;
                const std::size_t from = rows[row], to = row + 1 < rows.size() ? rows[row + 1] : characters.size();
                line.first = character + from;
                line.end = character + to;
                line.wrapped = row + 1 < rows.size();
                const double unraised = top + double(layout.lines.size()) * style.leading * style.size;
                line.baseline = unraised - style.baseline;
                std::size_t filled = to;   // without the white space the line was wrapped at
                while (style.area && filled > from && hangs(characters[filled - 1])) {
                    --filled;
                }
                line.filled = character + filled;

                double kerned = 0.0;
                std::vector<std::size_t> spaces, gaps;   // clusters that justified text puts more space after
                for (auto it = clusters.lower_bound(from); it != clusters.end() && it->first < filled; ++it) {
                    line.width += it->second.advance;
                    kerned += it->first > from ? it->second.kern / 1000.0 * style.size : 0.0;
                    if (it->second.end < filled && style.justify && line.wrapped) {
                        if (isSpace(characters[it->first])) {
                            spaces.push_back(it->first);
                        } else if (breaks[it->second.end]) {
                            gaps.push_back(it->first);
                        }
                    }
                }
                line.width -= filled > from ? tracking : 0.0;
                const std::vector<std::size_t>& spread = spaces.empty() ? gaps : spaces;
                const double more = spread.empty() ? 0.0 : std::max(0.0, (style.width - line.width - kerned) / double(spread.size()));
                line.width += more * double(spread.size());
                line.left = style.align * ((style.area ? style.width : 0.0) - line.width);

                double x = line.left;
                bool first = true;
                for (std::size_t i = 0; i < flat->line.glyphs.size(); ++i) {
                    const newui::TextGlyph& glyph = flat->line.glyphs[i];
                    if (glyph.character < from || glyph.character >= to) {
                        continue;
                    }
                    const Cluster& cluster = clusters.at(glyph.character);
                    const bool clusterStart = i == 0 || flat->line.glyphs[i - 1].character != glyph.character;
                    const bool clusterEnd = i + 1 == flat->line.glyphs.size() || flat->line.glyphs[i + 1].character != glyph.character;
                    LaidGlyph laid;
                    laid.id = glyph.id;
                    laid.face = faces[glyph.font];
                    laid.size = style.size * double(flat->line.fonts[glyph.font].size()) / double(kShapeSize);
                    laid.advance = glyph.advance * scale + (clusterEnd && cluster.end != filled ? tracking : 0.0) +
                                   (clusterEnd && std::binary_search(spread.begin(), spread.end(), glyph.character) ? more : 0.0);
                    laid.x = x + glyph.dx * scale;
                    laid.y = line.baseline + glyph.dy * scale;
                    laid.character = character + glyph.character;
                    laid.word = words[glyph.character];
                    laid.line = layout.lines.size();
                    laid.kern = clusterStart && !first && glyph.character < filled ? cluster.kern : 0.0;
                    first = false;
                    x += laid.advance;
                    layout.glyphs.push_back(laid);
                }
                if (!style.area || unraised + layout.descent <= style.height + kFits) {
                    layout.shown = layout.lines.size() + 1;
                }
                layout.lines.push_back(line);
            }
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

    const std::vector<std::string>& textfonts::families() {
        // The list names faces: a family's bold and italic ones are reached by a text's bold and italic, the other weights by name.
        static const std::vector<std::string> names = [] {
            std::set<std::string> all;
            for (const newui::SystemFontInfo& font : newui::FontManager::listFonts()) {
                // Windows lists some families ("Cascadia Mono") only by that name.
                const std::string regular = " Regular";
                const bool ends = font.name.size() > regular.size() && font.name.compare(font.name.size() - regular.size(), regular.size(), regular) == 0;
                const std::string family = ends ? font.name.substr(0, font.name.size() - regular.size()) : font.name;
                all.insert(newui::FontManager::isAvailable(family) ? family : font.name);
            }
            std::vector<std::string> kept;
            for (const std::string& name : all) {
                bool styled = false;
                for (const char* style : {" Regular", " Bold Italic", " Bold Oblique", " Bold", " Italic", " Oblique"}) {
                    const std::string ending(style);
                    if (name.size() > ending.size() && name.compare(name.size() - ending.size(), ending.size(), ending) == 0) {
                        const std::string family = name.substr(0, name.size() - ending.size());
                        styled = styled || all.count(family) > 0 || newui::FontManager::isAvailable(family);
                    }
                }
                if (!styled) {
                    kept.push_back(name);
                }
            }
            const auto lower = [](std::string text) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                return text;
            };
            std::stable_sort(kept.begin(), kept.end(), [&lower](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
            return kept;
        }();
        return names;
    }

    std::vector<TextAxis> textfonts::axes(const TextStyle& style) {
        std::vector<TextAxis> axes;
        for (const newui::FontAxis& axis : faceOf(style).axes) {
            axes.push_back({axis.tag, axis.name, axis.lowest, axis.standard, axis.highest, axis.hidden});
        }
        return axes;
    }

    double textfonts::axisValue(const TextStyle& style, const TextAxis& axis) {
        return axisValueOf(style, axis.tag, axis.lowest, axis.standard, axis.highest);
    }

    bool textfonts::variable(const std::string& family) {
        const Style style = faceOf(family, false, false);
        return std::any_of(style.axes.begin(), style.axes.end(), [](const newui::FontAxis& axis) { return !axis.hidden; });
    }

    textfonts::Kind textfonts::kind(const std::string& family) {
        const BLFontFace found = textfonts::face(family);
        if (!found.is_valid()) {
            return Kind::Other;
        }
        const auto table = [&found](BLTag tag, std::size_t atLeast) -> const std::uint8_t* {
            BLFontTable held{};
            const bool there = found.data().get_table(found.face_index(), &held, tag) == 1 && held.size >= atLeast;
            return there ? held.data : nullptr;
        };
        const std::uint8_t* os2 = table(BL_MAKE_TAG('O', 'S', '/', '2'), 42);
        const std::uint8_t* post = table(BL_MAKE_TAG('p', 'o', 's', 't'), 16);
        const int familyClass = os2 != nullptr ? os2[30] : 0;             // sFamilyClass, its high byte
        const std::uint8_t* panose = os2 != nullptr ? os2 + 32 : nullptr;   // family kind, serif style, weight, proportion ...
        const int panoseKind = panose != nullptr ? panose[0] : 0;
        if (panoseKind == 5 || familyClass == 12) {
            return Kind::Symbol;
        }
        const bool fixed = post != nullptr && (post[12] | post[13] | post[14] | post[15]) != 0;
        if (fixed || (panoseKind == 2 && panose[3] == 9)) {
            return Kind::Mono;
        }
        if (panoseKind == 3 || familyClass == 10) {
            return Kind::Script;
        }
        if (panoseKind == 4 || familyClass == 9) {
            return Kind::Display;
        }
        if (panoseKind == 2 && panose[1] >= 2) {
            return panose[1] >= 11 ? Kind::Sans : Kind::Serif;
        }
        if (familyClass == 8) {
            return Kind::Sans;
        }
        if ((familyClass >= 1 && familyClass <= 5) || familyClass == 7) {
            return Kind::Serif;
        }
        std::string name = family;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const auto says = [&name](std::initializer_list<const char*> words) {
            return std::any_of(words.begin(), words.end(), [&name](const char* word) { return name.find(word) != std::string::npos; });
        };
        return says({"mono", "code"})                               ? Kind::Mono
               : says({"sans", "gothic", "grotesk", "grotesque"})   ? Kind::Sans
               : says({"serif", "roman"})                           ? Kind::Serif
               : says({"script", "hand"})                           ? Kind::Script
                                                                    : Kind::Other;
    }

    BLFontFace textfonts::face(const std::string& named) {
        const std::string name = partsOf(named).first;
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

    std::vector<std::uint32_t> textfonts::glyphsFor(const std::string& face, const std::string& characters) {
        std::vector<std::uint32_t> found;
        const BLFontFace held = textfonts::face(face);
        BLFont font;
        if (!held.is_valid() || font.create_from_face(held, kShapeSize) != BL_SUCCESS) {
            return found;
        }
        for (const std::uint32_t character : newui::textCharacters(characters)) {
            BLGlyphBuffer buffer;
            BLGlyphMappingState state{};
            if (buffer.set_utf32_text(&character, 1) == BL_SUCCESS && font.map_text_to_glyphs(buffer, state) == BL_SUCCESS && state.undefined_count == 0 &&
                buffer.size() == 1) {
                found.push_back(buffer.content()[0]);
            }
        }
        return found;
    }

    std::shared_ptr<const GlyphOutline> textfonts::outline(const std::string& face, std::uint32_t glyph) {
        Cache& held = cache();
        const std::string key = face + "\n" + std::to_string(glyph);
        {
            const std::lock_guard<std::mutex> lock(held.mutex);
            if (const std::shared_ptr<const GlyphOutline>* known = held.outlines.find(key)) {
                return *known;
            }
        }
        std::shared_ptr<const GlyphOutline> made = readOutline(textfonts::face(face), partsOf(face).second, glyph);
        ++outlined;
        const std::lock_guard<std::mutex> lock(held.mutex);
        held.outlines.put(key, made, 2 * key.size() + sizeof(GlyphOutline) + 256 + made->points.capacity() * sizeof(BLPoint) +
                                         made->contours.capacity() * sizeof(std::uint32_t));
        return made;
    }

    textfonts::CacheUse textfonts::cacheUse() {
        Cache& held = cache();
        const std::lock_guard<std::mutex> lock(held.mutex);
        return CacheUse{held.lines.size(), held.outlines.size(), held.lines.bytes() + held.outlines.bytes(), held.lines.limit() + held.outlines.limit()};
    }

    std::size_t textfonts::shapedCount() {
        return shaped.load();
    }

    std::size_t textfonts::outlinedCount() {
        return outlined.load();
    }

}
