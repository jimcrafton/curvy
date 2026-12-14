#include "curvy/base/timetext.h"

#include <cstdio>

namespace curvy {

    std::optional<std::time_t> parseIsoUtc(const std::string& text) {
        int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
        char zone = 0;
        if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%c", &year, &month, &day, &hour, &minute, &second, &zone) != 7 || zone != 'Z') {
            return std::nullopt;
        }
        std::tm parts{};
        parts.tm_year = year - 1900;
        parts.tm_mon = month - 1;
        parts.tm_mday = day;
        parts.tm_hour = hour;
        parts.tm_min = minute;
        parts.tm_sec = second;
        const std::time_t when = _mkgmtime(&parts);
        if (when == std::time_t(-1)) {
            return std::nullopt;
        }
        return when;
    }

    std::string formatIsoUtc(std::time_t when) {
        std::tm parts{};
        if (gmtime_s(&parts, &when) != 0) {
            return std::string();
        }
        char text[32];
        std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &parts);
        return text;
    }

    std::string savedAgoText(const std::string& savedIsoUtc, std::time_t now) {
        const std::optional<std::time_t> saved = parseIsoUtc(savedIsoUtc);
        if (!saved) {
            return std::string();
        }
        const long long seconds = (long long)(now - *saved);
        auto plural = [](long long count, const char* unit) {
            return "saved " + std::to_string(count) + " " + unit + (count == 1 ? "" : "s") + " ago";
        };
        if (seconds < 60) {
            return "saved just now";
        }
        if (seconds < 3600) {
            return plural(seconds / 60, "minute");
        }
        if (seconds < 86400) {
            return plural(seconds / 3600, "hour");
        }
        if (seconds < 2 * 86400) {
            return "saved yesterday";
        }
        if (seconds < 7 * 86400) {
            return plural(seconds / 86400, "day");
        }
        std::tm parts{};
        const std::time_t when = *saved;
        if (localtime_s(&parts, &when) != 0) {
            return std::string();
        }
        char text[32];
        std::strftime(text, sizeof(text), "%d %b %Y", &parts);
        return std::string("saved ") + (text[0] == '0' ? text + 1 : text);
    }

}
