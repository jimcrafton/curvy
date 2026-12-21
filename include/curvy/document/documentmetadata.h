#pragma once

#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // What a custom metadata field holds. Its value is kept as text in one form per type (normalisedFieldValue).
    enum class MetadataFieldType { Text, Number, Date, Color };

    // "text", "number", "date", "color" (the .curvy file and Python use these).
    const char* fieldTypeName(MetadataFieldType type);
    std::optional<MetadataFieldType> fieldTypeFromName(const std::string& name);

    // `text` in the stored form of `type`: a number as the shortest text that reads back as the same double, a date as YYYY-MM-DD or a UTC
    // time YYYY-MM-DDTHH:MM:SSZ, a colour as #rrggbb or #rrggbbaa in lower case, text as it is. Nothing when `text` is not one.
    std::optional<std::string> normalisedFieldValue(MetadataFieldType type, const std::string& text);

    // One field the author added: a name (unique in the document) and a typed value.
    // @reflect ignore=true
    struct MetadataField {
        std::string name;
        MetadataFieldType type = MetadataFieldType::Text;
        std::string value;
        bool operator==(const MetadataField& other) const { return name == other.name && type == other.type && value == other.value; }
        bool operator!=(const MetadataField& other) const { return !(*this == other); }
    };

    // Where the document was made, only when the author gives it. Degrees (WGS 84), altitude in metres.
    // @reflect ignore=true
    struct GeoLocation {
        double latitude = 0.0;
        double longitude = 0.0;
        std::optional<double> altitude;
        std::string placeName;
        bool operator==(const GeoLocation& other) const {
            return latitude == other.latitude && longitude == other.longitude && altitude == other.altitude && placeName == other.placeName;
        }
        bool operator!=(const GeoLocation& other) const { return !(*this == other); }
    };

    // Empty when `location` can be stored, else why not (latitude -90..90, longitude -180..180, all finite).
    std::string locationProblem(const GeoLocation& location);

    // The document's metadata (docs/io-plan.md MD-1): setup, not graph content, saved in the .curvy file's meta.
    // @reflect ignore=true
    struct DocumentMetadata {
        std::string title;
        std::vector<std::string> authors;    // the first is the author
        std::string description;
        std::vector<std::string> keywords;
        std::string copyright;
        std::string licence;
        std::string created;                 // UTC, ISO 8601; set by the document's first save
        std::string modified;                // UTC, ISO 8601; set by every save
        std::vector<MetadataField> custom;   // in the order added
        std::optional<GeoLocation> location;

        bool operator==(const DocumentMetadata& other) const;
        bool operator!=(const DocumentMetadata& other) const { return !(*this == other); }
        // The custom field called `name`, or null.
        const MetadataField* field(const std::string& name) const;
    };

}
