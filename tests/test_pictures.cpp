// Pictures and the Image node (docs/images-symbols-undo-plan.md, DG-53).
#include "curvy/base/contenthash.h"
#include "curvy/base/zipfile.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/picture.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace curvy;
namespace fs = std::filesystem;

namespace {

    constexpr std::uint32_t kRed = 0xFFFF0000u, kBlue = 0xFF0000FFu, kClear = 0x00000000u;

    // The left half of one colour, the right half of the other.
    std::string twoColours(int width, int height, std::uint32_t left = kRed, std::uint32_t right = kBlue) {
        BLImage image(width, height, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        ctx.fill_rect(BLRect(0, 0, width / 2, height), BLRgba32(left));
        ctx.fill_rect(BLRect(width / 2, 0, width - width / 2, height), BLRgba32(right));
        ctx.end();
        return encodePng(image);
    }

    std::uint32_t pixelAt(const BLImage& image, int x, int y) {
        BLImageData data;
        image.get_data(&data);
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride)[x];
    }

    std::string wholeFile(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    void writeFile(const fs::path& path, const std::string& bytes) {
        std::ofstream(path, std::ios::binary) << bytes;
    }

    class Pictures : public ::testing::Test {
    protected:
        void SetUp() override {
            folder_ = curvytest::tempFile((std::string("curvyPictures_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()).c_str());
            fs::remove_all(folder_);
            fs::create_directories(folder_);
            document().newBlank("Pictures", 400.0f, 300.0f);
            layer_ = document().addLayer();
            document().undoStack().clear();
        }
        void TearDown() override {
            std::error_code ignored;
            fs::remove_all(folder_, ignored);
        }
        SketchDocument& document() { return document_; }
        SketchDocument& other() { return *owner_.make<SketchDocument>(); }
        std::string file(const char* name) const { return (folder_ / fs::u8path(name)).u8string(); }
        NodeRef addTwoColours(const BLRect& box = BLRect(100, 50, 200, 100)) {
            return document().addImage(layer_, pictures::add(twoColours(40, 20), "photo one.png"), box);
        }
        static BLImage painted(SketchDocument& document) {
            BLImage image(400, 300, BL_FORMAT_PRGB32);
            BLContext ctx(image);
            ctx.clear_all();
            const jitnodes::GeometryHandle geometry = document.artwork();
            ArtworkPainter::paint(ctx, *geometry, BLRect(0, 0, 400, 300), 0.0, 0.0, 1.0, ArtworkPainter::EffectMap());
            ctx.end();
            return image;
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_;
        fs::path folder_;
    };

}

TEST_F(Pictures, theSameBytesAreOnePicture) {
    const std::string bytes = twoColours(8, 4);
    const PictureHandle one = pictures::add(bytes, "a.png"), two = pictures::add(bytes, "b.png");
    ASSERT_NE(nullptr, one);
    EXPECT_EQ(one, two);
    EXPECT_EQ(contentHash(bytes), one->key());
    EXPECT_EQ(8, one->width());
    EXPECT_EQ(4, one->height());
    EXPECT_EQ("png", one->extension());
    std::string error;
    EXPECT_EQ(nullptr, pictures::add("no picture", "c.png", &error));
    EXPECT_FALSE(error.empty());
}

TEST_F(Pictures, aPictureGoesWithItsLastHolder) {
    const std::size_t before = pictures::decodedBytes();
    PictureHandle picture = pictures::add(twoColours(64, 64), "a.png");
    const std::string key = picture->key();
    EXPECT_EQ(before + 64 * 64 * 4, pictures::decodedBytes());
    picture.reset();
    EXPECT_EQ(nullptr, pictures::find(key));
    EXPECT_EQ(before, pictures::decodedBytes());
}

TEST_F(Pictures, thePixelsAreDecodedAgainPastTheLimit) {
    pictures::setDecodedLimit(64 * 64 * 4);
    const PictureHandle one = pictures::add(twoColours(64, 64), "a.png"), two = pictures::add(twoColours(64, 60), "b.png");
    EXPECT_LE(pictures::decodedBytes(), std::size_t(64 * 64 * 4));
    EXPECT_EQ(kRed, pixelAt(one->pixels(), 1, 1));
    EXPECT_EQ(kBlue, pixelAt(two->pixels(), 60, 1));
    EXPECT_LE(pictures::decodedBytes(), std::size_t(64 * 64 * 4));
    pictures::setDecodedLimit(pictures::kDecodedLimit);
}

TEST_F(Pictures, eachLevelIsHalfTheLast) {
    const PictureHandle picture = pictures::add(twoColours(40, 21), "a.png");
    const BLImage half = picture->pixels(1);
    EXPECT_EQ(20, half.width());
    EXPECT_EQ(11, half.height());
    EXPECT_EQ(kBlue, pixelAt(picture->pixels(), 35, 20));
    EXPECT_EQ(kBlue, pixelAt(half, 17, 9));
    EXPECT_EQ(kRed, pixelAt(half, 2, 2));
    EXPECT_EQ(kBlue, pixelAt(half, 17, 10));
    EXPECT_EQ(1, picture->pixels(12).width());
}

TEST_F(Pictures, manyThreadsReadOne) {
    const PictureHandle picture = pictures::add(twoColours(300, 300), "a.png", 300, 300);
    std::vector<std::thread> threads;
    std::atomic<int> right{0};
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&, i] { right += pixelAt(picture->pixels(i % 4), 1, 1) == kRed ? 1 : 0; });
    }
    for (std::thread& each : threads) {
        each.join();
    }
    EXPECT_EQ(8, right.load());
}

TEST_F(Pictures, addImageIsOneStepAndAnObject) {
    const NodeRef image = addTwoColours();
    EXPECT_TRUE(document().isImage(image));
    EXPECT_FALSE(document().isImage(layer_));
    EXPECT_EQ("photo one", document().itemLabel(image));
    EXPECT_EQ(std::vector<NodeRef>{image}, document().images());
    EXPECT_EQ("", document().missingPictureOf(image));
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(SketchDocument::copiedItemsBounds(document().copyItems({image}), x0, y0, x1, y1));
    EXPECT_NEAR(100, x0, 1e-3);
    EXPECT_NEAR(150, y1, 1e-3);
    EXPECT_EQ(1u, document().undoStack().depth());
    document().undoStack().undo();
    EXPECT_TRUE(document().images().empty());
    document().undoStack().redo();
    ASSERT_EQ(1u, document().images().size());
    EXPECT_NE(nullptr, document().pictureOf(document().images()[0]));
    EXPECT_THROW(document().addImage(layer_, nullptr, BLRect(0, 0, 1, 1)), std::runtime_error);
    EXPECT_THROW(document().addImage(layer_, pictures::add(twoColours(4, 4), "a"), BLRect(0, 0, 0, 1)), std::runtime_error);
}

TEST_F(Pictures, itIsDrawnInItsBox) {
    const NodeRef image = addTwoColours();
    BLImage page = painted(document());
    EXPECT_EQ(kRed, pixelAt(page, 120, 100));
    EXPECT_EQ(kBlue, pixelAt(page, 280, 100));
    EXPECT_EQ(kClear, pixelAt(page, 90, 100));
    EXPECT_EQ(kClear, pixelAt(page, 120, 160));
    // Turned half round, the colours change sides.
    document().transformItems({image}, jitnodes::Matrix2D::translation(-200, -100).then(jitnodes::Matrix2D::scaling(-1.0)).then(jitnodes::Matrix2D::translation(200, 100)), "Turn");
    page = painted(document());
    EXPECT_EQ(kBlue, pixelAt(page, 120, 100));
    EXPECT_EQ(kRed, pixelAt(page, 280, 100));
}

TEST_F(Pictures, aCropTrimsWithoutScaling) {
    const NodeRef image = addTwoColours();
    document().setGraphFloats(document().imageNodeOf(image), {{"cropLeft", 0.25f}}, "Edit");
    const BLImage page = painted(document());
    EXPECT_EQ(kClear, pixelAt(page, 120, 100));
    EXPECT_EQ(kRed, pixelAt(page, 170, 100));
    EXPECT_EQ(kBlue, pixelAt(page, 230, 100));
}

TEST_F(Pictures, opacityAndSmoothing) {
    const NodeRef image = addTwoColours();
    const NodeRef inner = document().imageNodeOf(image);
    document().setGraphFloats(inner, {{"opacity", 0.5f}}, "Edit");
    EXPECT_NEAR(128, int(pixelAt(painted(document()), 120, 100) >> 24), 2);
    document().setGraphFloats(inner, {{"opacity", 1.0f}}, "Edit");
    const std::uint32_t smooth = pixelAt(painted(document()), 200, 100);
    EXPECT_NE(kRed, smooth);
    EXPECT_NE(kBlue, smooth);
    document().setGraphFloats(inner, {{"smoothing", 0.0f}}, "Edit");
    EXPECT_EQ(kBlue, pixelAt(painted(document()), 200, 100));
}

TEST_F(Pictures, itIsHitInItsBoxOrWhereItShows) {
    const NodeRef image = document().addImage(layer_, pictures::add(twoColours(40, 20, kRed, kClear), "half.png"), BLRect(100, 50, 200, 100));
    ASSERT_TRUE(image.valid());
    const jitnodes::GeometryHandle geometry = document().artwork();
    const ShapeGeometry shapes(*geometry);
    EXPECT_TRUE(shapes.hitAt(120, 100, 1.0f).has_value());
    EXPECT_TRUE(shapes.hitAt(280, 100, 1.0f).has_value());
    EXPECT_FALSE(shapes.hitAt(320, 100, 1.0f).has_value());
    EXPECT_TRUE(shapes.hitAt(120, 100, 1.0f, true).has_value());
    EXPECT_FALSE(shapes.hitAt(280, 100, 1.0f, true).has_value());
}

TEST_F(Pictures, aDocumentWithoutPicturesStaysText) {
    ASSERT_TRUE(document().save(file("plain.curvy"))) << document().lastError();
    EXPECT_EQ('{', wholeFile(file("plain.curvy")).at(0));
    EXPECT_EQ(std::string::npos, wholeFile(file("plain.curvy")).find("pictures"));
}

TEST_F(Pictures, aPackageHoldsThePictureOnceAndOpens) {
    addTwoColours();
    addTwoColours(BLRect(0, 0, 40, 20));
    const std::string bytes = document().pictureOf(document().images()[0])->bytes(), key = contentHash(bytes);
    ASSERT_TRUE(document().save(file("drawing.curvy"))) << document().lastError();
    {
        std::ifstream in(fs::u8path(file("drawing.curvy")), std::ios::binary);
        ZipReader zip(in);
        EXPECT_EQ((std::vector<std::string>{"drawing.json5", "pictures/" + key + ".png"}), zip.names());
        EXPECT_EQ(bytes, zip.read("pictures/" + key + ".png").value());
    }
    const BLImage before = painted(document());
    document().newBlank("Empty", 100, 100);
    ASSERT_EQ(nullptr, pictures::find(key)) << "nothing holds it now, so what follows comes from the file";
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load(file("drawing.curvy"))) << opened.lastError();
    ASSERT_EQ(2u, opened.images().size());
    ASSERT_NE(nullptr, opened.pictureOf(opened.images()[0]));
    EXPECT_EQ("photo one.png", opened.pictureOf(opened.images()[0])->name());
    EXPECT_TRUE(before.equals(painted(opened)));
    EXPECT_FALSE(opened.isModified());
    const std::optional<CurvyFileInfo> info = readCurvyFileInfo(file("drawing.curvy"));
    ASSERT_TRUE(info.has_value());
    EXPECT_EQ(kCurvyFileVersion, info->version);
}

TEST_F(Pictures, aSecondSaveWritesOnlyWhatIsNew) {
    const auto noise = [](std::uint32_t seed) {
        BLImage image(120, 120, BL_FORMAT_PRGB32);
        BLImageData data;
        image.make_mutable(&data);
        for (int y = 0; y < 120; ++y) {
            for (int x = 0; x < 120; ++x) {
                seed = seed * 1664525u + 1013904223u;
                reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(data.pixel_data) + data.stride * y)[x] = 0xFF000000u | (seed >> 8);
            }
        }
        return encodePng(image);
    };
    const std::string first = noise(1), second = noise(2), path = file("drawing.curvy");
    document().addImage(layer_, pictures::add(first, "first.png"), BLRect(0, 0, 100, 100));
    ASSERT_TRUE(document().save(path)) << document().lastError();
    const std::string before = wholeFile(path);
    const std::size_t place = before.find(first);
    ASSERT_NE(std::string::npos, place);

    const NodeRef added = document().addImage(layer_, pictures::add(second, "second.png"), BLRect(100, 0, 100, 100));
    ASSERT_TRUE(document().save(path)) << document().lastError();
    const std::string after = wholeFile(path);
    EXPECT_EQ(place, after.find(first)) << "it stays where it is in the file";
    EXPECT_EQ(std::string::npos, after.find(first, place + 1)) << "once";
    EXPECT_GT(after.find(second), before.size() - 1) << "the new one goes behind";
    EXPECT_FALSE(fs::exists(fs::u8path(path + ".tmp")));
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load(path)) << opened.lastError();
    ASSERT_EQ(2u, opened.images().size());
    EXPECT_TRUE(painted(document()).equals(painted(opened)));

    // A save that was cut short, before the old drawing was wiped: the file is the drawing before it.
    writeFile(fs::u8path(file("torn.curvy")), before + after.substr(before.size(), after.size() - before.size() - 10));
    SketchDocument& torn = other();
    ASSERT_TRUE(torn.load(file("torn.curvy"))) << torn.lastError();
    EXPECT_EQ(1u, torn.images().size());

    // A picture that is gone from the drawing does not stay in the file.
    document().removeItems({document().itemOf(added)});
    document().undoStack().clear();
    ASSERT_TRUE(document().save(path)) << document().lastError();
    EXPECT_EQ(std::string::npos, wholeFile(path).find(second));
    EXPECT_NE(std::string::npos, wholeFile(path).find(first));

    // Saved again and again it does not grow for ever.
    for (int i = 0; i < 60; ++i) {
        document().addLayer("Layer " + std::to_string(i));
        ASSERT_TRUE(document().save(path)) << document().lastError();
    }
    EXPECT_LT(fs::file_size(fs::u8path(path)), first.size() * 3 / 2 + 8000);
    SketchDocument& last = other();
    ASSERT_TRUE(last.load(path)) << last.lastError();
    EXPECT_EQ(document().childrenOf().size(), last.childrenOf().size());
    ASSERT_EQ(1u, last.images().size());
    EXPECT_EQ(first, last.pictureOf(last.images()[0])->bytes());
}

TEST_F(Pictures, aSaveOverAnotherPackageLeavesNothingOfIt) {
    document().addImage(layer_, pictures::add(twoColours(80, 80), "theirs.png"), BLRect(0, 0, 50, 50));
    const std::string theirs = document().pictureOf(document().images()[0])->bytes();
    ASSERT_TRUE(document().save(file("other.curvy")));
    SketchDocument& mine = other();
    mine.newBlank("Mine", 100.0f, 100.0f);
    mine.addImage(mine.addLayer(), pictures::add(twoColours(40, 20), "mine.png"), BLRect(0, 0, 50, 50));
    ASSERT_TRUE(mine.save(file("other.curvy"))) << mine.lastError();
    EXPECT_EQ(std::string::npos, wholeFile(file("other.curvy")).find(theirs));
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load(file("other.curvy"))) << opened.lastError();
    EXPECT_EQ("mine.png", opened.pictureOf(opened.images()[0])->name());
}

TEST_F(Pictures, aFolderBesideTheFile) {
    addTwoColours();
    const std::string key = document().pictureOf(document().images()[0])->key();
    document().setPictureStorage(SketchDocument::PictureStorage::Folder);
    ASSERT_TRUE(document().save(file("drawing.curvy"))) << document().lastError();
    EXPECT_EQ('{', wholeFile(file("drawing.curvy")).at(0));
    EXPECT_TRUE(fs::exists(folder_ / "drawing.assets" / (key + ".png")));
    // A copy, as an autosave makes one, is whole in itself.
    ASSERT_TRUE(document().saveCopy(file("copy.curvy"))) << document().lastError();
    EXPECT_TRUE(ZipReader::recognises(wholeFile(file("copy.curvy"))));
    document().newBlank("Empty", 100, 100);
    SketchDocument& opened = other();
    for (const char* name : {"drawing.curvy", "copy.curvy"}) {
        ASSERT_TRUE(opened.load(file(name))) << opened.lastError();
        EXPECT_EQ("", opened.missingPictureOf(opened.images().at(0))) << name;
        EXPECT_EQ(SketchDocument::PictureStorage::Folder, opened.pictureStorage()) << name;
    }
}

TEST_F(Pictures, aLostFolderIsMarkedAndFoundAgain) {
    addTwoColours();
    document().setPictureStorage(SketchDocument::PictureStorage::Folder);
    ASSERT_TRUE(document().save(file("drawing.curvy")));
    document().newBlank("Empty", 100, 100);
    fs::rename(folder_ / "drawing.assets", folder_ / "away");
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load(file("drawing.curvy")));
    EXPECT_EQ("an embedded picture", opened.missingPictureOf(opened.images().at(0)));
    EXPECT_NE(kClear, pixelAt(painted(opened), 150, 100)) << "a crossed box stands for it";
    ASSERT_TRUE(opened.save(file("drawing.curvy"))) << "saving without it keeps the reference";
    fs::rename(folder_ / "away", folder_ / "drawing.assets");
    ASSERT_TRUE(opened.load(file("drawing.curvy")));
    EXPECT_EQ("", opened.missingPictureOf(opened.images().at(0)));
}

TEST_F(Pictures, aLinkedPictureIsNotCopiedIntoTheFile) {
    writeFile(folder_ / "photo.png", twoColours(40, 20));
    const PictureHandle linked = pictures::link(file("photo.png"));
    ASSERT_NE(nullptr, linked);
    const NodeRef image = document().addImage(layer_, linked, BLRect(0, 0, 40, 20));
    ASSERT_TRUE(document().save(file("drawing.curvy")));
    EXPECT_EQ('{', wholeFile(file("drawing.curvy")).at(0));
    EXPECT_EQ(1u, document().embedImages({image}));
    EXPECT_EQ("", document().pictureOf(image)->path());
    EXPECT_EQ(0u, document().embedImages({image}));
    document().undoStack().undo();
    EXPECT_EQ(file("photo.png"), document().pictureOf(image)->path());
}

TEST_F(Pictures, aLinkIsFoundWhenBothFilesMoved) {
    fs::create_directories(folder_ / "one");
    writeFile(folder_ / "one" / "photo.png", twoColours(40, 20));
    document().addImage(layer_, pictures::link((folder_ / "one" / "photo.png").u8string()), BLRect(0, 0, 40, 20));
    ASSERT_TRUE(document().save((folder_ / "one" / "drawing.curvy").u8string()));
    document().newBlank("Empty", 100, 100);
    fs::rename(folder_ / "one", folder_ / "two");
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load((folder_ / "two" / "drawing.curvy").u8string()));
    ASSERT_NE(nullptr, opened.pictureOf(opened.images().at(0)));
    EXPECT_EQ((folder_ / "two" / "photo.png").u8string(), opened.pictureOf(opened.images()[0])->path());
}

TEST_F(Pictures, aMissingLinkIsMarkedAndRelinked) {
    writeFile(folder_ / "photo.png", twoColours(40, 20));
    for (int i = 0; i < 2; ++i) {
        document().addImage(layer_, pictures::link(file("photo.png")), BLRect(0, 0, 40, 20));
    }
    ASSERT_TRUE(document().save(file("drawing.curvy")));
    document().newBlank("Empty", 100, 100);
    fs::rename(folder_ / "photo.png", folder_ / "moved.png");
    SketchDocument& opened = other();
    ASSERT_TRUE(opened.load(file("drawing.curvy")));
    const std::vector<NodeRef> images = opened.images();
    ASSERT_EQ(2u, images.size());
    EXPECT_EQ(file("photo.png"), opened.missingPictureOf(images[0]));
    EXPECT_EQ(std::vector<std::string>{file("photo.png")}, opened.missingPictures());
    EXPECT_NE(std::string::npos, opened.missingPictureHint(images[0]).find("photo.png"));
    EXPECT_EQ(2u, opened.relinkImages(file("photo.png"), pictures::link(file("moved.png"))));
    EXPECT_TRUE(opened.missingPictures().empty());
    EXPECT_EQ(1u, opened.undoStack().depth());
    opened.undoStack().undo();
    EXPECT_EQ(1u, opened.missingPictures().size());
}

TEST_F(Pictures, aFileWrittenAgainIsReadAgain) {
    writeFile(folder_ / "photo.png", twoColours(40, 20));
    const PictureHandle first = pictures::link(file("photo.png"));
    EXPECT_EQ(first, pictures::link(file("photo.png")));
    writeFile(folder_ / "photo.png", twoColours(10, 20));
    fs::last_write_time(folder_ / "photo.png", fs::last_write_time(folder_ / "photo.png") + std::chrono::seconds(5));
    EXPECT_EQ(10, pictures::link(file("photo.png"))->width());
}

TEST_F(Pictures, anotherPictureIsCentredInTheBox) {
    const NodeRef image = addTwoColours(BLRect(100, 50, 200, 100));
    document().setImagePicture({image}, pictures::add(twoColours(30, 30), "square.png"));
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(SketchDocument::copiedItemsBounds(document().copyItems({image}), x0, y0, x1, y1));
    EXPECT_NEAR(150, x0, 1e-3);
    EXPECT_NEAR(250, x1, 1e-3);
    EXPECT_NEAR(50, y0, 1e-3);
    EXPECT_NEAR(150, y1, 1e-3);
}

TEST_F(Pictures, copiedItemsCarryTheirPictures) {
    const NodeRef image = addTwoColours();
    const NodeRef circle = document().addCircle(layer_, 10, 10, 5, newui::Color(1, 0, 0, 1));
    EXPECT_EQ(std::string::npos, document().copyItems({circle}).find("pictures"));
    const std::string key = document().pictureOf(image)->key(), text = document().copyItems({image});
    document().newBlank("Empty", 100, 100);
    ASSERT_EQ(nullptr, pictures::find(key));
    SketchDocument& target = other();
    target.newBlank("Target", 400, 300);
    const std::vector<NodeRef> pasted = target.pasteItems(text, target.addLayer(), 0, 0);
    ASSERT_EQ(1u, pasted.size());
    ASSERT_NE(nullptr, target.pictureOf(pasted[0]));
    EXPECT_EQ(key, target.pictureOf(pasted[0])->key());
}

TEST_F(Pictures, movingIntoALayerKeepsThePicture) {
    const NodeRef image = addTwoColours();
    const NodeRef layer = document().addLayer();
    document().undoStack().clear();
    document().moveItemsInto({image}, layer);
    ASSERT_EQ(1u, document().images().size());
    EXPECT_NE(nullptr, document().pictureOf(document().images()[0]));
}

TEST_F(Pictures, aPlacedPictureFitsThePage) {
    const PictureHandle large = pictures::add(twoColours(800, 400), "large.png"), tiny = pictures::add(twoColours(40, 20), "tiny.png");
    const BLRect fitted = document().placedPictureBox(*large, BLPoint(200, 150)), natural = document().placedPictureBox(*tiny, BLPoint(200, 150));
    EXPECT_NEAR(360, fitted.w, 1e-6);
    EXPECT_NEAR(180, fitted.h, 1e-6);
    EXPECT_NEAR(200, fitted.x + fitted.w / 2, 1e-6);
    EXPECT_NEAR(40, natural.w, 1e-6);
}
