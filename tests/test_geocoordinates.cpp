#include "curvy/base/geocoordinates.h"

#include <gtest/gtest.h>

using curvy::parseCoordinates;

namespace {

    void expectReads(const std::string& text, double latitude, double longitude) {
        const auto read = parseCoordinates(text);
        ASSERT_TRUE(read.has_value()) << text;
        EXPECT_NEAR(latitude, read->latitude, 1e-4) << text;
        EXPECT_NEAR(longitude, read->longitude, 1e-4) << text;
    }

}

TEST(GeoCoordinates, DecimalPairsReadWithCommasSemicolonsOrSpaces) {
    expectReads("48.8584, 2.2945", 48.8584, 2.2945);
    expectReads("  48.8584,2.2945  ", 48.8584, 2.2945);
    expectReads("-33.8568 151.2153", -33.8568, 151.2153);
    expectReads("40.6892; -74.0445", 40.6892, -74.0445);
    expectReads("48.8584,\xC2\xA0\xE2\x88\x92" "2.2945", 48.8584, -2.2945);
}

TEST(GeoCoordinates, DegreesMinutesSecondsReadWithHemispheresInEitherPlace) {
    expectReads("48\xC2\xB0" "51'30\"N 2\xC2\xB0" "17'40\"E", 48.858333, 2.294444);
    expectReads("48\xC2\xB0" "51\xE2\x80\xB2" "30\xE2\x80\xB3" " N, 2\xC2\xB0" "17\xE2\x80\xB2" "40\xE2\x80\xB3" " E", 48.858333, 2.294444);
    expectReads("33\xC2\xB0" "51'24\"S 151\xC2\xB0" "12'55\"E", -33.856667, 151.215278);
    expectReads("N 48 51.5 E 2 17.67", 48.858333, 2.2945);
    expectReads("48 51 30 N 2 17 40 W", 48.858333, -2.294444);
    expectReads("48.8584\xC2\xB0 N, 2.2945\xC2\xB0 E", 48.8584, 2.2945);
    expectReads("2\xC2\xB0" "17'40\"E 48\xC2\xB0" "51'30\"N", 48.858333, 2.294444);
    expectReads("48\xC2\xB0" "51'30\" 2\xC2\xB0" "17'40\"", 48.858333, 2.294444);
    expectReads("48 51 30 2 17 40", 48.858333, 2.294444);
}

TEST(GeoCoordinates, MapLinksGiveTheCoordinatesTheyCarry) {
    expectReads("https://www.google.com/maps/place/Eiffel+Tower/@48.8583701,2.2919064,17z/data=!3m1!4b1!4m6!3m5!1s0x0:0x0!8m2!3d48.8583701!4d2.2944813",
                48.8583701, 2.2944813);
    expectReads("https://www.google.com/maps/@48.8583701,2.2919064,17z", 48.8583701, 2.2919064);
    expectReads("https://maps.google.com/?q=48.8584,2.2945", 48.8584, 2.2945);
    expectReads("https://www.google.com/maps/search/?api=1&query=48.8584%2C2.2945", 48.8584, 2.2945);
    expectReads("https://www.openstreetmap.org/?mlat=48.8584&mlon=2.2945#map=17/48.8584/2.2945", 48.8584, 2.2945);
    expectReads("https://www.openstreetmap.org/#map=17/-33.8568/151.2153", -33.8568, 151.2153);
    expectReads("https://maps.apple.com/?ll=40.6892,-74.0445&q=Statue", 40.6892, -74.0445);
    expectReads("https://www.bing.com/maps?cp=48.8584~2.2945&lvl=17", 48.8584, 2.2945);
    expectReads("geo:48.8584,2.2945?z=17", 48.8584, 2.2945);
}

TEST(GeoCoordinates, TextThatIsNotCoordinatesOrIsOutOfRangeReadsAsNothing) {
    for (const char* text : {"", "Paris", "48.8584", "48.8584, 2.2945, 7", "91, 10", "10, 181", "48 N 2 N", "2 E 48 W", "48 61 0 N 2 0 0 E",
                             "48.5 30 N 2 E", "-48 N, 2 E", "https://example.com/page", "48.8584, 2.2945 Sydney"}) {
        EXPECT_FALSE(parseCoordinates(text).has_value()) << text;
    }
}

TEST(GeoCoordinates, TheTextFormReadsBack) {
    EXPECT_EQ("48.858400, -2.294500", curvy::coordinatesText(48.8584, -2.2945));
    expectReads(curvy::coordinatesText(-33.856812, 151.215312), -33.856812, 151.215312);
}
