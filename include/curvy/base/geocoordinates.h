#pragma once

#include <optional>
#include <string>

namespace curvy {

    // A latitude and longitude in degrees (WGS 84), as a person typed or pasted them.
    // @reflect ignore=true
    struct GeoCoordinates {
        double latitude = 0.0;
        double longitude = 0.0;
    };

    // Reads coordinates in the forms people paste (docs/io-plan.md MD-2): decimal degrees ("48.8584, 2.2945", "-33.86 151.21",
    // "48.8584° N, 2.2945° E"), degrees and minutes or degrees, minutes and seconds with or without hemisphere letters
    // ("48°51'30\"N 2°17'40\"E", "N 48 51.5 E 2 17.67", typographic primes too), and a map link that carries them (Google Maps
    // "!3d..!4d..", "@lat,lon", "q=" / "ll=" / "query=" / "center=", OpenStreetMap "#map=z/lat/lon" and "mlat=&mlon=", Bing "cp=lat~lon",
    // "geo:lat,lon"). Nothing when the text is not one or the values are out of range (latitude -90..90, longitude -180..180).
    std::optional<GeoCoordinates> parseCoordinates(const std::string& text);

    // "48.858400, 2.294500": six decimals (about 10 cm), the form parseCoordinates reads back.
    std::string coordinatesText(double latitude, double longitude);

}
