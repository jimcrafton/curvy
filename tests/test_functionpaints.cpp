#include "curvy/document/appearancenode.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/functionpaint.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/swatchpalettes.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfcalculator.h"
#include "curvy/io/pdf/pdfcolor.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/pdf/pdfobjects.h"
#include "curvy/io/pdf/pdfwrangle.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/nodepanel.h"
#include "pythonconsole.h"
#include "rendererpair.h"
#include "testowner.h"
#include "testsupport.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// PN-15 (docs/gradients-plan.md): paints by a wrangle program, and PDF's functions as such programs and back.

using curvy::AppearanceNode;
using curvy::FunctionPaint;
using curvy::Gradient;
using curvy::NodeRef;
using curvy::RenderPixels;
using curvy::SketchDocument;
using LookKind = curvy::SketchDocument::LookKind;
using Color3 = std::array<int, 3>;

namespace {

    const char* const kPlain = "Cd.x = x; Cd.y = y; Cd.z = a;";
    // Too much for a PDF function: a ramp looked up again and again.
    std::string tooLong() {
        std::string program = "| f = ramp(\"0 0, 1 1\") |\nv = x;\n";
        for (int i = 0; i < 60; ++i) {
            program += "v = f(v * 0.9 + y * 0.1);\n";
        }
        return program + "Cd.x = v; Cd.y = 0; Cd.z = 0;";
    }

    Gradient functionOf(const std::string& program, std::array<double, 4> numbers = {}) {
        Gradient g;
        g.kind = Gradient::Kind::Function;
        g.function = program;
        g.numbers = numbers;
        return g;
    }

    // What the program leaves at a place: red, green, blue, alpha.
    std::array<double, 4> ran(const Gradient& gradient, double x, double y) {
        FunctionPaint::Sampler sampler(FunctionPaint::of(gradient.function), gradient, 1);
        sampler.x()[0] = float(x);
        sampler.y()[0] = float(y);
        sampler.run(1);
        return {sampler.channel(0)[0], sampler.channel(1)[0], sampler.channel(2)[0], sampler.channel(3)[0]};
    }

    std::string object(int number, const std::string& entries, const std::string& data = "") {
        return std::to_string(number) + " 0 obj << " + entries + (data.empty() ? " >> endobj\n" : " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data + "\nendstream\nendobj\n");
    }

    // A page of 100 x 100 points; the content is object 4, `objects` start at 5.
    std::string pdfOf(const std::string& content, const std::string& resources, const std::string& objects) {
        return "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
               "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
               "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << " +
               resources + " >> >> endobj\n" + object(4, "", content) + objects + "trailer << /Root 1 0 R >>\n%%EOF\n";
    }

    curvy::pdf::Object reference(int number) {
        curvy::pdf::Object out;
        out.type = curvy::pdf::Object::Ref;
        out.n = number;
        return out;
    }

    // ColorReader runs PDF's functions as they are written: what the translations are held against.
    class Oracle {
    public:
        explicit Oracle(const std::string& objects) {
            curvy::TaskProgress progress;
            EXPECT_TRUE(file_.load(pdfOf("", "", objects), progress));
        }
        std::vector<double> at(int number, const std::vector<double>& in) {
            std::vector<double> out;
            EXPECT_TRUE(colors_.evaluate(reference(number), in, out));
            return out;
        }
        // The function of x and y (or of x alone) in wrangle code; empty when it cannot be said.
        std::string wrangle(int number, std::size_t inputs) {
            curvy::pdf::WrangleBuilder builder(file_, colors_);
            try {
                std::vector<int> in = {builder.x()};
                if (inputs == 2) {
                    in.push_back(builder.y());
                }
                const std::vector<int> out = builder.call(reference(number), in);
                return builder.program({out.at(0), out.at(1 % out.size()), out.at(2 % out.size())}, builder.number(1.0));
            } catch (const std::runtime_error&) {
                return "";
            }
        }

    private:
        curvy::pdf::File file_;
        curvy::pdf::ColorReader colors_{file_};
    };

    class FunctionPaints : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Functions", 200.0f, 120.0f);
            layer_ = document_.addLayer();
            shape_ = rect(20.0f, 20.0f, 100.0f, 60.0f);
        }
        NodeRef rect(float x, float y, float w, float h) {
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.25f, 0.5f, 0.75f, 1.0f);
            return document_.addShape(layer_, "rect", {{"x", x}, {"y", y}, {"width", w}, {"height", h}}, look);
        }
        NodeRef fill() { return document_.lookNodeOf(shape_, LookKind::Fill); }
        const AppearanceNode& look() { return dynamic_cast<const AppearanceNode&>(document_.node(fill())); }
        void paint(const Gradient& gradient) { document_.setShapeGradient(shape_, LookKind::Fill, gradient); }
        jitnodes::Image drawn(RenderPixels pixels = RenderPixels::Bits8) { return rendererpair::bytes(rendererpair::drawn(document_, pixels)); }
        static Color3 at(const jitnodes::Image& image, int x, int y) {
            const std::uint32_t px = image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)];
            return {rendererpair::channel(px, 2), rendererpair::channel(px, 1), rendererpair::channel(px, 0)};
        }
        static void colourNear(const Color3& expected, const Color3& actual, int by, const std::string& what) {
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR(expected[c], actual[c], by) << what << ", channel " << c;
            }
        }
        std::string written(curvy::FileFormat& format, std::vector<std::string>* warnings = nullptr) {
            curvy::TaskProgress progress;
            std::string text;
            const curvy::IoResult result = format.exporter()->write(document_, curvy::FormatOptions(), text, progress);
            EXPECT_TRUE(result.ok) << result.problem;
            if (warnings != nullptr) {
                *warnings = result.warnings;
            }
            return text;
        }
        void keep(const std::string& name, const std::string& text) {
            if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
                std::ofstream(std::filesystem::u8path(folder) / name, std::ios::binary) << text;
            }
        }
        // The page after going out to PDF and in again, against itself.
        rendererpair::Difference throughPdf(const std::string& text) {
            TestOwner owner;
            SketchDocument& back = *owner.make<SketchDocument>();
            curvy::TaskProgress progress;
            curvy::PdfFormat format;
            const curvy::IoResult result = format.importer()->read(text, back, curvy::FormatOptions(), progress);
            EXPECT_TRUE(result.ok) << result.problem;
            EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
            return rendererpair::compare(drawn(), rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8)));
        }
        void sameInBoth(const std::string& what) {
            const rendererpair::Difference d = rendererpair::difference(document_);
            EXPECT_EQ(0u, d.inside) << what << ": the worst is " << d.worst << " levels off";
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_, shape_;
    };

}

TEST_F(FunctionPaints, aPaintIsTextAndBack) {
    Gradient g = functionOf("# a | and \"quotes\"\nCd.x = x;\nCd.y = mass;", {0.5, -2.0, 0.0, 1e6});
    g.time = 1.25;
    g.inputs = {{"Cd.x", 0.25f}, {"mass", 3.0f}};
    g.stops.resize(2);
    const Gradient back = Gradient::fromText(g.text());
    EXPECT_EQ(Gradient::Kind::Function, back.kind);
    EXPECT_EQ(g.function, back.function);
    EXPECT_EQ(g.numbers, back.numbers);
    EXPECT_EQ(g.time, back.time);
    EXPECT_EQ(g.inputs, back.inputs);
    EXPECT_EQ(g.text(), back.text());
}

TEST_F(FunctionPaints, aProgramColoursEachPlaceOfTheBox) {
    paint(functionOf(kPlain, {0.2, 0.0, 0.0, 0.0}));
    EXPECT_EQ(1u, document_.undoStack().depth() > 0 ? 1u : 0u);
    for (const RenderPixels pixels : {RenderPixels::Bits8, RenderPixels::Float}) {
        const jitnodes::Image image = drawn(pixels);
        colourNear({64, 64, 51}, at(image, 45, 35), 2, "a quarter in");
        colourNear({230, 204, 51}, at(image, 110, 68), 3, "near the end");
        colourNear({255, 255, 255}, at(image, 10, 10), 0, "outside");
    }
    sameInBoth("the box");
}

TEST_F(FunctionPaints, itStartsAsThePlainColourAndReadsNumbersTimeAndAttributes) {
    paint(functionOf("Cd.x = Cd.x + a; alpha = 1 - b;", {0.5, 0.0, 0.0, 0.0}));
    colourNear({191, 128, 191}, at(drawn(), 70, 50), 1, "the fill's colour and a");
    EXPECT_FALSE(look().dependsOnPlayhead());
    document_.setGraphParam(fill(), "functionB", 1.0f);
    colourNear({255, 255, 255}, at(drawn(), 70, 50), 0, "clear");
    paint(functionOf("Cd.x = time; Cd.y = nothing; Cd.z = 0;"));
    EXPECT_TRUE(look().dependsOnPlayhead());
    document_.setTime(0.5);
    colourNear({128, 0, 0}, at(drawn(), 70, 50), 1, "half a second, and an attribute the shape has not");
    document_.setTime(0.0);

    // An attribute a wrangle before the fill writes.
    const jitnodes::NodeId source = document_.networkOf(fill().scope).inputOf(fill().id, 0);
    const NodeRef wrangle = document_.addGraphNode("wrangle", "", fill().scope);
    document_.setGraphString(wrangle, "code", "mass = 0.75;");
    document_.setGraphString(wrangle, "class", "primitive");
    document_.networkOf(fill().scope).connect(source, wrangle.id, 0);
    document_.networkOf(fill().scope).connect(wrangle.id, fill().id, 0);
    paint(functionOf("Cd.x = mass; Cd.y = 0; Cd.z = 0;"));
    colourNear({191, 0, 0}, at(drawn(), 70, 50), 1, "the shape's own attribute");
}

TEST_F(FunctionPaints, theObjectsSpaceStrokesAndTurnedShapes) {
    Gradient g = functionOf("Cd.x = x / 200; Cd.y = y / 120; Cd.z = 0;");
    g.axis = Gradient::Axis::User;
    paint(g);
    colourNear({89, 106, 0}, at(drawn(), 70, 50), 2, "the units of the object");
    SketchDocument::PathLook line;
    line.hasFill = false;
    line.hasStroke = true;
    line.stroke = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
    line.strokeWidth = 14.0f;
    const NodeRef ring = document_.addShape(layer_, "rect", {{"x", 140.0f}, {"y", 30.0f}, {"width", 40.0f}, {"height", 40.0f}}, line);
    document_.setShapeGradient(ring, LookKind::Stroke, functionOf("Cd.x = x < 0 ? 1 : 0; Cd.y = x > 1 ? 1 : 0; Cd.z = 0;"));
    colourNear({255, 0, 0}, at(drawn(), 136, 50), 1, "outside the box on the left");
    colourNear({0, 255, 0}, at(drawn(), 183, 50), 1, "outside the box on the right");
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 30.0f}, {"py", -10.0f}, {"rot", 25.0f}, {"sx", 0.8f}});
    sameInBoth("a turned shape and a stroke");
}

TEST_F(FunctionPaints, aProgramThatCannotRunPaintsThePlainColour) {
    paint(functionOf("Cd.x = ;"));
    colourNear({64, 128, 191}, at(drawn(), 70, 50), 1, "plain");
    const FunctionPaint broken("Cd.x = x;\nCd.y = (x;");
    ASSERT_TRUE(broken.problem());
    EXPECT_EQ(2, int(broken.problem()->line));
    EXPECT_EQ(0u, curvy::pdf::Calculator::noteOf("Cd.x = ;").find("Paints with the plain colour: line 1")) << curvy::pdf::Calculator::noteOf("Cd.x = ;");
}

TEST_F(FunctionPaints, valuesThatAreNoNumbersAreDrawn) {
    paint(functionOf("Cd.x = log(x - 2); Cd.y = 1 / (x - x); Cd.z = sqrt(0 - 1); alpha = 5;"));
    const Color3 color = at(drawn(), 70, 50);
    EXPECT_EQ(0, color[0]);
    sameInBoth("no numbers");
}

TEST_F(FunctionPaints, aSmallPartOfALargeShapeIsDrawnAsSharp) {
    shape_ = rect(-20000.0f, -20000.0f, 40200.0f, 40120.0f);
    // Stripes 2 units wide.
    Gradient g = functionOf("Cd.x = x % 4 < 2 ? 1 : 0; Cd.y = 0; Cd.z = 0;");
    g.axis = Gradient::Axis::User;
    paint(g);
    const jitnodes::Image image = drawn();
    for (int x = 20; x < 180; x += 4) {
        colourNear({255, 0, 0}, at(image, x, 60), 2, "a stripe at " + std::to_string(x));
        colourNear({0, 0, 0}, at(image, x + 2, 60), 2, "between, at " + std::to_string(x + 2));
    }
}

TEST_F(FunctionPaints, savedUndoneAndASwatch) {
    const Gradient g = functionOf(kPlain, {0.1, 0.2, 0.3, 0.4});
    paint(g);
    const std::filesystem::path file = curvytest::tempFile("curvyFunctionPaint.curvy");
    ASSERT_TRUE(document_.save(file.u8string()));
    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    ASSERT_TRUE(back.load(file.u8string()));
    EXPECT_EQ(0u, rendererpair::compare(drawn(), rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8))).inside);
    std::filesystem::remove(file);
    document_.undoStack().undo();
    EXPECT_FALSE(look().hasFunction());
    document_.undoStack().redo();
    EXPECT_EQ(kPlain, look().gradientAt(0.0).function);
    const curvy::Swatch swatch = curvy::Swatch::ofGradient(g);
    const Gradient applied = swatch.appliedTo(std::nullopt);
    EXPECT_EQ(Gradient::Kind::Function, applied.kind);
    EXPECT_EQ(g.function, applied.function);
    EXPECT_EQ(g.numbers, applied.numbers);
}

TEST_F(FunctionPaints, aMillionPixelsAreQuick) {
    const Gradient g = functionOf("v = sin(x * 20 + sin(y * 14)) * cos(y * 9); Cd.x = v; Cd.y = v * v; Cd.z = 1 - v;");
    double best = 1e9;
    for (int i = 0; i < 3; ++i) {
        Gradient own = g;
        own.numbers[3] = i;   // not one that is kept
        const auto start = std::chrono::steady_clock::now();
        own.drawnPicture(BLBox(0, 0, 1000, 1000), 0.0, 1.0, false, 0.0f, BL_FORMAT_PRGB32);
        best = (std::min)(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    RecordProperty("milliseconds", int(best));
    std::printf("[ time     ] 1000 x 1000 pixels: %.0f ms\n", best);
    EXPECT_LT(best, 1500.0);
}

// Both ways against the interpreter.

TEST_F(FunctionPaints, programsAsCalculatorFunctionsGiveTheSame) {
    const char* const programs[] = {
        kPlain,
        "Cd.x = x + y * 2 - a; Cd.y = x / (y + 1); Cd.z = -x;",
        "Cd.x = x / (y - y); Cd.y = min(x, y); Cd.z = max(x, y) - abs(x - 0.5);",
        "Cd.x = sqrt(x - 0.5); Cd.y = sin(x * 10); Cd.z = cos(y * 7 - 3);",
        "Cd.x = exp(x * 3 - 3); Cd.y = log(y * 2); Cd.z = pow(x, 2.2);",
        "Cd.x = x < 0.3 ? 1 : y > 0.5 ? 0.5 : 0; Cd.y = x <= 0.5 && y >= 0.25 || !(x == y) ? x : 0; Cd.z = x ? 1 : 0;",
        "Cd.x = floor(x * 5) / 5; Cd.y = ceil(y * 3) / 3; Cd.z = x * 7 % 1;",
        "r = sqrt((x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5)); t = r * r; Cd.x = t + r; Cd.y = t * r; Cd.z = 1 - t; alpha = 1 - r;",
        "Cd.x = atan2(y - 0.5, x - 0.5) / 7 + 0.5; Cd.y = clamp(x * 2, 0.2, 0.8); Cd.z = smoothstep(0.2, 0.9, y);",
        "| f = ramp(\"0 0, 0.3 1, 1 0.25\") |\nCd.x = f(x); Cd.y = f(y); Cd.z = lerp(f(x), f(y), 0.5);",
        "v = sin(x * 20 + sin(y * 14)); Cd.x = v > 0 ? v : 0 - v; Cd.y = time; Cd.z = b;",
    };
    for (const char* program : programs) {
        Gradient g = functionOf(program, {0.25, 0.75, 0.0, 0.0});
        ASSERT_FALSE(FunctionPaint(program).problem()) << program << ": " << FunctionPaint(program).problem()->message;
        for (const float intensity : {0.0f, 1.0f}) {
            const curvy::pdf::Calculator made(g, intensity);
            ASSERT_EQ("", made.problem()) << program;
            Oracle oracle(object(5, "/FunctionType 4 /Domain [-1 2 -1 2] /Range [0 1 0 1 0 1]", made.colors()) +
                          object(6, "/FunctionType 4 /Domain [-1 2 -1 2] /Range [0 1]", made.alphas()));
            const std::string again = oracle.wrangle(5, 2);
            ASSERT_NE("", again) << program << "\n" << made.colors();
            ASSERT_FALSE(FunctionPaint(again).problem()) << FunctionPaint(again).problem()->message << "\n" << again;
            for (const double x : {-0.43, 0.013, 0.27, 0.51, 0.77, 0.99, 1.31}) {
                for (const double y : {-0.21, 0.03, 0.37, 0.52, 0.93}) {
                    const std::array<double, 4> here = ran(g, x, y), back = ran(functionOf(again), x, y);
                    std::vector<double> there = oracle.at(5, {x, y});
                    ASSERT_EQ(3u, there.size());
                    there.push_back(oracle.at(6, {x, y}).at(0));
                    for (std::size_t c = 0; c < 4; ++c) {
                        const double value = std::isfinite(here[c]) ? here[c] : here[c] > 0 ? 1.0 : 0.0;
                        const double wanted = c < 3 && intensity != 0.0f ? curvy::ArtworkPainter::brightened(float((std::max)(value, 0.0)), intensity) : value;
                        EXPECT_NEAR(std::clamp(wanted, 0.0, 1.0), there[c], 0.003) << program << "\nat " << x << ", " << y << ", channel " << c << ", " << intensity << " stops\n" << made.colors();
                        if (c < 3) {
                            EXPECT_NEAR(there[c], back[c], 0.003) << "back in wrangle code at " << x << ", " << y << ", channel " << c << "\n" << again;
                        }
                    }
                }
            }
        }
    }
}

TEST_F(FunctionPaints, pdfFunctionsAsProgramsGiveTheSame) {
    const auto samples = [](int count) {
        std::string data;
        for (int i = 0; i < count; ++i) {
            data += char((i * 37 + i * i * 11) % 251);
        }
        return data;
    };
    // @reflect ignore=true
    struct Case {
        std::string objects;
        std::size_t inputs;
        const char* what;
    };
    const std::string program = "/FunctionType 4 /Domain [-1 1 -1 1] /Range [0 1 0 1 0 1]";
    const std::vector<Case> cases = {
        {object(5, "/FunctionType 2 /Domain [0 1] /C0 [1 0 0.5] /C1 [0 1 0.25] /N 1"), 1, "straight"},
        {object(5, "/FunctionType 2 /Domain [0 1] /C0 [1 0 0.5] /C1 [0 1 0.25] /N 1.7"), 1, "a power"},
        {object(5, "/FunctionType 3 /Domain [0 1] /Functions [6 0 R 7 0 R 6 0 R] /Bounds [0.3 0.6] /Encode [0 1 1 0 0 0.5]") +
             object(6, "/FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 1 0] /N 1") + object(7, "/FunctionType 2 /Domain [0 1] /C0 [0 0 1] /C1 [0 1 0] /N 2"),
         1, "stitched"},
        {object(5, "/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [9] /BitsPerSample 8", samples(27)), 1, "sampled"},
        {object(5, "/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [9] /BitsPerSample 8 /Encode [8 0] /Decode [0 2 0.5 1 1 0]", samples(27)), 1, "sampled backwards"},
        {object(5, "/FunctionType 0 /Domain [-1 1 -1 1] /Range [0 1 0 1 0 1] /Size [7 5] /BitsPerSample 8", samples(105)), 2, "a table"},
        {object(5, "/FunctionType 0 /Domain [-1 1 -1 1] /Range [0 1 0 1 0 1] /Size [40 20] /BitsPerSample 8", samples(2400)), 2, "a table in several ramps"},
        {object(5, program, "{ 360 mul sin 2 div exch 360 mul sin 2 div add dup 0 lt { neg 0 exch } { 0 } ifelse 0.5 }"), 2, "Adobe's example"},
        {object(5, program, "{ 2 copy gt { exch } if 2 copy add 3 1 roll mul abs 1 index sqrt }"), 2, "if, copy and roll"},
        {object(5, program, "{ atan 360 div dup 4 mul cvi 4 div exch 10 mul round 10 div 1 index 0.5 exp }"), 2, "atan, cvi, round"},
        {object(5, program, "{ dup 0 ge 2 index 0 ge and { pop } { exch pop neg } ifelse dup truncate 1 index 7 mul 2 mod 2 index 2 exp }"), 2, "truths and mod"},
        {object(5, program, "{ 0 ge exch 0 ge xor { 1 0 0 } { 0 1 5 2 idiv 4 div } ifelse }"), 2, "xor and idiv"},
    };
    for (const Case& one : cases) {
        Oracle oracle(one.objects);
        const std::string wrangle = oracle.wrangle(5, one.inputs);
        ASSERT_NE("", wrangle) << one.what;
        const FunctionPaint compiled(wrangle);
        ASSERT_FALSE(compiled.problem()) << one.what << ": " << compiled.problem()->message << "\n" << wrangle;
        for (int i = 0; i < 300; ++i) {
            const double low = one.inputs == 2 ? -1.1 : -0.1, x = low + (1.1 - low) * ((i * 61) % 300) / 299.0, y = -1.1 + 2.2 * ((i * 97 + 13) % 300) / 299.0;
            const std::vector<double> there = oracle.at(5, one.inputs == 2 ? std::vector<double>{x, y} : std::vector<double>{x});
            std::array<double, 4> here = ran(functionOf(wrangle), x, y);
            std::replace_if(here.begin(), here.end(), [](double value) { return std::isnan(value); }, 0.0);   // as it is drawn
            for (std::size_t c = 0; c < 3; ++c) {
                ASSERT_NEAR(there.at(c), here[c], 0.003) << one.what << " at " << x << ", " << y << ", channel " << c << "\n" << wrangle;
            }
        }
    }
    // What wrangle code cannot say.
    EXPECT_EQ("", Oracle(object(5, program, "{ cvi 3 bitshift exch 0 }")).wrangle(5, 2));
    EXPECT_EQ("", Oracle(object(5, program, "{ 0 gt { 1 } if 0 0 0 }")).wrangle(5, 2));
}

TEST_F(FunctionPaints, theNoteNamesTheLineThatIsNoPdfFunction) {
    EXPECT_EQ("", curvy::pdf::Calculator::noteOf(kPlain));
    EXPECT_EQ("", curvy::pdf::Calculator::noteOf(FunctionPaint::kStarting));
    EXPECT_EQ("", curvy::pdf::Calculator::noteOf("Cd.x = x < 0.5;")) << "1 or 0";
    EXPECT_EQ("Exports to PDF as a picture: line 2 uses a comparison as a number", curvy::pdf::Calculator::noteOf("Cd.x = x;\nCd.y = min(x < 0.5, y);\nCd.z = 0;"));
    const std::string note = curvy::pdf::Calculator::noteOf(tooLong());
    const std::string start = "Exports to PDF as a picture: line ", end = " makes it too long for a PDF function";
    ASSERT_EQ(0u, note.find(start)) << note;
    ASSERT_NE(std::string::npos, note.find(end)) << note;
    const int line = std::atoi(note.c_str() + start.size());
    EXPECT_TRUE(line > 5 && line < 60) << note;
}

TEST_F(FunctionPaints, aPdfHasTheFunctionItself) {
    paint(functionOf("r = sqrt((x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5)); Cd.x = r; Cd.y = x; Cd.z = a;", {0.4, 0.0, 0.0, 0.0}));
    const NodeRef clear = rect(130.0f, 20.0f, 50.0f, 80.0f);
    document_.setShapeGradient(clear, LookKind::Fill, functionOf("Cd.x = y; Cd.y = 0; Cd.z = 1 - y; alpha = x;"));
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 10.0f}, {"rot", 10.0f}});
    curvy::PdfFormat format;
    std::vector<std::string> warnings;
    const std::string text = written(format, &warnings);
    EXPECT_TRUE(warnings.empty()) << warnings.front();
    EXPECT_NE(std::string::npos, text.find("/ShadingType 1"));
    EXPECT_EQ(std::string::npos, text.find("/Subtype /Image"));
    keep("functions.pdf", text);
    const rendererpair::Difference off = throughPdf(text);
    EXPECT_EQ(0u, off.inside) << off.worst;
    EXPECT_LT(off.mean, 0.1);
}

TEST_F(FunctionPaints, whatIsNoFunctionGoesAsAPictureAndIsSaid) {
    paint(functionOf(tooLong()));
    curvy::PdfFormat pdf;
    curvy::SvgFormat svg;
    for (curvy::FileFormat* format : {static_cast<curvy::FileFormat*>(&pdf), static_cast<curvy::FileFormat*>(&svg)}) {
        std::vector<std::string> warnings;
        const std::string text = written(*format, &warnings);
        ASSERT_EQ(1u, warnings.size());
        EXPECT_NE(std::string::npos, warnings[0].find("function paint")) << warnings[0];
        EXPECT_EQ(std::string::npos, text.find("/ShadingType 1"));
    }
    keep("functions.svg", written(svg));
}

TEST_F(FunctionPaints, aPdfsFunctionShadingIsAFunctionPaint) {
    const std::string function = object(6, "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1]", "{ 0 }");
    for (const bool ground : {false, true}) {
        TestOwner owner;
        SketchDocument& back = *owner.make<SketchDocument>();
        const std::string text = pdfOf("/Pattern cs /P scn 10 10 80 80 re f", "/Pattern << /P 5 0 R >>",
                                       object(5, std::string("/PatternType 2 /Shading << /ShadingType 1 /ColorSpace /DeviceRGB /Domain [0 1 0 1] /Matrix [40 0 0 40 30 30] /Function 6 0 R ") +
                                                     (ground ? "/Background [0 0 1] >>" : ">>")) +
                                           function);
        curvy::PdfFormat format;
        curvy::TaskProgress progress;
        const curvy::IoResult result = format.importer()->read(text, back, curvy::FormatOptions(), progress);
        ASSERT_TRUE(result.ok) << result.problem;
        EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
        const jitnodes::Image image = rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8));
        ASSERT_EQ(100, image.width);
        colourNear({128, 128, 0}, at(image, 50, 50), 5, "the middle");
        colourNear({64, 191, 0}, at(image, 40, 40), 5, "up and left");
        colourNear(ground ? Color3{0, 0, 255} : Color3{255, 255, 255}, at(image, 20, 50), 1, "outside the domain");
    }
}

TEST_F(FunctionPaints, aFunctionShadingAsASoftMaskAndInCmyk) {
    const std::string mask = object(5, "/Subtype /Form /BBox [0 0 100 100] /Group << /S /Transparency /CS /DeviceGray >> /Resources << /Shading << /M << /ShadingType 1 "
                                       "/ColorSpace /DeviceGray /Matrix [100 0 0 100 0 0] /Function 6 0 R >> >> >>",
                                    "q /M sh Q") +
                             object(6, "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1]", "{ pop }") +
                             object(7, "/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1 0 1]", "{ 0 0 }");
    const std::string text = pdfOf("/G gs 1 0 0 rg 0 50 100 50 re f /Pattern cs /P scn 0 0 100 50 re f",
                                   "/ExtGState << /G << /SMask << /S /Luminosity /G 5 0 R >> >> >> /Pattern << /P << /PatternType 2 /Shading << /ShadingType 1 "
                                   "/ColorSpace /DeviceCMYK /Matrix [100 0 0 100 0 0] /Function 7 0 R >> >> >>",
                                   mask);
    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    curvy::PdfFormat format;
    curvy::TaskProgress progress;
    const curvy::IoResult result = format.importer()->read(text, back, curvy::FormatOptions(), progress);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
    const jitnodes::Image image = rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8));
    colourNear({255, 191, 191}, at(image, 25, 20), 5, "red, a quarter of it");
    colourNear({255, 64, 64}, at(image, 75, 20), 5, "red, three quarters");
    // Cyan 0.75 and magenta 0.2, three quarters of it.
    colourNear({112, 217, 255}, at(image, 75, 80), 6, "the shading through the mask");
}

TEST_F(FunctionPaints, eachLetterAndATextAnimatorsColour) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    const NodeRef text = document_.itemOf(document_.addText(layer_, "HHHH", 20.0f, 80.0f, "", 50.0f, SketchDocument::PathLook(), ""));
    Gradient g = functionOf("Cd.x = 1 - x; Cd.y = 0; Cd.z = x;");
    g.perLetter = true;
    document_.setShapeGradient(text, LookKind::Fill, g);
    sameInBoth("each letter");
    const NodeRef animator = document_.animateTexts({text}, "").front();
    for (const auto& [name, value] : std::vector<std::pair<const char*, float>>{{"units", 1.0f}, {"start", 0.0f}, {"end", 2.0f}, {"colour", 1.0f}, {"g", 1.0f}}) {
        document_.setGraphParam(animator, name, value);
    }
    const jitnodes::Image image = drawn();
    std::vector<bool> green;   // the letters along their crossbars
    bool before = false;
    for (int x = 0; x < image.width; ++x) {
        const Color3 c = at(image, x, 75);
        const bool painted = c[0] + c[1] + c[2] < 300;
        if (painted && !before) {
            green.push_back(c[1] > 200);
        }
        before = painted;
    }
    ASSERT_EQ(8u, green.size()) << "two stems each";
    EXPECT_EQ((std::vector<bool>{true, true, true, true, false, false, false, false}), green);
}

TEST_F(FunctionPaints, python) {
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import curvy\n"
        "fill = doc.fill_of(doc.layers[0].items[0])\n"
        "print(fill.function)\n"
        "fill.function = 'Cd.x = x;'\n"
        "print(fill.function, fill.gradient.kind, repr(fill.function_note))\n"
        "fill.gradient = curvy.Gradient('function', function='Cd.x = x < a;', numbers=(0.5, 1, 2, 3))\n"
        "print(fill.gradient.numbers)\n"
        "try:\n"
        "    fill.function = 'Cd.x = ;'\n"
        "except ValueError as e:\n"
        "    print(str(e)[:7])\n"
        "print(fill.gradient.function)\n"
        "doc.undo()\n"
        "print(fill.function)\n",
        &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ("None\nCd.x = x; function ''\n(0.5, 1.0, 2.0, 3.0)\nline 1:\nCd.x = x < a;\nNone\n", result.output);
}

namespace {

    class FunctionPanel : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            SketchDocument& document = window().document();
            window().newDocument("Panel", 200.0f, 120.0f);
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
            shape_ = document.addShape(document.addLayer(), "rect", {{"x", 20.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 60.0f}}, look);
            fill_ = document.lookNodeOf(shape_, LookKind::Fill);
            panel().show(fill_);
        }
        curvy::NodePanel& panel() { return window().nodePanel(); }
        bool hasRow(const std::string& name) {
            for (std::size_t row = 0; row < panel().paramCount(); ++row) {
                if (panel().paramCaption(row) == name) {
                    return true;
                }
            }
            return false;
        }
        NodeRef shape_, fill_;
    };

}

TEST_F(FunctionPanel, theProgramIsTheNodesCodeAndTheGraphWarns) {
    SketchDocument& document = window().document();
    EXPECT_FALSE(panel().codeShown());
    EXPECT_FALSE(hasRow("functionA"));
    panel().gradientSection().chooseKind(Gradient::Kind::Function);
    EXPECT_TRUE(panel().codeShown());
    EXPECT_FALSE(panel().codeIsPython());
    EXPECT_FALSE(panel().gradientSection().gradientShown());
    EXPECT_FALSE(panel().findView("wrangleClassButton")->isVisible());
    EXPECT_FALSE(panel().findView("wrangleClassLabel")->isVisible());
    EXPECT_TRUE(hasRow("functionA") && hasRow("functionD") && hasRow("axis") && hasRow("color"));
    EXPECT_FALSE(hasRow("angle") || hasRow("spread") || hasRow("colorSpace") || hasRow("function"));
    const std::size_t before = document.undoStack().depth();
    panel().codeEditor()->setText(tooLong());
    panel().commitCode();
    EXPECT_EQ(before + 1, document.undoStack().depth());
    EXPECT_EQ(tooLong(), document.node(fill_).getString("function"));
    EXPECT_EQ(curvy::pdf::Calculator::noteOf(tooLong()), panel().cookError());
    EXPECT_NE("", panel().cookError());
    window().toggleGraph();
    EXPECT_EQ(panel().cookError(), window().graph().paintNote(fill_));
    document.undoStack().undo();
    EXPECT_EQ("", window().graph().paintNote(fill_));
    EXPECT_EQ("", window().graph().paintNote(document.itemOf(shape_)));
}
