#include "curvy/document/appearancenode.h"
#include "curvy/document/gradient.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "rendererpair.h"
#include "testowner.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

// PN-13 (docs/gradients-plan.md): gradients of SVG and PDF files, by the colours the page shows. Every page is 100 x 100, one pixel to the point.

using curvy::Gradient;
using curvy::GradientStop;
using curvy::SketchDocument;

namespace {

    using Lines = std::vector<std::string>;
    using Color3 = std::array<double, 3>;   // 0 to 255

    const Color3 kWhite = {255.0, 255.0, 255.0};

    // From red to blue, by the share of blue, over white.
    Color3 mix(double t, double alpha = 1.0) {
        t = std::clamp(t, 0.0, 1.0);
        return {255.0 * ((1.0 - t) * alpha + 1.0 - alpha), 255.0 * (1.0 - alpha), 255.0 * (t * alpha + 1.0 - alpha)};
    }

    class GradientImport : public ::testing::Test {
    protected:
        void svg(const std::string& defs, const std::string& body, const Lines& warnings = {}) {
            curvy::SvgFormat format;
            read(format, "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"100pt\" height=\"100pt\" viewBox=\"0 0 100 100\"><defs>" +
                             defs + "</defs>" + body + "</svg>", warnings);
        }

        static std::string object(int number, const std::string& entries, const std::string& data) {
            return std::to_string(number) + " 0 obj << " + entries + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream\nendobj\n";
        }
        // The content is object 4; `objects` start at 5.
        void pdf(const std::string& content, const std::string& resources, const std::string& objects = "", const Lines& warnings = {}) {
            curvy::PdfFormat format;
            read(format, "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                         "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
                         "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << " + resources + " >> >> endobj\n" + object(4, "", content) + objects +
                             "trailer << /Root 1 0 R >>\n%%EOF\n", warnings);
        }

        void read(curvy::FileFormat& format, const std::string& text, const Lines& warnings) {
            curvy::TaskProgress progress;
            TestOwner owner;
            SketchDocument& document = *owner.make<SketchDocument>();
            const curvy::IoResult result = format.importer()->read(text, document, curvy::FormatOptions(), progress);
            ASSERT_TRUE(result.ok) << result.problem;
            EXPECT_EQ(warnings, result.warnings);
            page_ = rendererpair::bytes(rendererpair::drawn(document, curvy::RenderPixels::Bits8));
            ASSERT_EQ(100, page_.width);
            ASSERT_EQ(100, page_.height);
        }

        // The pixel (x, y) from the top left.
        void shows(int x, int y, const Color3& expected, double by = 3.0) {
            ASSERT_EQ(10000u, page_.pixels.size());
            const std::uint32_t px = page_.pixels[std::size_t(y) * 100u + std::size_t(x)];
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR(expected[std::size_t(c)], rendererpair::channel(px, 2 - c), by) << "at " << x << ", " << y << ", channel " << c;
            }
        }
        // Every seventh pixel of the page inside `box` against what `colour` says of its middle.
        void showsOver(const BLBox& box, const std::function<Color3(double, double)>& colour, double by = 3.0) {
            for (int y = int(box.y0); y < int(box.y1) && !HasFailure(); y += 7) {
                for (int x = int(box.x0); x < int(box.x1) && !HasFailure(); x += 7) {
                    shows(x, y, colour(x + 0.5, y + 0.5), by);
                }
            }
        }

        jitnodes::Image page_;
    };

    const std::string kStops = "<stop offset=\"0\" stop-color=\"red\"/><stop offset=\"1\" stop-color=\"blue\"/>";
    const std::string kRect = "<rect x=\"10\" y=\"20\" width=\"80\" height=\"40\" fill=\"url(#g)\"/>";
    const BLBox kInside(12.0, 22.0, 88.0, 58.0);

    const std::string kRedToBlue = "/Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >>";
    const std::string kAxial = "<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [20 0 80 0] " + kRedToBlue;

}

TEST_F(GradientImport, svgByTheBoxAndInUserSpace) {
    svg("<linearGradient id=\"g\">" + kStops + "</linearGradient>", kRect);
    showsOver(kInside, [](double x, double) { return mix((x - 10.0) / 80.0); });
    svg("<linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"30%\" y1=\"0\" x2=\"70\" y2=\"0\">" + kStops + "</linearGradient>", kRect);
    showsOver(kInside, [](double x, double) { return mix((x - 30.0) / 40.0); });
}

TEST_F(GradientImport, svgABoxThatIsNotSquareLeansTheBands) {
    svg("<linearGradient id=\"g\" x2=\"1\" y2=\"1\">" + kStops + "</linearGradient>", kRect);
    showsOver(kInside, [](double x, double y) { return mix(((x - 10.0) / 80.0 + (y - 20.0) / 40.0) / 2.0); });
    svg("<radialGradient id=\"g\">" + kStops + "</radialGradient>", kRect);
    showsOver(kInside, [](double x, double y) { return mix(2.0 * std::hypot((x - 50.0) / 80.0, (y - 40.0) / 40.0)); });
}

TEST_F(GradientImport, svgGradientTransformsAndSpread) {
    svg("<linearGradient id=\"g\" spreadMethod=\"reflect\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" x2=\"20\" gradientTransform=\"translate(10 0) skewX(45)\">" + kStops +
            "</linearGradient>", kRect);
    showsOver(kInside, [](double x, double y) {
        const double t = (x - 10.0 - y) / 20.0, two = t - 2.0 * std::floor(t / 2.0);
        return mix(two > 1.0 ? 2.0 - two : two);
    }, 8.0);
    svg("<radialGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" cx=\"0\" cy=\"0\" r=\"30\" gradientTransform=\"matrix(1 0.3 0.6 0.5 50 40)\">" + kStops + "</radialGradient>", kRect);
    showsOver(kInside, [](double x, double y) {
        const double px = x - 50.0, py = y - 40.0, det = 0.5 - 0.18;
        return mix(std::hypot((0.5 * px - 0.6 * py) / det, (py - 0.3 * px) / det) / 30.0);
    }, 4.0);
}

TEST_F(GradientImport, svgFocalPoint) {
    const auto focal = [](double x, double y, double cx, double cy, double r, double fx, double fy) {
        const double px = x - fx, py = y - fy, dx = cx - fx, dy = cy - fy, a = r * r - dx * dx - dy * dy, q = px * dx + py * dy;
        return (std::sqrt(q * q + a * (px * px + py * py)) - q) / a;
    };
    svg("<radialGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" cx=\"50\" cy=\"40\" r=\"30\" fx=\"38\" fy=\"48\">" + kStops + "</radialGradient>", kRect);
    showsOver(kInside, [&](double x, double y) { return mix(focal(x, y, 50.0, 40.0, 30.0, 38.0, 48.0)); }, 4.0);
    svg("<radialGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" cx=\"50\" cy=\"40\" r=\"30\" fr=\"10\">" + kStops + "</radialGradient>", kRect);
    showsOver(kInside, [](double x, double y) { return mix((std::hypot(x - 50.0, y - 40.0) - 10.0) / 20.0); });
}

TEST_F(GradientImport, svgOneRefersToAnotherForWhatItDoesNotSay) {
    svg("<linearGradient id=\"stops\">" + kStops + "</linearGradient><linearGradient id=\"b\" xlink:href=\"#stops\" gradientUnits=\"userSpaceOnUse\" x1=\"30\" x2=\"70\"/>"
        "<linearGradient id=\"g\" href=\"#b\" x2=\"50\"/>", kRect);
    showsOver(kInside, [](double x, double) { return mix((x - 30.0) / 20.0); });
    // Round in a circle: neither has stops, which paints nothing.
    svg("<linearGradient id=\"g\" href=\"#h\"/><linearGradient id=\"h\" href=\"#g\"/>", kRect);
    shows(50, 40, kWhite);
}

TEST_F(GradientImport, svgOpacities) {
    svg("<linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"red\"/><stop offset=\"100%\" style=\"stop-color:red;stop-opacity:0\"/></linearGradient>",
        "<rect x=\"10\" y=\"20\" width=\"80\" height=\"40\" fill=\"url(#g)\" fill-opacity=\"0.5\"/>");
    showsOver(kInside, [](double x, double) { return mix(0.0, 0.5 * (1.0 - (x - 10.0) / 80.0)); });
}

TEST_F(GradientImport, svgWhatHasNoLengthIsTheLastColour) {
    svg("<linearGradient id=\"g\" x1=\"0.5\" x2=\"0.5\">" + kStops + "</linearGradient>", kRect);
    shows(20, 40, mix(1.0));
    svg("<radialGradient id=\"g\" r=\"0\">" + kStops + "</radialGradient>", kRect);
    shows(20, 40, mix(1.0));
    svg("<linearGradient id=\"g\"><stop offset=\"0.3\" stop-color=\"red\"/></linearGradient>", kRect);
    shows(20, 40, mix(0.0));
}

TEST_F(GradientImport, svgStrokesAndTurnedShapes) {
    svg("<linearGradient id=\"g\">" + kStops + "</linearGradient>",
        "<g transform=\"rotate(90 50 50)\"><rect x=\"20\" y=\"20\" width=\"60\" height=\"60\" fill=\"none\" stroke=\"url(#g)\" stroke-width=\"10\"/></g>");
    for (int y = 27; y < 75; y += 7) {
        shows(20, y, mix((y + 0.5 - 20.0) / 60.0));
    }
    shows(50, 50, kWhite);
}

TEST_F(GradientImport, pdfPatternsGoByThePage) {
    pdf("q 2 0 0 2 0 0 cm /Pattern cs /P scn 5 20 40 20 re f Q", "/Pattern << /P << /PatternType 2 /Shading " + kAxial + " /Extend [true true] >> >> >>");
    showsOver(BLBox(12.0, 22.0, 88.0, 58.0), [](double x, double) { return mix((x - 20.0) / 60.0); });
    pdf("/Pattern cs /P scn 10 40 80 40 re f", "/Pattern << /P << /PatternType 2 /Matrix [0 0.5 -1 0 0 0] /Shading " + kAxial + " /Extend [true true] >> >> >>");
    showsOver(kInside, [](double, double y) { return mix((2.0 * (100.0 - y) - 20.0) / 60.0); }, 5.0);
}

TEST_F(GradientImport, pdfAPatternInAFormGoesByTheForm) {
    pdf("q 1 0 0 1 10 0 cm /F Do Q", "/XObject << /F 5 0 R >>",
        object(5, "/Subtype /Form /BBox [0 0 100 100] /Resources << /Pattern << /P << /PatternType 2 /Shading " + kAxial + " /Extend [true true] >> >> >> >>",
               "1 0 0 1 0 5 cm /Pattern cs /P scn 0 35 80 40 re f"));
    showsOver(BLBox(12.0, 22.0, 88.0, 58.0), [](double x, double) { return mix((x - 30.0) / 60.0); });
}

TEST_F(GradientImport, pdfTheShOperatorAndEndsThatDoNotGoOn) {
    pdf("q 10 40 80 40 re W n /S sh Q", "/Shading << /S " + kAxial + " >> >>");
    showsOver(BLBox(23.0, 22.0, 78.0, 58.0), [](double x, double) { return mix((x - 20.0) / 60.0); });
    shows(15, 40, kWhite);
    shows(85, 40, kWhite);
    // A pattern has its background there.
    pdf("/Pattern cs /P scn 10 40 80 40 re f", "/Pattern << /P << /PatternType 2 /Shading " + kAxial + " /Background [0 1 0] /Extend [false true] >> >> >>");
    shows(15, 40, {0.0, 255.0, 0.0});
    shows(85, 40, mix(1.0));
}

TEST_F(GradientImport, pdfStitchedSampledAndCalculatedFunctions) {
    const std::string coords = "<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Function ";
    const auto wide = [&](const std::string& function, const std::string& objects, const std::function<Color3(double, double)>& colour) {
        pdf("/S sh", "/Shading << /S " + coords + function + " >> >>", objects);
        showsOver(BLBox(1.0, 1.0, 99.0, 99.0), colour, 4.0);
    };
    wide("<< /FunctionType 3 /Domain [0 1] /Bounds [0.5] /Encode [0 1 1 0] /Functions [<< /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> "
         "<< /FunctionType 2 /Domain [0 1] /C0 [0 1 0] /C1 [0 0 0] /N 2 >>] >>", "",
         [](double x, double) { return x < 50.0 ? mix(x / 50.0) : Color3{0.0, 255.0 * (1.0 - std::pow(2.0 - x / 50.0, 2.0)), 0.0}; });
    wide("5 0 R", object(5, "/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [3] /BitsPerSample 8", std::string("\xFF\x00\x00\x00\x00\xFF\xFF\x00\x00", 9)),
         [](double x, double) { return mix(1.0 - std::fabs(x / 50.0 - 1.0)); });
    wide("5 0 R", object(5, "/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup 0.5 gt { 1 exch sub } if 2 mul % there and back\n dup 1 exch sub exch 0 exch }"),
         [](double x, double) { return mix(1.0 - std::fabs(x / 50.0 - 1.0)); });
}

TEST_F(GradientImport, pdfRadialOnes) {
    const auto radial = [&](const std::string& coords, const Lines& warnings = {}) {
        pdf("/S sh", "/Shading << /S << /ShadingType 3 /ColorSpace /DeviceRGB /Extend [true true] /Coords [" + coords + "] " + kRedToBlue + " >> >>", "", warnings);
    };
    const BLBox all(1.0, 1.0, 99.0, 99.0);
    radial("50 50 0 50 50 40");
    showsOver(all, [](double x, double y) { return mix(std::hypot(x - 50.0, y - 50.0) / 40.0); });
    radial("50 50 40 50 50 10");   // the larger circle first
    showsOver(all, [](double x, double y) { return mix((40.0 - std::hypot(x - 50.0, y - 50.0)) / 30.0); });
    radial("40 50 10 50 50 40");   // circles that touch nowhere, one in the other
    showsOver(all, [](double x, double y) {
        // The t whose circle has its rim at the place.
        double low = -1.0 / 3.0, high = 3.0;
        for (int i = 0; i < 50; ++i) {
            const double t = (low + high) / 2.0;
            (std::hypot(x - 40.0 - 10.0 * t, y - 50.0) > 10.0 + 30.0 * t ? low : high) = t;
        }
        return mix(low);
    }, 4.0);
    radial("20 50 5 80 50 10", {"1 gradient between two circles that do not hold each other, drawn nearly the same"});
}

TEST_F(GradientImport, pdfAMaskOfOneGradientMakesTheStopsClear) {
    const std::string mask = object(5, "/Subtype /Form /BBox [0 0 100 100] /Group << /S /Transparency /CS /DeviceGray >> /Resources << /Shading << /M << /ShadingType 2 "
                                       "/ColorSpace /DeviceGray /Coords [20 0 80 0] /Extend [true true] /Function << /FunctionType 2 /Domain [0 1] /C0 [1] /C1 [0] /N 1 >> >> >> >>",
                                    "q /M sh Q");
    const std::string resources = "/ExtGState << /G << /SMask << /S /Luminosity /G 5 0 R >> >> /N << /SMask /None >> >> /Pattern << /P << /PatternType 2 /Shading " + kAxial +
                                  " /Extend [true true] >> >> /Q << /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 0 100] " + kRedToBlue + " >> >> >>";
    pdf("/G gs /Pattern cs /P scn 10 60 80 30 re f 1 0 0 rg 10 25 80 30 re f /N gs 10 5 80 10 re f", resources, mask);
    showsOver(BLBox(12.0, 12.0, 88.0, 38.0), [](double x, double) {
        const double t = std::clamp((x - 20.0) / 60.0, 0.0, 1.0);
        return mix(t, 1.0 - t);
    }, 5.0);
    showsOver(BLBox(12.0, 47.0, 88.0, 73.0), [](double x, double) { return mix(0.0, 1.0 - std::clamp((x - 20.0) / 60.0, 0.0, 1.0)); });
    shows(85, 90, mix(0.0));
    pdf("/G gs /Pattern cs /Q scn 10 60 80 30 re f", resources, mask, {"1 soft mask dropped"});
}

TEST_F(GradientImport, pdfByAFunctionIsAFunctionPaintAndMeshesAreDrawnAsPictures) {
    const Lines drawn = {"1 gradient by a function or a mesh, drawn as a picture"};
    pdf("10 40 80 40 re W n /S sh", "/Shading << /S << /ShadingType 1 /ColorSpace /DeviceRGB /Matrix [100 0 0 100 0 0] /Function 5 0 R >> >>",
        object(5, "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 0 }"));
    showsOver(kInside, [](double x, double y) { return Color3{255.0 * x / 100.0, 255.0 * (100.0 - y) / 100.0, 0.0}; }, 4.0);
    shows(5, 40, kWhite);

    const std::string mesh = " /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 255 0 255 0 1 0 1 0 1]";
    const std::string red("\xFF\x00\x00", 3), blue("\x00\x00\xFF", 3);
    const auto at = [](int x, int y) { return std::string{char(x), char(y)}; };
    const auto across = [](double x, double) { return mix((x - 10.0) / 80.0); };
    const std::string flag0(1, '\0');
    // Two triangles, the second on the edge of the first.
    pdf("/S sh", "/Shading << /S 5 0 R >>",
        object(5, "/ShadingType 4 /BitsPerFlag 8" + mesh, flag0 + at(10, 40) + red + flag0 + at(10, 80) + red + flag0 + at(90, 40) + blue + "\x01" + at(90, 80) + blue), drawn);
    showsOver(kInside, across);
    pdf("/S sh", "/Shading << /S 5 0 R >>",
        object(5, "/ShadingType 5 /VerticesPerRow 2" + mesh, at(10, 40) + red + at(90, 40) + blue + at(10, 80) + red + at(90, 80) + blue), drawn);
    showsOver(kInside, across);
    // A Coons patch with straight edges: up the left side, across the top, down the right, back along the bottom.
    const auto edge = [&](int x0, int y0, int x1, int y1) {
        std::string out;
        for (int i = 0; i < 3; ++i) {
            out += at(x0 + (x1 - x0) * i / 3, y0 + (y1 - y0) * i / 3);
        }
        return out;
    };
    const std::string patch = flag0 + edge(10, 40, 10, 79) + edge(10, 79, 88, 79) + edge(88, 79, 88, 40) + edge(88, 40, 10, 40);
    pdf("/S sh", "/Shading << /S 5 0 R >>", object(5, "/ShadingType 6 /BitsPerFlag 8" + mesh, patch + red + red + blue + blue), drawn);
    showsOver(BLBox(12.0, 23.0, 86.0, 58.0), [](double x, double) { return mix((x - 10.0) / 78.0); });
    const std::string inside = at(36, 53) + at(36, 66) + at(62, 66) + at(62, 53);
    pdf("/S sh", "/Shading << /S 5 0 R >>", object(5, "/ShadingType 7 /BitsPerFlag 8" + mesh, patch + inside + red + red + blue + blue), drawn);
    showsOver(BLBox(12.0, 23.0, 86.0, 58.0), [](double x, double) { return mix((x - 10.0) / 78.0); });
}

TEST_F(GradientImport, pdfAMeshThatEndsTooSoonIsLeftOut) {
    const Lines lost = {"1 gradient of a kind curvy cannot read, left out"};
    pdf("/S sh", "/Shading << /S 5 0 R >>", object(5, "/ShadingType 4 /BitsPerFlag 8 /ColorSpace /DeviceRGB /BitsPerCoordinate 8 /BitsPerComponent 8 /Decode [0 1 0 1 0 1 0 1 0 1]", "abc"), lost);
    pdf("/S sh", "/Shading << /S << /ShadingType 7 >> >>", "", lost);
    pdf("/S sh", "/Shading << /S << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 1 1] /Function 5 0 R >> >>",
        object(5, "/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ pop pop pop }"), lost);
}

// A gradient put through a matrix has at a place what it had where the place came from.
TEST(GradientModel, throughAMatrixItLooksTheSame) {
    Gradient g;
    g.stops = {GradientStop(), GradientStop()};
    g.axis = Gradient::Axis::User;
    g.startX = 10.0;
    g.startY = 5.0;
    g.endX = 30.0;
    g.endY = 20.0;
    const auto offset = [](const Gradient& gradient, BLPoint p) {
        const BLPoint start(gradient.startX, gradient.startY), end(gradient.endX, gradient.endY);
        BLMatrix2D back = gradient.leanOf(start, end);
        EXPECT_EQ(BL_SUCCESS, back.invert());
        return gradient.offsetAt(start, end, back.map_point(p));
    };
    for (const Gradient::Kind kind : {Gradient::Kind::Linear, Gradient::Kind::Radial}) {
        for (const BLMatrix2D& m : {BLMatrix2D(1.0, 0.3, 0.6, 0.5, 50.0, 40.0), BLMatrix2D(-2.0, 0.0, 0.0, 1.0, 5.0, 0.0), BLMatrix2D(0.0, 1.0, 1.0, 0.0, 0.0, 0.0)}) {
            g.kind = kind;
            g.aspect = 0.6;
            g.skew = 0.4;
            g.focusX = kind == Gradient::Kind::Radial ? 0.3 : 0.0;
            g.focusY = kind == Gradient::Kind::Radial ? -0.5 : 0.0;
            const Gradient moved = g.through(m);
            for (const BLPoint p : {BLPoint(12.0, 9.0), BLPoint(-4.0, 20.0), BLPoint(31.0, 2.0), BLPoint(18.0, 33.0)}) {
                EXPECT_NEAR(offset(g, p), offset(moved, m.map_point(p)), 1e-6);
            }
        }
    }
}

TEST(GradientModel, theFocusIsInItsTextOnlyWhenThereIsOne) {
    Gradient g;
    g.kind = Gradient::Kind::Radial;
    g.stops = {GradientStop(), GradientStop()};
    const std::string plain = g.text();
    EXPECT_EQ(11, std::count(plain.begin(), plain.begin() + std::ptrdiff_t(plain.find('|')), ' '));
    g.focusX = 0.25;
    g.focusY = -0.5;
    const Gradient back = Gradient::fromText(g.text());
    EXPECT_EQ(g.text(), back.text());
    EXPECT_DOUBLE_EQ(-0.5, back.focusY);
    EXPECT_EQ(plain, Gradient::fromText(plain).text());
}
