#include "curvy/document/documentmetadata.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace curvy {

    namespace {

        bool digits(const std::string& text, std::size_t from, std::size_t count, int& out) {
            if (from + count > text.size()) {
                return false;
            }
            out = 0;
            for (std::size_t i = from; i < from + count; ++i) {
                if (!std::isdigit(static_cast<unsigned char>(text[i]))) {
                    return false;
                }
                out = out * 10 + (text[i] - '0');
            }
            return true;
        }

        bool validDate(const std::string& text) {
            int year = 0, month = 0, day = 0;
            if (text.size() < 10 || !digits(text, 0, 4, year) || text[4] != '-' || !digits(text, 5, 2, month) || text[7] != '-' ||
                !digits(text, 8, 2, day)) {
                return false;
            }
            static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            if (month < 1 || month > 12) {
                return false;
            }
            const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            const int most = lengths[month - 1] + (month == 2 && leap ? 1 : 0);
            if (day < 1 || day > most) {
                return false;
            }
            if (text.size() == 10) {
                return true;
            }
            int hour = 0, minute = 0, second = 0;
            return text.size() == 20 && text[10] == 'T' && digits(text, 11, 2, hour) && text[13] == ':' && digits(text, 14, 2, minute) &&
                   text[16] == ':' && digits(text, 17, 2, second) && text[19] == 'Z' && hour < 24 && minute < 60 && second < 60;
        }

        std::optional<std::string> normalisedNumber(const std::string& text) {
            if (text.empty() || std::isspace(static_cast<unsigned char>(text.front()))) {
                return std::nullopt;
            }
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (end != text.c_str() + text.size() || !std::isfinite(value)) {
                return std::nullopt;
            }
            char buffer[32];
            for (int precision = 1; precision <= 17; ++precision) {
                std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
                if (std::strtod(buffer, nullptr) == value) {
                    break;
                }
            }
            return std::string(buffer);
        }

        std::optional<std::string> normalisedColor(const std::string& text) {
            if ((text.size() != 7 && text.size() != 9) || text[0] != '#') {
                return std::nullopt;
            }
            std::string out = "#";
            for (std::size_t i = 1; i < text.size(); ++i) {
                const unsigned char c = static_cast<unsigned char>(text[i]);
                if (!std::isxdigit(c)) {
                    return std::nullopt;
                }
                out += char(std::tolower(c));
            }
            return out;
        }

    }

    const char* fieldTypeName(MetadataFieldType type) {
        switch (type) {
            case MetadataFieldType::Number:
                return "number";
            case MetadataFieldType::Date:
                return "date";
            case MetadataFieldType::Color:
                return "color";
            case MetadataFieldType::Text:
                break;
        }
        return "text";
    }

    std::optional<MetadataFieldType> fieldTypeFromName(const std::string& name) {
        for (const MetadataFieldType type : {MetadataFieldType::Text, MetadataFieldType::Number, MetadataFieldType::Date, MetadataFieldType::Color}) {
            if (name == fieldTypeName(type)) {
                return type;
            }
        }
        return std::nullopt;
    }

    std::optional<std::string> normalisedFieldValue(MetadataFieldType type, const std::string& text) {
        switch (type) {
            case MetadataFieldType::Number:
                return normalisedNumber(text);
            case MetadataFieldType::Date:
                if (!validDate(text)) {
                    return std::nullopt;
                }
                return text;
            case MetadataFieldType::Color:
                return normalisedColor(text);
            case MetadataFieldType::Text:
                break;
        }
        return text;
    }

    std::string locationProblem(const GeoLocation& location) {
        if (!std::isfinite(location.latitude) || location.latitude < -90.0 || location.latitude > 90.0) {
            return "the latitude must be a number from -90 to 90";
        }
        if (!std::isfinite(location.longitude) || location.longitude < -180.0 || location.longitude > 180.0) {
            return "the longitude must be a number from -180 to 180";
        }
        if (location.altitude && !std::isfinite(*location.altitude)) {
            return "the altitude must be a finite number";
        }
        return std::string();
    }

    bool DocumentMetadata::operator==(const DocumentMetadata& other) const {
        return title == other.title && authors == other.authors && description == other.description && keywords == other.keywords &&
               copyright == other.copyright && licence == other.licence && created == other.created && modified == other.modified &&
               custom == other.custom && location == other.location;
    }

    const MetadataField* DocumentMetadata::field(const std::string& name) const {
        for (const MetadataField& entry : custom) {
            if (entry.name == name) {
                return &entry;
            }
        }
        return nullptr;
    }

}
