#include "curvy/base/geocoordinates.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <vector>

namespace curvy {

    namespace {

        enum class Mark { None, Degrees, Minutes, Seconds };

        struct Number {
            double value = 0.0;
            bool hasSign = false;
            Mark mark = Mark::None;
        };

        struct Part {
            std::vector<Number> numbers;
            char hemisphere = 0;
        };

        bool inRange(double latitude, double longitude) {
            return std::isfinite(latitude) && std::isfinite(longitude) && std::fabs(latitude) <= 90.0 && std::fabs(longitude) <= 180.0;
        }

        std::optional<GeoCoordinates> pair(double latitude, double longitude) {
            if (!inRange(latitude, longitude)) {
                return std::nullopt;
            }
            return GeoCoordinates{latitude, longitude};
        }

        std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
            std::size_t at = 0;
            while ((at = text.find(from, at)) != std::string::npos) {
                text.replace(at, from.size(), to);
                at += to.size();
            }
            return text;
        }

        // The typographic marks people paste, as ASCII: primes and quotes for minutes and seconds, the ordinal and ring for degrees,
        // the minus sign, and the URL escapes a link carries.
        std::string plain(std::string text) {
            const std::pair<const char*, const char*> marks[] = {
                {"\xE2\x80\xB2", "'"},  {"\xE2\x80\xB3", "\""}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x98", "'"}, {"\xE2\x80\x9D", "\""},
                {"\xE2\x80\x9C", "\""}, {"''", "\""},           {"\xC2\xBA", "d"},     {"\xC2\xB0", "d"},     {"\xCB\x9A", "d"},
                {"\xE2\x88\x92", "-"},  {"\xC2\xA0", " "},
            };
            for (const auto& mark : marks) {
                text = replaceAll(text, mark.first, mark.second);
            }
            return text;
        }

        std::string urlDecoded(const std::string& text) {
            std::string out;
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) &&
                    std::isxdigit(static_cast<unsigned char>(text[i + 2]))) {
                    out += char(std::strtol(text.substr(i + 1, 2).c_str(), nullptr, 16));
                    i += 2;
                } else if (text[i] == '+') {
                    out += ' ';
                } else {
                    out += text[i];
                }
            }
            return out;
        }

        // Splits the text into numbers with their marks and hemisphere letters; false on anything else.
        bool tokens(const std::string& text, std::vector<Part>& parts) {
            Part current;
            bool lettersLead = false;
            bool seenAny = false;
            const auto close = [&]() {
                if (!current.numbers.empty()) {
                    parts.push_back(current);
                }
                current = Part();
            };
            std::size_t i = 0;
            while (i < text.size()) {
                const char c = text[i];
                const unsigned char u = static_cast<unsigned char>(c);
                if (std::isspace(u)) {
                    ++i;
                    continue;
                }
                if (c == ',' || c == ';' || c == '/') {
                    close();
                    ++i;
                    continue;
                }
                const char upper = char(std::toupper(u));
                const bool letterEnds = i + 1 >= text.size() || !std::isalpha(static_cast<unsigned char>(text[i + 1]));
                if ((upper == 'N' || upper == 'S' || upper == 'E' || upper == 'W') && letterEnds) {
                    if (!seenAny) {
                        lettersLead = true;
                    }
                    seenAny = true;
                    if (current.numbers.empty()) {
                        if (current.hemisphere != 0) {
                            return false;
                        }
                        current.hemisphere = upper;
                    } else if (lettersLead || current.hemisphere != 0) {
                        close();
                        current.hemisphere = upper;
                    } else {
                        current.hemisphere = upper;
                        close();
                    }
                    ++i;
                    continue;
                }
                if (std::isdigit(u) || c == '-' || c == '+' || c == '.') {
                    const char* start = text.c_str() + i;
                    char* end = nullptr;
                    const double value = std::strtod(start, &end);
                    if (end == start) {
                        return false;
                    }
                    i += std::size_t(end - start);
                    Number number{value, c == '-' || c == '+', Mark::None};
                    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
                        ++i;
                    }
                    if (i < text.size()) {
                        if (text[i] == 'd' || text[i] == 'D') {
                            number.mark = Mark::Degrees;
                            ++i;
                        } else if (text[i] == '\'') {
                            number.mark = Mark::Minutes;
                            ++i;
                        } else if (text[i] == '"') {
                            number.mark = Mark::Seconds;
                            ++i;
                        }
                    }
                    const bool full = current.numbers.size() == 3 || (!current.numbers.empty() && current.numbers.back().mark == Mark::Seconds);
                    if ((number.mark == Mark::Degrees && !current.numbers.empty()) || full) {
                        close();
                    }
                    current.numbers.push_back(number);
                    seenAny = true;
                    continue;
                }
                return false;
            }
            close();
            return true;
        }

        std::optional<double> degreesOf(const std::vector<Number>& numbers) {
            if (numbers.empty() || numbers.size() > 3) {
                return std::nullopt;
            }
            const Mark order[] = {Mark::Degrees, Mark::Minutes, Mark::Seconds};
            double total = 0.0;
            for (std::size_t i = 0; i < numbers.size(); ++i) {
                const Number& n = numbers[i];
                if (n.mark != Mark::None && n.mark != order[i]) {
                    return std::nullopt;
                }
                if (i > 0) {
                    if (n.hasSign || n.value < 0.0 || n.value >= 60.0 || numbers[i - 1].value != std::floor(numbers[i - 1].value)) {
                        return std::nullopt;
                    }
                }
                total += std::fabs(n.value) / std::pow(60.0, double(i));
            }
            return numbers[0].value < 0.0 ? -total : total;
        }

        std::optional<GeoCoordinates> fromWords(const std::string& text) {
            std::vector<Part> parts;
            if (!tokens(text, parts)) {
                return std::nullopt;
            }
            if (parts.size() == 1 && parts[0].hemisphere == 0) {
                const std::vector<Number> all = parts[0].numbers;
                const std::size_t half = all.size() / 2;
                if (all.size() % 2 != 0 || half == 0 || half > 3) {
                    return std::nullopt;
                }
                parts = {Part{{all.begin(), all.begin() + long(half)}, 0}, Part{{all.begin() + long(half), all.end()}, 0}};
            }
            if (parts.size() != 2) {
                return std::nullopt;
            }
            double values[2] = {0.0, 0.0};
            for (int i = 0; i < 2; ++i) {
                const std::optional<double> value = degreesOf(parts[std::size_t(i)].numbers);
                if (!value) {
                    return std::nullopt;
                }
                const char h = parts[std::size_t(i)].hemisphere;
                if (h != 0 && *value < 0.0) {
                    return std::nullopt;
                }
                values[i] = (h == 'S' || h == 'W') ? -*value : *value;
            }
            const auto isLongitude = [](char h) { return h == 'E' || h == 'W'; };
            const auto isLatitude = [](char h) { return h == 'N' || h == 'S'; };
            const char first = parts[0].hemisphere;
            const char second = parts[1].hemisphere;
            if ((isLatitude(first) && isLatitude(second)) || (isLongitude(first) && isLongitude(second))) {
                return std::nullopt;
            }
            if (isLongitude(first) || isLatitude(second)) {
                return pair(values[1], values[0]);
            }
            return pair(values[0], values[1]);
        }

        const char* const kNumber = "([-+]?\\d{1,3}(?:\\.\\d+)?)";

        std::optional<GeoCoordinates> fromLink(const std::string& link) {
            const std::string text = urlDecoded(link);
            const std::string n = kNumber;
            const std::string sep = "\\s*,\\s*";
            const std::vector<std::pair<std::regex, bool>> patterns = {
                {std::regex("!3d" + n + "!4d" + n), false},
                {std::regex("[?&#]mlat=" + n + "&mlon=" + n), false},
                {std::regex("[?&#]mlon=" + n + "&mlat=" + n), true},
                {std::regex("#map=\\d+(?:\\.\\d+)?/" + n + "/" + n), false},
                {std::regex("^geo:" + n + sep + n, std::regex::icase), false},
                {std::regex("[?&](?:q|query|ll|sll|center|daddr|destination|loc)=(?:loc:)?" + n + sep + n), false},
                {std::regex("[?&]cp=" + n + "~" + n), false},
                {std::regex("@" + n + sep + n), false},
            };
            for (const auto& pattern : patterns) {
                std::smatch match;
                if (std::regex_search(text, match, pattern.first)) {
                    const double a = std::strtod(match[1].str().c_str(), nullptr);
                    const double b = std::strtod(match[2].str().c_str(), nullptr);
                    return pattern.second ? pair(b, a) : pair(a, b);
                }
            }
            return std::nullopt;
        }

        std::string trimmed(const std::string& text) {
            std::size_t begin = 0;
            std::size_t end = text.size();
            while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
                ++begin;
            }
            while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
                --end;
            }
            return text.substr(begin, end - begin);
        }

    }

    std::optional<GeoCoordinates> parseCoordinates(const std::string& text) {
        const std::string clean = trimmed(plain(text));
        if (clean.empty()) {
            return std::nullopt;
        }
        std::string lower;
        for (char c : clean) {
            lower += char(std::tolower(static_cast<unsigned char>(c)));
        }
        if (lower.find("://") != std::string::npos || lower.rfind("geo:", 0) == 0 || lower.rfind("www.", 0) == 0 ||
            lower.rfind("maps.", 0) == 0) {
            return fromLink(clean);
        }
        return fromWords(clean);
    }

    std::string coordinatesText(double latitude, double longitude) {
        char text[64];
        std::snprintf(text, sizeof text, "%.6f, %.6f", latitude, longitude);
        return text;
    }

}
