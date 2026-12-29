// Pictures in SVG and PDF files, both ways (docs/images-symbols-undo-plan.md, DG-54).
#include "curvy/base/base64.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/imagenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/pdf/pdfimage.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/io/svg/svgimage.h"
#include "picturesamples.h"
#include "testowner.h"
#include "testsupport.h"

#include <jitnodes/core/matrix2d.h>
#include <jitnodes/geo/exrFile.h>

#include <newui/imagedecode.h>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace curvy;
namespace fs = std::filesystem;

namespace {

    using Lines = std::vector<std::string>;

    template <std::size_t N>
    std::string bytesOf(const unsigned char (&data)[N]) {
        return std::string(reinterpret_cast<const char*>(data), N);
    }

    BLRgba32 pixelAt(const BLImage& image, int x, int y) {
        BLImageData data;
        if (image.get_data(&data) != BL_SUCCESS || x < 0 || y < 0 || x >= data.size.w || y >= data.size.h) {
            return BLRgba32(0);
        }
        return BLRgba32(reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride)[x]);
    }

    void expectNear(BLRgba32 wanted, BLRgba32 found, int tolerance = 2) {
        EXPECT_TRUE(std::abs(int(wanted.r()) - int(found.r())) <= tolerance && std::abs(int(wanted.g()) - int(found.g())) <= tolerance &&
                    std::abs(int(wanted.b()) - int(found.b())) <= tolerance && std::abs(int(wanted.a()) - int(found.a())) <= tolerance)
            << std::hex << "wanted " << wanted.value << ", found " << found.value;
    }

    // Red, green, blue and a half see-through yellow in quarters.
    std::string quartersPng(int side = 32, std::uint32_t last = 0x80FFFF00u) {
        BLImage image(side, side, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        const double half = side / 2;
        ctx.fill_rect(BLRect(0, 0, half, half), BLRgba32(0xFFFF0000u));
        ctx.fill_rect(BLRect(half, 0, half, half), BLRgba32(0xFF00FF00u));
        ctx.fill_rect(BLRect(0, half, half, half), BLRgba32(0xFF0000FFu));
        ctx.fill_rect(BLRect(half, half, half, half), BLRgba32(last));
        ctx.end();
        return encodePng(image);
    }

    std::string stream(int number, const std::string& entries, const std::string& data) {
        return std::to_string(number) + " 0 obj << " + entries + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream\nendobj\n";
    }

    // A page of 100 x 100 points; its images are the objects from 5 on, /I5, /I6 ...
    std::string pdfOf(const std::string& content, const std::vector<std::string>& images, const std::string& resources = "") {
        std::string names, objects;
        for (std::size_t i = 0; i < images.size(); ++i) {
            const std::string number = std::to_string(5 + i);
            names += "/I" + number + " " + number + " 0 R ";
            objects += images[i];
        }
        return "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
               "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
               "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << /XObject << " +
               names + ">> " + resources + " >> >> endobj\n" + stream(4, "", content) + objects + "trailer << /Root 1 0 R >>\n%%EOF\n";
    }

    std::string imageStream(int number, int width, int height, const std::string& entries, const std::string& data) {
        return stream(number, "/Type /XObject /Subtype /Image /Width " + std::to_string(width) + " /Height " + std::to_string(height) + " " + entries, data);
    }

    class ImageFormats : public ::testing::Test {
    protected:
        void SetUp() override {
            folder_ = curvytest::tempFile((std::string("curvyImageFormats_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()).c_str());
            fs::remove_all(folder_);
            fs::create_directories(folder_);
        }
        void TearDown() override {
            std::error_code ignored;
            fs::remove_all(folder_, ignored);
        }

        SketchDocument& made() { return *owner_.make<SketchDocument>(); }

        void open(FileFormat& format, const std::string& data, const Lines& warnings = {}) {
            doc_ = &made();
            FormatOptions options;
            options.setFolder(folder_.u8string());
            TaskProgress progress;
            const IoResult result = format.importer()->read(data, *doc_, options, progress);
            ASSERT_TRUE(result.ok) << result.problem;
            EXPECT_EQ(warnings, result.warnings);
        }
        void openPdf(const std::string& data, const Lines& warnings = {}) { open(pdf_, data, warnings); }
        void openSvg(const std::string& body, const Lines& warnings = {}) {
            open(svg_, "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"100pt\" height=\"100pt\" viewBox=\"0 0 100 100\">" + body + "</svg>",
                 warnings);
        }
        // One PDF image over the whole page.
        void openImage(const std::string& image, const std::vector<std::string>& more = {}, const Lines& warnings = {}) {
            std::vector<std::string> all{image};
            all.insert(all.end(), more.begin(), more.end());
            openPdf(pdfOf("100 0 0 100 0 0 cm /I5 Do", all), warnings);
        }

        PictureHandle picture(std::size_t index = 0) {
            const std::vector<NodeRef> images = doc_->images();
            return index < images.size() ? doc_->pictureOf(images[index]) : nullptr;
        }
        BLRgba32 pixel(int x, int y) { return picture() != nullptr ? pixelAt(picture()->pixels(), x, y) : BLRgba32(0); }
        jitnodes::Node& imageNode(std::size_t index = 0) { return doc_->node(doc_->imageNodeOf(doc_->images()[index])); }

        // The page over white, two pixels to the point.
        static BLImage painted(SketchDocument& document) {
            PageCopy copy(document);
            const CookedPage page = copy.cookAt(0);
            const BLRect& sheet = page.artboard.rect;
            BLImage image(int(std::ceil(sheet.w * 2.0)), int(std::ceil(sheet.h * 2.0)), BL_FORMAT_PRGB32);
            BLContext ctx(image);
            ctx.fill_all(BLRgba32(0xFFFFFFFFu));
            if (page.geometry) {
                ArtworkPainter::paint(ctx, *page.geometry, sheet, -sheet.x * 2.0, -sheet.y * 2.0, 2.0, page.effects);
            }
            ctx.end();
            return image;
        }

        static int different(const BLImage& a, const BLImage& b, int tolerance) {
            int count = a.width() == b.width() && a.height() == b.height() ? 0 : 1000000;
            for (int y = 0; count < 1000000 && y < a.height(); ++y) {
                for (int x = 0; x < a.width(); ++x) {
                    const BLRgba32 p = pixelAt(a, x, y), q = pixelAt(b, x, y);
                    count += std::abs(int(p.r()) - int(q.r())) > tolerance || std::abs(int(p.g()) - int(q.g())) > tolerance ||
                             std::abs(int(p.b()) - int(q.b())) > tolerance ? 1 : 0;
                }
            }
            return count;
        }

        // Written and read again it looks the same, and its first picture is the same file.
        std::string roundTrip(FileFormat& format, SketchDocument& source, bool sameBytes = true) {
            std::string text;
            IoResult written;
            TaskProgress progress;
            std::thread([&]() {
                source.runLocked([&](const SketchDocument& locked) { written = format.exporter()->write(locked, FormatOptions(), text, progress); });
            }).join();
            EXPECT_TRUE(written.ok) << written.problem;
            EXPECT_EQ(Lines(), written.warnings);
            open(format, text);
            EXPECT_EQ(source.images().size(), doc_->images().size());
            // The edges fall on the numbers as written, so a pixel at one may be off.
            EXPECT_LE(different(painted(source), painted(*doc_), 6), 8) << format.info().id;
            if (sameBytes && picture() != nullptr) {
                EXPECT_EQ(source.pictureOf(source.images()[0])->bytes(), picture()->bytes()) << format.info().id;
            }
            return text;
        }

        void bothWays(SketchDocument& source, bool sameInPdf) {
            roundTrip(svg_, source);
            roundTrip(pdf_, source, sameInPdf);
        }

        NodeRef place(SketchDocument& document, const std::string& bytes, const BLRect& box) {
            document.newBlank("Source", 100.0f, 100.0f);
            layer_ = document.addLayer();
            return document.addImage(layer_, pictures::add(bytes, "a picture"), box);
        }

        std::string write(const std::string& name, const std::string& bytes) {
            const fs::path path = folder_ / fs::u8path(name);
            fs::create_directories(path.parent_path());
            std::ofstream(path, std::ios::binary) << bytes;
            return path.u8string();
        }
        static std::string wholeFile(const fs::path& path) {
            std::ifstream in(path, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            return text.str();
        }

        TestOwner owner_;
        PdfFormat pdf_;
        SvgFormat svg_;
        SketchDocument* doc_ = nullptr;
        NodeRef layer_;
        fs::path folder_;
    };

    const std::string kJpegEntries = "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode";

}

// ---- PDF, read

TEST_F(ImageFormats, aJpegInAPdfKeepsItsBytesAndItsPlace) {
    const std::string jpeg = bytesOf(samples::kJpeg);
    openPdf(pdfOf("q 60 0 0 40 10 20 cm /I5 Do Q", {imageStream(5, 32, 16, kJpegEntries, jpeg)}));
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ(jpeg, picture()->bytes());
    EXPECT_EQ("jpg", picture()->extension());
    EXPECT_EQ(32, picture()->width());
    EXPECT_FLOAT_EQ(10.0f, imageNode().getFloat("x"));
    EXPECT_FLOAT_EQ(40.0f, imageNode().getFloat("y"));
    EXPECT_FLOAT_EQ(60.0f, imageNode().getFloat("width"));
    EXPECT_FLOAT_EQ(40.0f, imageNode().getFloat("height"));
    const BLImage page = painted(*doc_);
    expectNear(BLRgba32(0xFFFF0000u), pixelAt(page, 40, 120), 8);
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(page, 120, 120), 8);
}

TEST_F(ImageFormats, aPdfShowsAJpegAsItIsStored) {
    openImage(imageStream(5, 32, 16, kJpegEntries, bytesOf(samples::kTurnedJpeg)));
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ(32, picture()->width());
    EXPECT_EQ(1, newui::jpegOrientation(picture()->bytes().data(), picture()->bytes().size()));
    EXPECT_EQ(32, picture()->pixels().width());
}

TEST_F(ImageFormats, aPictureDrawnTwiceIsOnePicture) {
    openPdf(pdfOf("q 40 0 0 40 0 0 cm /I5 Do Q q 40 0 0 40 50 50 cm /I5 Do Q", {imageStream(5, 32, 16, kJpegEntries, bytesOf(samples::kJpeg))}));
    ASSERT_EQ(2u, doc_->images().size());
    EXPECT_EQ(picture(0), picture(1));
}

TEST_F(ImageFormats, samplesOfEveryDepth) {
    const auto gray = [&](int bits, const std::string& data, int width) {
        openImage(imageStream(5, width, 1, "/ColorSpace /DeviceGray /BitsPerComponent " + std::to_string(bits), data));
    };
    gray(1, "\x40", 2);
    expectNear(BLRgba32(0xFF000000u), pixel(0, 0));
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(1, 0));
    gray(2, "\x1B", 4);
    expectNear(BLRgba32(0xFF555555u), pixel(1, 0));
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(3, 0));
    gray(4, "\x0F", 2);
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(1, 0));
    gray(8, "\x10\x80", 2);
    expectNear(BLRgba32(0xFF808080u), pixel(1, 0));
    gray(16, std::string("\x80\x00\xFF\xFF", 4), 2);
    expectNear(BLRgba32(0xFF808080u), pixel(0, 0));
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(1, 0));
    EXPECT_EQ("png", picture()->extension());
}

TEST_F(ImageFormats, samplesOfEveryColourSpace) {
    const auto one = [&](const std::string& space, const std::string& data, const std::string& more = "") {
        openImage(imageStream(5, 1, 1, "/ColorSpace " + space + " /BitsPerComponent 8 " + more, data));
    };
    one("/DeviceRGB", "\x10\x20\x30");
    expectNear(BLRgba32(0xFF102030u), pixel(0, 0));
    one("/DeviceCMYK", std::string("\xFF\x00\x00\x00", 4));
    expectNear(BLRgba32(0xFF00FFFFu), pixel(0, 0));
    one("/DeviceGray", std::string("\x00", 1), "/Decode [1 0]");
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(0, 0));
    one("[/Indexed /DeviceRGB 1 <FF0000 0000FF>]", "\x01");
    expectNear(BLRgba32(0xFF0000FFu), pixel(0, 0));
    one("[/Lab << /WhitePoint [0.95 1 1.09] >>]", std::string("\xFF\x80\x80", 3));
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(0, 0), 6);
    one("[/Separation /Gold /DeviceRGB << /FunctionType 2 /Domain [0 1] /C0 [1 1 1] /C1 [1 0.8 0] /N 1 >>]", "\xFF");
    expectNear(BLRgba32(0xFFFFCC00u), pixel(0, 0));
    one("[/DeviceN [/A /B] /DeviceRGB << /FunctionType 4 >>]", std::string("\x80\x00", 2));
    expectNear(BLRgba32(0xFF7F7F7Fu), pixel(0, 0));
}

TEST_F(ImageFormats, softMasksStencilsAndColourKeysAreTransparency) {
    // A mask finer than the picture: the picture gets its size.
    openImage(imageStream(5, 1, 1, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /SMask 6 0 R", std::string("\xFF\x00\x00", 3)),
              {imageStream(6, 2, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", std::string("\x00\x80", 2))});
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ(2, picture()->width());
    expectNear(BLRgba32(0x00000000u), pixel(0, 0));
    expectNear(BLRgba32(0x80800000u), pixel(1, 0));

    openImage(imageStream(5, 2, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8 /Mask 6 0 R", "\x7F\x7F"),
              {imageStream(6, 2, 1, "/ImageMask true", "\x40")});
    expectNear(BLRgba32(0xFF7F7F7Fu), pixel(0, 0));
    expectNear(BLRgba32(0x00000000u), pixel(1, 0));

    openImage(imageStream(5, 2, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8 /Mask [16 32]", "\x10\x80"));
    expectNear(BLRgba32(0x00000000u), pixel(0, 0));
    expectNear(BLRgba32(0xFF808080u), pixel(1, 0));

    // Blended with black beforehand: the half red is a whole one.
    openImage(imageStream(5, 1, 1, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /SMask 6 0 R", std::string("\x80\x00\x00", 3)),
              {imageStream(6, 1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8 /Matte [0 0 0]", "\x80")});
    expectNear(BLRgba32(0x80800000u), pixel(0, 0));
}

TEST_F(ImageFormats, aJpegWithASoftMaskGetsItsAlphaAndOneThatHidesNothingStaysAJpeg) {
    const std::string entries = kJpegEntries + " /SMask 6 0 R";
    openImage(imageStream(5, 32, 16, entries, bytesOf(samples::kJpeg)), {imageStream(6, 1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", "\x80")});
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ("png", picture()->extension());
    expectNear(BLRgba32(0x80800000u), pixel(2, 2), 6);
    openImage(imageStream(5, 32, 16, entries, bytesOf(samples::kJpeg)), {imageStream(6, 1, 1, "/ColorSpace /DeviceGray /BitsPerComponent 8", "\xFF")});
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ(bytesOf(samples::kJpeg), picture()->bytes());
}

#if defined(_WIN32) || defined(__APPLE__)

TEST_F(ImageFormats, theInksOfAJpegAreReadTheWayRoundTheFileSays) {
    const std::string entries = "/ColorSpace /DeviceCMYK /BitsPerComponent 8 /Filter /DCTDecode";
    openImage(imageStream(5, 16, 16, entries + " /Decode [1 0 1 0 1 0 1 0]", bytesOf(samples::kInkJpeg)));
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ(bytesOf(samples::kInkJpeg), picture()->bytes());
    EXPECT_GT(int(pixel(8, 8).b()), 180) << "cyan";
    EXPECT_LT(int(pixel(8, 8).r()), 60);
    // Without the Decode the same samples are no cyan and all the others.
    openImage(imageStream(5, 16, 16, entries, bytesOf(samples::kInkJpeg)));
    ASSERT_NE(nullptr, picture());
    EXPECT_EQ("png", picture()->extension());
    expectNear(BLRgba32(0xFF000000u), pixel(8, 8), 6);
}

TEST_F(ImageFormats, faxPagesAreRead) {
    const std::string data = bytesOf(samples::kFax), parms = " /DecodeParms << /K -1 /Columns 32 /Rows 8 ";
    const std::string entries = "/ColorSpace /DeviceGray /BitsPerComponent 1 /Filter /CCITTFaxDecode" + parms;
    openImage(imageStream(5, 32, 8, entries + ">>", data));
    expectNear(BLRgba32(0xFFFFFFFFu), pixel(4, 4));
    expectNear(BLRgba32(0xFF000000u), pixel(28, 4));
    openImage(imageStream(5, 32, 8, entries + "/BlackIs1 true >>", data));
    expectNear(BLRgba32(0xFF000000u), pixel(4, 4));
    openPdf(pdfOf("1 0 0 rg 100 0 0 100 0 0 cm /I5 Do", {imageStream(5, 32, 8, "/ImageMask true /Filter /CCITTFaxDecode" + parms + ">>", data)}));
    expectNear(BLRgba32(0x00000000u), pixel(4, 4));
    expectNear(BLRgba32(0xFFFF0000u), pixel(28, 4));
}

#endif

TEST_F(ImageFormats, aStencilIsPaintedInTheFillColourOfTheMoment) {
    openPdf(pdfOf("1 0 0 rg q 50 0 0 50 0 0 cm /I5 Do Q 0 0 1 rg q 50 0 0 50 50 0 cm /I5 Do Q", {imageStream(5, 2, 1, "/ImageMask true", "\x40")}));
    ASSERT_EQ(2u, doc_->images().size());
    expectNear(BLRgba32(0xFFFF0000u), pixelAt(picture(0)->pixels(), 0, 0));
    expectNear(BLRgba32(0x00000000u), pixelAt(picture(0)->pixels(), 1, 0));
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(picture(1)->pixels(), 0, 0));
}

TEST_F(ImageFormats, inlineImagesAreReadEvenWithAnEndMarkerAmongTheirSamples) {
    openPdf(pdfOf("q 100 0 0 100 0 0 cm BI /W 2 /H 2 /BPC 8 /CS /G ID \x20" "EI " "\nEI Q 0 0 9 9 re f BI /W 2 /H 1 /BPC 8 /CS /RGB /F /AHx ID FF00000000FF> EI", {}));
    ASSERT_EQ(2u, doc_->images().size());
    expectNear(BLRgba32(0xFF454545u), pixel(1, 0));
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(picture(1)->pixels(), 1, 0));
    openPdf(pdfOf("BI /W 2 /H 1 /BPC 8 /CS [/I /RGB 1 <00FF00FF0000>] ID \x01" + std::string(1, '\0') + "\nEI", {}));
    expectNear(BLRgba32(0xFFFF0000u), pixel(0, 0));
    expectNear(BLRgba32(0xFF00FF00u), pixel(1, 0));
}

TEST_F(ImageFormats, aBoxClipIsTheCropAndTurnedPicturesAreTurned) {
    const std::string image = imageStream(5, 32, 16, kJpegEntries, bytesOf(samples::kJpeg));
    openPdf(pdfOf("50 0 50 100 re W n 100 0 0 100 0 0 cm /I5 Do", {image}));
    ASSERT_EQ(1u, doc_->images().size());
    EXPECT_NEAR(0.5, imageNode().getFloat("cropLeft"), 1e-5);
    EXPECT_NEAR(0.0, imageNode().getFloat("cropRight"), 1e-5);
    EXPECT_FLOAT_EQ(100.0f, imageNode().getFloat("width"));
    expectNear(BLRgba32(0xFFFFFFFFu), pixelAt(painted(*doc_), 60, 100));

    // A quarter turn anticlockwise puts the left (red) at the bottom; the clip leaves the upper half, blue.
    openPdf(pdfOf("0 50 100 50 re W n 0 100 -100 0 100 0 cm /I5 Do", {image}));
    ASSERT_EQ(1u, doc_->images().size());
    const BLImage page = painted(*doc_);
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(page, 100, 40), 8);
    expectNear(BLRgba32(0xFFFFFFFFu), pixelAt(page, 100, 160));

    openPdf(pdfOf("0 0 m 100 0 l 0 100 l h W n 100 0 0 100 0 0 cm /I5 Do", {image}), {"1 shape cut by a clip path, drawn whole"});
    openPdf(pdfOf("100 0 0 100 300 0 cm /I5 Do", {image}), {"1 shape outside its page left out"});
}

TEST_F(ImageFormats, theOpacityAndBlendOfTheMomentAreTheImages) {
    openPdf(pdfOf("/G gs 100 0 0 100 0 0 cm /I5 Do", {imageStream(5, 32, 16, kJpegEntries, bytesOf(samples::kJpeg))},
                  "/ExtGState << /G << /ca 0.5 /BM /Multiply >> >>"));
    ASSERT_EQ(1u, doc_->images().size());
    EXPECT_FLOAT_EQ(0.5f, imageNode().getFloat("opacity"));
    EXPECT_GT(doc_->node(doc_->images()[0]).getFloat("blend"), 0.0f);
}

TEST_F(ImageFormats, whatCurvyCannotReadIsCounted) {
    openPdf(pdfOf("/I5 Do /I6 Do /I7 Do", {imageStream(5, 4, 4, "/ColorSpace /DeviceRGB /Filter /JPXDecode", "xx"),
                                           imageStream(6, 4, 4, "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode", "no jpeg"),
                                           imageStream(7, 100000, 100000, "/ColorSpace /DeviceRGB /BitsPerComponent 8", "x")}),
            {"3 images left out"});
    EXPECT_TRUE(doc_->images().empty());
}

TEST_F(ImageFormats, manyImagesAreReadAndACancelLeavesTheDocument) {
    std::vector<std::string> images;
    std::string content;
    for (int i = 0; i < 40; ++i) {
        images.push_back(imageStream(5 + i, 64, 64, "/ColorSpace /DeviceGray /BitsPerComponent 8", std::string(64 * 64, char(i * 5))));
        content += "q 10 0 0 10 " + std::to_string(i % 10 * 10) + " " + std::to_string(i / 10 * 10) + " cm /I" + std::to_string(5 + i) + " Do Q ";
    }
    const std::string pdf = pdfOf(content, images);
    std::thread([&]() { openPdf(pdf); }).join();
    ASSERT_EQ(40u, doc_->images().size());
    for (int i = 0; i < 40; ++i) {
        expectNear(BLRgba32(0xFF000000u | std::uint32_t(i * 5) * 0x010101u), pixelAt(picture(std::size_t(i))->pixels(), 3, 3));
    }
    SketchDocument& document = made();
    document.addLayer();
    const jitnodes::GraphSnapshot before = document.snapshotGraph();
    TaskProgress progress;
    progress.cancel();
    pdf::File file;
    TaskProgress loading;
    ASSERT_TRUE(file.load(pdf, loading));
    const pdf::Object nothing;
    std::map<int, pdf::ImageSource> sources;
    for (int i = 0; i < 40; ++i) {
        sources[5 + i] = pdf::ImageSource{&file.objects().at(5 + i), &nothing};
    }
    EXPECT_THROW(pdf::readImages(file, sources, progress, 0.0f, 1.0f), TaskCancelled);
    EXPECT_THROW(pdf_.read(pdf, document, FormatOptions(), progress), TaskCancelled);
    EXPECT_TRUE(jitnodes::sameGraph(before, document.snapshotGraph()));
}

// ---- SVG, read

TEST_F(ImageFormats, svgPicturesInTheFileAndBesideIt) {
    const std::string png = quartersPng(), base64 = encodeBase64(png);
    write("my pictures/one two.png", png);
    openSvg("<image id=\"in\" x=\"10\" y=\"20\" width=\"30\" height=\"30\" href=\"data:image/png;base64," + base64.substr(0, 20) + "\n  " + base64.substr(20) + "\"/>"
            "<image id=\"beside\" width=\"10\" height=\"10\" xlink:href=\"my%20pictures/one two.png\"/>");
    ASSERT_EQ(2u, doc_->images().size());
    EXPECT_EQ(png, picture(0)->bytes());
    EXPECT_TRUE(picture(0)->path().empty());
    EXPECT_FLOAT_EQ(10.0f, imageNode().getFloat("x"));
    EXPECT_FLOAT_EQ(30.0f, imageNode().getFloat("width"));
    EXPECT_EQ("in", doc_->node(doc_->images()[0]).name());
    EXPECT_TRUE(fs::equivalent(fs::u8path(picture(1)->path()), folder_ / "my pictures" / "one two.png"));
}

TEST_F(ImageFormats, aLinkedPictureThatIsMissingIsMarkedAndKeepsItsLink) {
    openSvg("<image width=\"40\" height=\"20\" href=\"gone.png\"/>", {"1 linked image whose file is missing shown as a crossed box"});
    ASSERT_EQ(1u, doc_->images().size());
    EXPECT_EQ(nullptr, picture());
    EXPECT_EQ(folder_ / "gone.png", fs::u8path(imageNode().getString("file")));
    EXPECT_NE(BLRgba32(0xFFFFFFFFu).value, pixelAt(painted(*doc_), 40, 10).value);
}

TEST_F(ImageFormats, picturesElsewhereAreNotFetched) {
    openSvg("<image width=\"9\" height=\"9\" href=\"https://example.com/a.png\"/><image width=\"9\" height=\"9\" href=\"//server/share/a.png\"/>"
            "<image width=\"9\" height=\"9\" href=\"file://server/share/a.png\"/><image width=\"9\" height=\"9\" href=\"\\\\server\\share\\a.png\"/>"
            "<image width=\"9\" height=\"9\" href=\"%5C%5Cserver/share/a.png\"/><image width=\"9\" height=\"9\" href=\"notes.txt\"/>"
            "<image width=\"9\" height=\"9\" href=\"data:image/png;base64,AAAA\"/><image width=\"9\" height=\"9\"/>",
            {"8 images on the web or of a kind curvy cannot read skipped"});
    EXPECT_TRUE(doc_->images().empty());
}

TEST_F(ImageFormats, preserveAspectRatioFitsCropsOrStretches) {
    const std::string start = "<image x=\"10\" y=\"10\" width=\"80\" height=\"40\" href=\"data:image/png;base64," + encodeBase64(quartersPng()) + "\"";
    openSvg(start + "/>");
    EXPECT_FLOAT_EQ(30.0f, imageNode().getFloat("x"));
    EXPECT_FLOAT_EQ(40.0f, imageNode().getFloat("width"));
    openSvg(start + " preserveAspectRatio=\"none\"/>");
    EXPECT_FLOAT_EQ(80.0f, imageNode().getFloat("width"));
    EXPECT_FLOAT_EQ(40.0f, imageNode().getFloat("height"));
    openSvg(start + " preserveAspectRatio=\"xMidYMin slice\"/>");
    EXPECT_FLOAT_EQ(80.0f, imageNode().getFloat("height"));
    EXPECT_NEAR(0.5, imageNode().getFloat("cropBottom"), 1e-6);
    EXPECT_NEAR(0.0, imageNode().getFloat("cropTop"), 1e-6);
}

TEST_F(ImageFormats, aRectangleClipIsTheCropAndSizesCanBeLeftOut) {
    const std::string href = " href=\"data:image/png;base64," + encodeBase64(quartersPng()) + "\"/>";
    openSvg("<clipPath id=\"c\"><rect x=\"8\" y=\"0\" width=\"100\" height=\"16\"/></clipPath><image clip-path=\"url(#c)\" image-rendering=\"pixelated\"" + href);
    EXPECT_FLOAT_EQ(32.0f, imageNode().getFloat("width"));
    EXPECT_NEAR(0.25, imageNode().getFloat("cropLeft"), 1e-6);
    EXPECT_NEAR(0.5, imageNode().getFloat("cropBottom"), 1e-6);
    EXPECT_FLOAT_EQ(0.0f, imageNode().getFloat("smoothing"));
    openSvg("<clipPath id=\"c\"><circle r=\"9\"/></clipPath><image width=\"64\" clip-path=\"url(#c)\"" + href, {"1 clip path dropped"});
    EXPECT_FLOAT_EQ(64.0f, imageNode().getFloat("height"));
}

// ---- written and read again

TEST_F(ImageFormats, aPictureComesBackFromBothFormats) {
    SketchDocument& source = made();
    place(source, quartersPng(), BLRect(10, 20, 64, 48));
    bothWays(source, false);
    SketchDocument& photo = made();
    place(photo, bytesOf(samples::kJpeg), BLRect(10, 20, 64, 32));
    bothWays(photo, true);
    SketchDocument& gray = made();
    place(gray, bytesOf(samples::kGrayJpeg), BLRect(10, 20, 64, 32));
    bothWays(gray, true);
}

TEST_F(ImageFormats, cropsTurnsOpacityAndCoarsePixelsComeBack) {
    SketchDocument& source = made();
    const NodeRef object = place(source, quartersPng(), BLRect(20, 20, 60, 60));
    jitnodes::Node& image = source.node(source.imageNodeOf(object));
    image.setFloat("cropLeft", 0.25f);
    image.setFloat("cropBottom", 0.25f);
    image.setFloat("opacity", 0.5f);
    bothWays(source, false);
    source.transformItems({object}, jitnodes::Matrix2D::translation(-50, -50).then(jitnodes::Matrix2D::rotation(0.5)).then(jitnodes::Matrix2D::translation(50, 50)), "Turn");
    roundTrip(svg_, source);
    SketchDocument& coarse = made();
    const NodeRef pixels = place(coarse, quartersPng(4, 0xFFFFFF00u), BLRect(10, 10, 80, 80));
    coarse.node(coarse.imageNodeOf(pixels)).setFloat("smoothing", 0.0f);
    bothWays(coarse, false);
    EXPECT_FLOAT_EQ(0.0f, imageNode().getFloat("smoothing"));
}

TEST_F(ImageFormats, aTurnedPictureIsWrittenTurnedToAPdf) {
    SketchDocument& source = made();
    const NodeRef object = place(source, quartersPng(32, 0xFFFFFF00u), BLRect(20, 20, 60, 60));
    source.transformItems({object}, jitnodes::Matrix2D::translation(-50, -50).then(jitnodes::Matrix2D::rotation(0.5)).then(jitnodes::Matrix2D::translation(50, 50)), "Turn");
    roundTrip(pdf_, source, false);
}

TEST_F(ImageFormats, aPhotoStoredOnItsSideIsUprightInBoth) {
    SketchDocument& source = made();
    place(source, bytesOf(samples::kTurnedJpeg), BLRect(10, 10, 40, 80));
    const BLImage page = painted(source);
    expectNear(BLRgba32(0xFFFF0000u), pixelAt(page, 60, 40), 8);
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(page, 60, 160), 8);
    bothWays(source, false);
}

TEST_F(ImageFormats, everyOrientationIsPlacedUprightInAPdf) {
    std::string jpeg = bytesOf(samples::kTurnedJpeg);
    const std::size_t exif = jpeg.find("Exif");
    const std::size_t tag = jpeg.find(std::string("\x01\x12\x00\x03", 4), exif);
    ASSERT_NE(std::string::npos, tag);
    for (int orientation = 1; orientation <= 8; ++orientation) {
        jpeg[tag + 9] = char(orientation);
        ASSERT_EQ(orientation, newui::jpegOrientation(jpeg.data(), jpeg.size()));
        SketchDocument& source = made();
        place(source, jpeg, orientation > 4 ? BLRect(10, 10, 40, 80) : BLRect(10, 10, 80, 40));
        roundTrip(pdf_, source, false);
    }
}

TEST_F(ImageFormats, aFillAndAStrokeStayUnderAndOverThePicture) {
    SketchDocument& source = made();
    const NodeRef object = place(source, quartersPng(), BLRect(20, 20, 60, 60));
    jitnodes::Network& chain = source.networkOf(source.scopeOfSubnet(object));
    SketchDocument::PathLook look;
    look.hasFill = look.hasStroke = true;
    look.fill = newui::Color(0.0f, 0.5f, 0.5f, 1.0f);
    look.stroke = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
    look.strokeWidth = 4.0f;
    chain.setDisplayNode(SketchDocument::appendLook(chain, source.imageNodeOf(object).id, look));
    roundTrip(svg_, source);
    const std::string pdf = roundTrip(pdf_, source, false);
    EXPECT_NE(std::string::npos, pdf.find("/SMask"));
}

TEST_F(ImageFormats, aPictureIsWrittenToAPdfOnce) {
    SketchDocument& source = made();
    place(source, bytesOf(samples::kJpeg), BLRect(0, 0, 32, 16));
    source.addImage(layer_, pictures::add(bytesOf(samples::kJpeg), "again"), BLRect(40, 40, 32, 16));
    const std::string pdf = roundTrip(pdf_, source);
    const std::size_t first = pdf.find("/DCTDecode");
    ASSERT_NE(std::string::npos, first);
    EXPECT_EQ(std::string::npos, pdf.find("/DCTDecode", first + 1));
    EXPECT_NE(std::string::npos, pdf.find(bytesOf(samples::kJpeg)));
}

TEST_F(ImageFormats, missingPicturesAreReported) {
    SketchDocument& source = made();
    const NodeRef object = place(source, quartersPng(), BLRect(0, 0, 32, 16));
    source.node(source.imageNodeOf(object)).setString("file", (folder_ / "gone.png").u8string());
    for (FileFormat* format : {static_cast<FileFormat*>(&svg_), static_cast<FileFormat*>(&pdf_)}) {
        std::string text;
        TaskProgress progress;
        const IoResult written = format->exporter()->write(source, FormatOptions(), text, progress);
        ASSERT_TRUE(written.ok);
        EXPECT_EQ((Lines{"1 image whose picture is missing left out"}), written.warnings) << format->info().id;
    }
}

TEST_F(ImageFormats, linkedPicturesStayLinksWhenAsked) {
    const std::string file = write("art/a b.png", quartersPng());
    SketchDocument& source = made();
    place(source, quartersPng(8), BLRect(0, 0, 32, 32));
    source.addImage(layer_, pictures::link(file), BLRect(40, 40, 32, 32));
    FormatRegistry registry;
    addStandardFormats(registry);
    TaskProgress progress;
    const fs::path to = folder_ / "out.svg";
    FormatOptions options;
    options.set("images", std::string("link"));
    ASSERT_TRUE(registry.exportFile(source, to.u8string(), options, progress).ok);
    const std::string linked = wholeFile(to);
    EXPECT_NE(std::string::npos, linked.find("xlink:href=\"art/a%20b.png\"")) << linked;
    EXPECT_NE(std::string::npos, linked.find("data:image/png")) << "the embedded one is in the file";
    SketchDocument& back = made();
    ASSERT_TRUE(registry.importFile(to.u8string(), back, FormatOptions(), progress).ok);
    ASSERT_EQ(2u, back.images().size());
    EXPECT_TRUE(fs::equivalent(fs::u8path(back.pictureOf(back.images()[1])->path()), fs::u8path(file)));

    ASSERT_TRUE(registry.exportFile(source, to.u8string(), FormatOptions(), progress).ok);
    EXPECT_EQ(std::string::npos, wholeFile(to).find("a%20b"));
}

TEST_F(ImageFormats, linksAndFiles) {
    const std::string folder = folder_.u8string();
    const std::string file = (folder_ / fs::u8path("b\xC3\xA9 #1.png")).lexically_normal().u8string();
    EXPECT_EQ("b%C3%A9%20%231.png", svg::linkTo(file, folder));
    EXPECT_EQ(fs::u8path(file), fs::u8path(svg::linkedFile(svg::linkTo(file, folder), folder).value_or("")));
    EXPECT_EQ(fs::u8path(file), fs::u8path(svg::linkedFile(svg::linkTo(file, ""), "").value_or("")));
    EXPECT_FALSE(svg::linkedFile("a.png", "").has_value());
    EXPECT_EQ("a b", svg::dataOf("data:,a%20b").value_or(""));
    EXPECT_FALSE(svg::dataOf("a.png").has_value());
}

// ---- rendered, and from the trace layer

TEST_F(ImageFormats, imagesAreInRendersAsPngAndExr) {
    SketchDocument& source = made();
    place(source, quartersPng(32, 0xFFFFFF00u), BLRect(0, 0, 100, 100));
    for (const char* name : {"shot.png", "shot.exr"}) {
        const fs::path path = folder_ / name;
        const NodeRef output = source.ensureOutputNode(path.u8string());
        source.node(output).setString("path", path.u8string());
        source.node(output).setFloat("start", 0.0f);
        source.node(output).setFloat("end", 0.0f);
        ASSERT_EQ(1u, RenderJob(source, output.id).run(nullptr).size());
        ASSERT_TRUE(fs::exists(path)) << name;
    }
    BLImage png;
    ASSERT_EQ(BL_SUCCESS, png.read_from_file((folder_ / "shot.png").u8string().c_str()));
    expectNear(BLRgba32(0xFFFF0000u), pixelAt(png, png.width() / 4, png.height() / 4));
    expectNear(BLRgba32(0xFF0000FFu), pixelAt(png, png.width() / 4, png.height() * 3 / 4));
    const jitnodes::FloatImage exr = jitnodes::ExrImage::read((folder_ / "shot.exr").u8string()).toFloatImage();
    EXPECT_EQ(png.width(), exr.width);
}

TEST_F(ImageFormats, aTraceImageBecomesAnImageInItsPlaceInOneStep) {
    SketchDocument& source = made();
    source.newBlank("Trace", 100.0f, 100.0f);
    const NodeRef layer = source.addLayer();
    source.node(layer).setFloat("tx", 15.0f);
    source.node(layer).setFloat("rot", 0.3f);
    const std::string file = write("photo.png", quartersPng(40, 0xFFFFFF00u));
    const std::size_t index = source.addTraceImage(file);
    TraceImage image = source.trace().images()[index];
    image.x = 30.0;
    image.y = 20.0;
    source.setTraceImage(index, image);
    source.undoStack().clear();

    const NodeRef object = source.imageFromTrace(index, layer);
    EXPECT_TRUE(source.trace().images().empty());
    ASSERT_NE(nullptr, source.pictureOf(object));
    EXPECT_TRUE(source.pictureOf(object)->path().empty()) << "embedded";
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(source.itemsBox({object}, x0, y0, x1, y1));
    EXPECT_NEAR(30, x0, 0.01);
    EXPECT_NEAR(20, y0, 0.01);
    EXPECT_NEAR(70, x1, 0.01);
    EXPECT_NEAR(60, y1, 0.01);
    EXPECT_EQ(1u, source.undoStack().undoCount());
    source.undoStack().undo();
    EXPECT_TRUE(source.images().empty());
    EXPECT_EQ(1u, source.trace().images().size());

    fs::remove(fs::u8path(file));
    EXPECT_THROW(source.imageFromTrace(0, layer), std::runtime_error);
    EXPECT_THROW(source.imageFromTrace(3, layer), std::runtime_error);
    write("photo.png", quartersPng());
    source.setTraceLocked(true);
    EXPECT_THROW(source.imageFromTrace(0, layer), std::runtime_error);
    EXPECT_TRUE(source.images().empty());
    EXPECT_EQ(0u, source.undoStack().undoCount());
}
