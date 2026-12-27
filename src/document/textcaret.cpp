#include "curvy/document/textcaret.h"

#include <algorithm>
#include <cmath>

namespace curvy {

    namespace {

        struct Cluster {
            std::size_t first = 0;
            double left = 0.0;
            double right = 0.0;
        };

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
                    clusters.push_back({glyph.character, x, x});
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

    std::size_t TextCarets::characterAt(const BLPoint& at) const {
        // Lines set closer than the font is high share the height between their baselines.
        std::size_t line = 0;
        while (line + 1 < lines_.size() && at.y > (lines_[line].bottom + lines_[line + 1].top) / 2.0) {
            ++line;
        }
        return characterInLine(line, at.x);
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
