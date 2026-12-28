#include "curvy/base/lrucache.h"
#include "curvy/document/textlayout.h"

#include <gtest/gtest.h>

#include <string>

using curvy::LruCache;

TEST(LruCacheTest, theOnesNotAskedForTheLongestGo) {
    LruCache<std::string, int> cache(30);
    cache.put("a", 1, 10);
    cache.put("b", 2, 10);
    cache.put("c", 3, 10);
    ASSERT_NE(nullptr, cache.find("a"));
    cache.put("d", 4, 10);
    EXPECT_EQ(nullptr, cache.find("b"));
    EXPECT_NE(nullptr, cache.find("a"));
    EXPECT_NE(nullptr, cache.find("c"));
    EXPECT_NE(nullptr, cache.find("d"));
    EXPECT_EQ(30u, cache.bytes());
    EXPECT_EQ(3u, cache.size());
}

TEST(LruCacheTest, aKeyPutAgainIsReplacedAndABigValueStandsAlone) {
    LruCache<std::string, int> cache(30);
    cache.put("a", 1, 10);
    cache.put("a", 5, 20);
    EXPECT_EQ(20u, cache.bytes());
    EXPECT_EQ(5, *cache.find("a"));
    cache.put("big", 6, 100);
    EXPECT_EQ(1u, cache.size());
    EXPECT_EQ(6, *cache.find("big"));
    cache.put("a", 7, 10);
    EXPECT_EQ(1u, cache.size());
    EXPECT_EQ(10u, cache.bytes());
}

TEST(LruCacheTest, shapedLinesStayWithinTheirLimit) {
    curvy::TextStyle style;
    style.font = curvy::textfonts::substitute();
    const std::string filler(2000, 'a');
    const std::string again = "asked for all the time";
    curvy::layoutText(again, style);
    std::size_t most = 0;
    for (int i = 0; i < 1500; ++i) {   // more than the lines may take
        curvy::layoutText(std::to_string(i) + filler, style);
        const std::size_t shaped = curvy::textfonts::shapedCount();
        curvy::layoutText(again, style);
        ASSERT_EQ(shaped, curvy::textfonts::shapedCount()) << i;
        most = std::max(most, curvy::textfonts::cacheUse().bytes);
    }
    const curvy::textfonts::CacheUse use = curvy::textfonts::cacheUse();
    EXPECT_LE(most, use.limit);
    EXPECT_LT(use.lines, 1500u) << "the first are gone";
}
