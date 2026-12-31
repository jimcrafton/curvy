#include "curvy/base/contenthash.h"
#include "curvy/base/zipfile.h"

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using curvy::ZipReader;
using curvy::ZipWriter;

namespace {

    std::string archive(const std::string& text, const std::string& raw) {
        std::ostringstream out(std::ios::binary);
        ZipWriter zip(out);
        zip.add("drawing.json5", text, true);
        zip.add(u8"pictures/gr\u00fcn.png", raw, false);
        zip.add("empty", "", true);
        zip.finish();
        return out.str();
    }

}

TEST(ContentHash, isSha256) {
    EXPECT_EQ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", curvy::contentHash(""));
    EXPECT_EQ("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", curvy::contentHash("abc"));
    EXPECT_EQ("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", curvy::contentHash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"));
    EXPECT_EQ("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", curvy::contentHash(std::string(1000000, 'a')));
}

TEST(ZipFile, readsBackWhatItWrote) {
    const std::string text(200000, 'x'), raw("\0\1\2PK\5\6", 7);
    const std::string bytes = archive(text, raw);
    EXPECT_LT(bytes.size(), 2000u) << "the text is compressed";
    EXPECT_TRUE(ZipReader::recognises(bytes));
    EXPECT_FALSE(ZipReader::recognises("{ format:"));
    std::istringstream in(bytes, std::ios::binary);
    ZipReader zip(in);
    EXPECT_EQ(3u, zip.names().size());
    EXPECT_EQ(text, zip.read("drawing.json5").value());
    EXPECT_EQ(raw, zip.read(u8"pictures/gr\u00fcn.png").value());
    EXPECT_EQ("", zip.read("empty").value());
    EXPECT_FALSE(zip.read("other").has_value());
    EXPECT_FALSE(zip.has("other"));
}

TEST(ZipFile, theSameContentGivesTheSameBytes) {
    EXPECT_EQ(archive("a", "b"), archive("a", "b"));
}

TEST(ZipFile, changedInPlaceItKeepsWhatStaysAndCutShortItIsTheOldOne) {
    const std::string raw(5000, 'r'), added(3000, 'n'), whole = archive("old text", raw), picture = u8"pictures/gr\u00fcn.png";
    std::stringstream file(whole, std::ios::binary | std::ios::in | std::ios::out);
    ZipReader old(file);
    EXPECT_TRUE(old.whole());
    ZipWriter zip(file, old);
    zip.add("drawing.json5", "new text", true);
    EXPECT_FALSE(zip.keep(picture, raw.size() + 1)) << "another size";
    EXPECT_FALSE(zip.keep("pictures/other.png", 1));
    EXPECT_TRUE(zip.keep(picture, raw.size()));
    zip.add("pictures/new.png", added, false);
    zip.finish();
    const std::string changed = file.str();
    EXPECT_EQ(whole, changed.substr(0, whole.size())) << "until the new list is there the old archive is untouched";
    EXPECT_LT(changed.size(), whole.size() + added.size() + 600);
    for (std::size_t length = whole.size(); length < changed.size(); length += 37) {
        std::istringstream cut(changed.substr(0, length), std::ios::binary);
        ZipReader before(cut);
        EXPECT_EQ("old text", before.read("drawing.json5").value()) << "cut at " << length;
        EXPECT_EQ(raw, before.read(picture).value());
        EXPECT_EQ(length == whole.size(), before.whole());
    }

    zip.wipeDropped();
    ZipReader now(file);
    EXPECT_TRUE(now.whole());
    EXPECT_EQ((std::vector<std::string>{"drawing.json5", picture, "pictures/new.png"}), now.names());
    EXPECT_EQ("new text", now.read("drawing.json5").value());
    EXPECT_EQ(raw, now.read(picture).value());
    EXPECT_EQ(added, now.read("pictures/new.png").value());
    EXPECT_TRUE(ZipReader::recognises(file.str()));
}

// Whatever is cut or changed, reading ends in an exception or in the right bytes, never in a crash.
TEST(ZipFile, refusesADamagedArchive) {
    const std::string text = "some text that is long enough to be packed, packed, packed, packed", raw = "raw bytes";
    const std::string whole = archive(text, raw);
    const auto tryIt = [&](const std::string& bytes) {
        std::istringstream in(bytes, std::ios::binary);
        try {
            ZipReader zip(in);
            for (const std::string& name : zip.names()) {
                const std::optional<std::string> got = zip.read(name);
                ASSERT_TRUE(got.has_value());
                EXPECT_TRUE(*got == text || *got == raw || got->empty());
            }
        } catch (const std::runtime_error&) {
        }
    };
    for (std::size_t length = 0; length < whole.size(); ++length) {
        tryIt(whole.substr(0, length));
    }
    for (std::size_t at = 0; at < whole.size(); ++at) {
        for (const char flip : {char(0xFF), char(0x01), char(0x80)}) {
            std::string bytes = whole;
            bytes[at] = char(bytes[at] ^ flip);
            tryIt(bytes);
        }
    }
    std::string changed = whole;
    changed[changed.find("raw bytes")] = 'R';
    std::istringstream in(changed, std::ios::binary);
    ZipReader zip(in);
    EXPECT_THROW(zip.read(u8"pictures/gr\u00fcn.png"), std::runtime_error);
}
