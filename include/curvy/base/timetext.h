#pragma once

#include <ctime>
#include <optional>
#include <string>

namespace curvy {

    // Seconds since the epoch of a UTC ISO 8601 time as a .curvy file's meta writes it ("2026-12-14T10:00:00Z"); nothing when it is not one.
    std::optional<std::time_t> parseIsoUtc(const std::string& text);
    // The UTC ISO 8601 text of `when` ("2026-12-14T10:00:00Z").
    std::string formatIsoUtc(std::time_t when);

    // When a document was saved, as the recent documents say it: "saved just now", "saved 5 minutes ago", "saved 3 hours ago",
    // "saved yesterday", "saved 4 days ago", then "saved 14 Mar 2026". Empty when `savedIsoUtc` is not a time.
    std::string savedAgoText(const std::string& savedIsoUtc, std::time_t now);

}
