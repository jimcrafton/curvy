#include "curvy/document/textcaret.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace curvy {

    namespace {

        struct Cluster {
            std::size_t first = 0;
            double left = 0.0;
            double right = 0.0;
            double kern = 0.0;
            double moved = 0.0;
        };

        // How much of the letter beside it a gap may take.
        constexpr double kGapShare = 0.3;
        constexpr double kLeastGapReach = 0.3;   // of the reach asked for

    }

    TextCarets::TextCarets(const TextLayout& layout) {
        const double height = layout.ascent + layout.descent;
        breakWidth_ = height * 0.25;
        std::size_t next = 0;   // glyph
        for (std::size_t i = 0; i < layout.lines.size(); ++i) {
            const LaidLine& laid = layout.lines[i];
            Line line;
            line.first = laid.first;
            line.end = laid.end;
            line.top = laid.baseline - layout.ascent;
            line.bottom = laid.baseline + layout.descent;
            line.wrapped = laid.wrapped;

            // As drawn, left to right. A pen that has moved by the overrides so far.
            std::vector<Cluster> clusters;
            double x = laid.left, kerned = 0.0;
            for (; next < layout.glyphs.size() && layout.glyphs[next].line == i; ++next) {
                const LaidGlyph& glyph = layout.glyphs[next];
                const double kern = glyph.kern / 1000.0 * glyph.size;
                x += kern;
                kerned += kern;
                if (clusters.empty() || clusters.back().first != glyph.character) {
                    clusters.push_back({glyph.character, x, x, kern, kerned});
                }
                x += glyph.advance;
                clusters.back().right = x;
            }
            // The Glyphs node puts an aligned line back by what the overrides added to it.
            const double back = layout.align * kerned;
            line.left = laid.left;
            line.places.assign(line.end - line.first, Place{line.left, line.left, false});

            std::vector<std::size_t> starts;
            for (const Cluster& cluster : clusters) {
                starts.push_back(cluster.first);
            }
            std::sort(starts.begin(), starts.end());
            for (std::size_t c = 0; c < clusters.size(); ++c) {
                const Cluster& cluster = clusters[c];
                const auto after = std::upper_bound(starts.begin(), starts.end(), cluster.first);
                const std::size_t end = after == starts.end() ? line.end : *after;
                const bool leftwards = (c + 1 < clusters.size() && clusters[c + 1].first < cluster.first) ||
                                       (c > 0 && clusters[c - 1].first > cluster.first);
                const double each = (cluster.right - cluster.left) / double(end - cluster.first);
                for (std::size_t k = 0; k < end - cluster.first; ++k) {
                    const std::size_t at = leftwards ? end - cluster.first - 1 - k : k;
                    Place& place = line.places[cluster.first + k - line.first];
                    place.left = cluster.left - back + each * double(at);
                    place.right = place.left + each;
                    place.leftwards = leftwards;
                }

                Letter letter;
                letter.first = cluster.first;
                letter.end = end;
                letter.line = i;
                letter.moved = cluster.moved - back;
                letter.box = BLBox(cluster.left - back, line.top, cluster.right - back, line.bottom);
                if (c > 0 && cluster.first < laid.filled && letters_.back().first < laid.filled) {
                    const Letter& before = letters_.back();
                    Gap gap;
                    gap.character = cluster.first;
                    gap.left = line.places[before.first - line.first].leftwards ? before.first : before.end - 1;
                    gap.right = leftwards ? end - 1 : cluster.first;
                    gap.line = i;
                    gap.space = cluster.kern + layout.tracking;
                    gap.x = letter.box.x0 - gap.space * 0.5;
                    gap.beside = std::min(before.box.x1 - before.box.x0, letter.box.x1 - letter.box.x0);
                    gap.top = line.top;
                    gap.bottom = line.bottom;
                    gaps_.push_back(gap);
                }
                letters_.push_back(letter);
            }
            lines_.push_back(std::move(line));
        }
        if (lines_.empty()) {
            lines_.push_back(Line());
        }
    }

    std::size_t TextCarets::lineAt(std::size_t character) const {
        std::size_t line = 0;
        while (line + 1 < lines_.size() && lines_[line + 1].first <= character) {
            ++line;
        }
        return line;
    }

    double TextCarets::xIn(const Line& line, std::size_t character) const {
        if (line.places.empty()) {
            return line.left;
        }
        if (character >= line.end) {
            return line.places.back().leftwards ? line.places.back().left : line.places.back().right;
        }
        const Place& place = line.places[character - line.first];
        return place.leftwards ? place.right : place.left;
    }

    BLBox TextCarets::caretAt(std::size_t character) const {
        const Line& line = lines_[lineAt(character)];
        const double x = xIn(line, std::max(character, line.first));
        return BLBox(x, line.top, x, line.bottom);
    }

    std::size_t TextCarets::endOfLine(std::size_t line) const {
        const Line& found = lines_[line];
        return found.wrapped && found.end > found.first ? found.end - 1 : found.end;
    }

    std::size_t TextCarets::characterInLine(std::size_t line, double x) const {
        const Line& found = lines_[line];
        std::size_t best = found.first;
        double nearest = HUGE_VAL;
        for (std::size_t c = found.first; c <= endOfLine(line); ++c) {
            const double distance = std::fabs(xIn(found, c) - x);
            if (distance < nearest) {
                nearest = distance;
                best = c;
            }
        }
        return best;
    }

    std::size_t TextCarets::lineAtHeight(double y) const {
        // Lines set closer than the font is high share the height between their baselines.
        std::size_t line = 0;
        while (line + 1 < lines_.size() && y > (lines_[line].bottom + lines_[line + 1].top) / 2.0) {
            ++line;
        }
        return line;
    }

    std::size_t TextCarets::characterAt(const BLPoint& at) const {
        return characterInLine(lineAtHeight(at.y), at.x);
    }

    const TextCarets::Gap* TextCarets::gapOf(std::size_t character) const {
        const auto found = std::find_if(gaps_.begin(), gaps_.end(), [character](const Gap& gap) { return gap.character == character; });
        return found == gaps_.end() ? nullptr : &*found;
    }

    const TextCarets::Gap* TextCarets::gapAtCaret(std::size_t character) const {
        const auto found = std::find_if(gaps_.begin(), gaps_.end(), [character](const Gap& gap) {
            return character > 0 && std::min(gap.left, gap.right) == character - 1 && std::max(gap.left, gap.right) == character;
        });
        return found == gaps_.end() ? nullptr : &*found;
    }

    const TextCarets::Gap* TextCarets::gapAt(const BLPoint& at, double reach) const {
        const std::size_t line = lineAtHeight(at.y);
        const Gap* best = nullptr;
        double nearest = HUGE_VAL;
        for (const Gap& gap : gaps_) {
            if (gap.line != line || at.y < gap.top || at.y > gap.bottom) {
                continue;
            }
            const double distance = std::fabs(at.x - gap.x);
            const double near = std::max(std::clamp(gap.beside * kGapShare, reach * kLeastGapReach, reach), gap.space * 0.5);
            if (distance <= near && distance < nearest) {
                nearest = distance;
                best = &gap;
            }
        }
        return best;
    }

    const TextCarets::Letter* TextCarets::letterAt(const BLPoint& at) const {
        const std::size_t line = lineAtHeight(at.y);
        for (const Letter& letter : letters_) {
            if (letter.line == line && at.x >= letter.box.x0 && at.x <= letter.box.x1 && at.y >= letter.box.y0 &&
                at.y <= letter.box.y1) {
                return &letter;
            }
        }
        return nullptr;
    }

    std::string kerningPair(const std::string& text, const TextCarets::Gap& gap) {
        std::vector<std::string> letters;
        for (const char c : text) {
            if ((static_cast<unsigned char>(c) & 0xC0) != 0x80 || letters.empty()) {
                letters.push_back(std::string());
            }
            letters.back() += c;
        }
        const auto letter = [&letters](std::size_t at) {
            const std::string found = at < letters.size() ? letters[at] : std::string();
            return found == " " ? std::string("\xE2\x90\xA3") : found;
        };
        return letter(gap.left) + "|" + letter(gap.right);
    }

    std::string kerningLabel(const std::string& text, const TextCarets::Gap& gap, double amount) {
        const long value = std::lround(amount);
        const std::string sign = value > 0 ? "+" : value < 0 ? "\xE2\x88\x92" : "";
        return kerningPair(text, gap) + " " + sign + std::to_string(std::labs(value));
    }

    std::vector<BLBox> TextCarets::boxes(std::size_t from, std::size_t to) const {
        std::vector<BLBox> found;
        for (const Line& line : lines_) {
            std::vector<Place> places;
            for (std::size_t c = std::max(from, line.first); c < std::min(to, line.end); ++c) {
                places.push_back(line.places[c - line.first]);
            }
            if (!line.wrapped && &line != &lines_.back() && from <= line.end && to > line.end) {
                const double x = xIn(line, line.end);
                places.push_back({x, x + breakWidth_, false});
            }
            std::sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.left < b.left; });
            const std::size_t own = found.size();
            for (const Place& place : places) {
                if (found.size() > own && place.left <= found.back().x1 + breakWidth_ * 0.01) {
                    found.back().x1 = std::max(found.back().x1, place.right);
                } else {
                    found.push_back(BLBox(place.left, line.top, place.right, line.bottom));
                }
            }
        }
        return found;
    }

}
