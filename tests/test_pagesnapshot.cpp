#include "curvy/base/base64.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/sketchdocument.h"

#include "testowner.h"
#include "testsupport.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using curvy::SketchDocument;

namespace {

    std::uint32_t pixelAt(const BLImage& image, int x, int y) {
        BLImageData data;
        image.get_data(&data);
        return static_cast<const std::uint32_t*>(data.pixel_data)[std::size_t(y) * std::size_t(data.stride / 4) + std::size_t(x)];
    }

    void writeText(const std::filesystem::path& path, const std::string& text) {
        std::ofstream out(path, std::ios::binary);
        out << text;
    }

    class PageSnapshot : public ::testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path_);
        }

        std::string text() const {
            std::ifstream in(path_, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            return buffer.str();
        }

        TestOwner owner_;
        const std::filesystem::path path_ = curvytest::tempFile("curvy_test_snapshot.curvy");
    };

}

TEST(Base64, encodesTheRfcVectorsAndDecodesThemBack) {
    const char* plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    const char* coded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (int i = 0; i < 7; ++i) {
        EXPECT_EQ(curvy::encodeBase64(plain[i]), coded[i]);
        EXPECT_EQ(curvy::decodeBase64(coded[i]), std::optional<std::string>(plain[i]));
    }
    std::string bytes;
    for (int i = 0; i < 256; ++i) {
        bytes += char(i);
    }
    EXPECT_EQ(curvy::decodeBase64(curvy::encodeBase64(bytes)), std::optional<std::string>(bytes)) << "every byte value survives";
}

TEST(Base64, textThatIsNotBase64IsRefused) {
    EXPECT_FALSE(curvy::decodeBase64("Zm9"));         // a length that is no multiple of 4
    EXPECT_FALSE(curvy::decodeBase64("Zm9v!A=="));    // outside the alphabet
    EXPECT_FALSE(curvy::decodeBase64("Zg==Zm9v"));    // padding before the end
    EXPECT_FALSE(curvy::decodeBase64("Z=9v"));
}

TEST_F(PageSnapshot, theLongestSideIs256AndThePageKeepsItsShapeAndColour) {
    auto& document = *owner_.make<SketchDocument>();
    document.newBlank("Tall", 300.0f, 600.0f, 72.0f, curvy::ColorSpace::RGB, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    const BLImage picture = curvy::renderPageSnapshot(document);
    ASSERT_FALSE(picture.is_empty());
    EXPECT_EQ(picture.height(), curvy::kSnapshotSide);
    EXPECT_EQ(picture.width(), 128);
    EXPECT_EQ(pixelAt(picture, 64, 128), 0xFFFF0000u) << "the page colour";
}

TEST_F(PageSnapshot, theArtworkIsInThePicture) {
    auto& document = *owner_.make<SketchDocument>();
    document.newBlank("Circle", 100.0f, 100.0f);
    const curvy::NodeRef layer = document.addLayer("L");
    document.addCircle(layer, 50.0f, 50.0f, 30.0f, newui::Color(0.0f, 0.0f, 1.0f, 1.0f));
    const BLImage picture = curvy::renderPageSnapshot(document, 100);
    ASSERT_EQ(picture.width(), 100);
    EXPECT_EQ(pixelAt(picture, 50, 50), 0xFF0000FFu) << "the circle's fill in the middle";
    EXPECT_EQ(pixelAt(picture, 3, 3), 0xFFFFFFFFu) << "the white page in a corner";
}

TEST_F(PageSnapshot, aPngRoundTripKeepsThePixels) {
    BLImage image(4, 3, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    ctx.fill_all(BLRgba32(0xFF336699u));
    ctx.end();
    const std::string png = curvy::encodePng(image);
    ASSERT_GT(png.size(), 8u);
    EXPECT_EQ(png.substr(1, 3), "PNG");
    const BLImage back = curvy::decodePng(png);
    ASSERT_EQ(back.width(), 4);
    EXPECT_EQ(pixelAt(back, 2, 1), 0xFF336699u);
    EXPECT_TRUE(curvy::decodePng("not a png").is_empty());
    EXPECT_TRUE(curvy::encodePng(BLImage()).empty());
}

TEST_F(PageSnapshot, aSaveWritesTheSnapshotInTheMetaAndBothAnOpenAndTheMetaReaderGetItBack) {
    auto& document = *owner_.make<SketchDocument>();
    document.newBlank("Saved", 200.0f, 100.0f, 72.0f, curvy::ColorSpace::RGB, newui::Color(0.0f, 1.0f, 0.0f, 1.0f));
    document.setSnapshot(curvy::encodePng(curvy::renderPageSnapshot(document)));
    ASSERT_TRUE(document.save(path_.u8string()));
    const std::string written = text();
    EXPECT_LT(written.find("snapshot"), written.find("document")) << "in the meta, which comes first";

    const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(path_.u8string());
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->saved.size(), 20u) << info->saved;
    ASSERT_EQ(info->snapshot.width(), 256);
    EXPECT_EQ(info->snapshot.height(), 128);
    EXPECT_EQ(pixelAt(info->snapshot, 10, 10), 0xFF00FF00u);

    auto& opened = *owner_.make<SketchDocument>();
    ASSERT_TRUE(opened.load(path_.u8string()));
    EXPECT_EQ(opened.snapshot(), document.snapshot()) << "kept, so a later save without a new one still has it";
    opened.newBlank("Next", 10.0f, 10.0f);
    EXPECT_TRUE(opened.snapshot().empty()) << "a new document has none";
}

TEST_F(PageSnapshot, aFileWithoutASnapshotHasAnEmptyOneAndNoCurvyFileHasNoInfo) {
    auto& document = *owner_.make<SketchDocument>();
    document.newBlank("Plain", 50.0f, 50.0f);
    ASSERT_TRUE(document.save(path_.u8string()));
    std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(path_.u8string());
    ASSERT_TRUE(info.has_value());
    EXPECT_FALSE(info->saved.empty());
    EXPECT_TRUE(info->snapshot.is_empty());

    writeText(path_, "{ format: \"other\", meta: { saved: \"x\" } }");
    EXPECT_FALSE(curvy::readCurvyFileInfo(path_.u8string()).has_value());
    writeText(path_, "not json at all {");
    EXPECT_FALSE(curvy::readCurvyFileInfo(path_.u8string()).has_value());
    EXPECT_FALSE(curvy::readCurvyFileInfo((path_.parent_path() / "no such file.curvy").u8string()).has_value());
}

TEST_F(PageSnapshot, theMetaReaderStopsAtMetaAndIsNotFooledByBracesInStringsOrComments) {
    writeText(path_, "// a hand-written file\n{\n  format: 'curvy', version: 3, note: \"} { meta: {\",\n  /* meta: { */ meta: { saved: \"2026-12-14T10:00:00Z\" },\n"
                     "  document: { this part is damaged and never read");
    const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(path_.u8string());
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(info->saved, "2026-12-14T10:00:00Z");
    EXPECT_TRUE(info->snapshot.is_empty());
}

TEST_F(PageSnapshot, aDamagedSnapshotIsDroppedAndTheFileStillOpens) {
    auto& document = *owner_.make<SketchDocument>();
    document.newBlank("Damaged", 50.0f, 50.0f);
    document.setSnapshot(curvy::encodePng(curvy::renderPageSnapshot(document)));
    ASSERT_TRUE(document.save(path_.u8string()));
    std::string written = text();
    const std::size_t at = written.find("snapshot: \"") + 11;
    written.replace(at, 4, "!!!!");
    writeText(path_, written);
    auto& opened = *owner_.make<SketchDocument>();
    EXPECT_TRUE(opened.load(path_.u8string())) << opened.lastError();
    EXPECT_TRUE(opened.snapshot().empty());
    const std::optional<curvy::CurvyFileInfo> info = curvy::readCurvyFileInfo(path_.u8string());
    ASSERT_TRUE(info.has_value());
    EXPECT_TRUE(info->snapshot.is_empty());
}
