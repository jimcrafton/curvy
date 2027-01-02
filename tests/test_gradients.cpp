#include "curvy/document/appearancenode.h"
#include "curvy/document/artworkpainter.h"
#include "curvy/document/gradient.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/paintcolumns.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/pdf/pdfobjects.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/swatches/gradientbar.h"
#include "rendererpair.h"
#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

// PN-11 (docs/gradients-plan.md): linear and radial gradients on fills and strokes.

using curvy::AppearanceNode;
using curvy::Gradient;
using curvy::GradientStop;
using curvy::NodeRef;
using curvy::RenderPixels;
using curvy::SketchDocument;
using LookKind = curvy::SketchDocument::LookKind;
using Color3 = std::array<int, 3>;

namespace {

    GradientStop stop(double offset, float r, float g, float b, float a = 1.0f) {
        GradientStop s;
        s.offset = offset;
        s.r = r;
        s.g = g;
        s.b = b;
        s.a = a;
        return s;
    }

    Gradient redToBlue(Gradient::Kind kind = Gradient::Kind::Linear) {
        Gradient g;
        g.kind = kind;
        g.stops = {stop(0.0, 1.0f, 0.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 1.0f)};
        return g;
    }

    // A white 200 x 120 page with a rectangle at (20, 20), 100 x 60, on a layer.
    class Gradients : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Gradients", 200.0f, 120.0f);
            layer_ = document_.addLayer();
            shape_ = rect(20.0f, 20.0f, 100.0f, 60.0f);
        }

        NodeRef rect(float x, float y, float w, float h) {
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.5f, 0.5f, 0.5f, 1.0f);
            return document_.addShape(layer_, "rect", {{"x", x}, {"y", y}, {"width", w}, {"height", h}}, look);
        }
        // The node with the shape's own numbers.
        NodeRef generator(NodeRef shape) {
            while (!document_.node(shape).hasFloat("width") || document_.node(shape).hasFloat("paint")) {
                shape.id = document_.networkOf(shape.scope).inputOf(shape.id, 0);
            }
            return shape;
        }
        jitnodes::GeometryHandle artwork() {
            curvy::PageCopy copy(document_);
            return copy.cookAt(0).geometry;
        }
        NodeRef fill(const NodeRef& shape) { return document_.lookNodeOf(shape, LookKind::Fill); }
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
        // Red at 0 and blue at 1, by the share of blue.
        static Color3 mix(double t) {
            t = std::clamp(t, 0.0, 1.0);
            return {int(std::lround(255.0 * (1.0 - t))), 0, int(std::lround(255.0 * t))};
        }
        void sameInBoth(const std::string& what) {
            const rendererpair::Difference d = rendererpair::difference(document_);
            EXPECT_EQ(d.inside, 0u) << what << ": the worst is " << d.worst << " levels off";
        }

        std::string svg(std::vector<std::string>* warnings = nullptr) {
            curvy::SvgFormat format;
            curvy::TaskProgress progress;
            std::string text;
            const curvy::IoResult result = format.write(document_, curvy::FormatOptions(), text, progress);
            EXPECT_TRUE(result.ok) << result.problem;
            if (warnings != nullptr) {
                *warnings = result.warnings;
            }
            return text;
        }
        std::string pdf() {
            curvy::PdfFormat format;
            curvy::TaskProgress progress;
            std::string text;
            const curvy::IoResult result = format.write(document_, curvy::FormatOptions(), text, progress);
            EXPECT_TRUE(result.ok) << result.problem;
            return text;
        }
        // The objects' labels as an export's warnings list them.
        std::string names(const std::vector<NodeRef>& shapes) {
            std::string text;
            for (const NodeRef& shape : shapes) {
                text += (text.empty() ? "" : ", ") + curvy::objectLabel(document_.node(document_.itemOf(shape)));
            }
            return text;
        }
        // For looking at what other programs make of an export.
        void keep(const std::string& name, const std::string& text) {
            if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
                std::ofstream(std::filesystem::u8path(folder) / name, std::ios::binary) << text;
            }
        }

        void makeAllKinds() {
            document_.newBlank("All", 400.0f, 300.0f);
            layer_ = document_.addLayer();
            int cell = 0;
            const auto add = [&](const Gradient& g, LookKind kind = LookKind::Fill, float turn = 0.0f) {
                const float x = 10.0f + float(cell % 4) * 98.0f, y = 10.0f + float(cell / 4) * 72.0f;
                ++cell;
                const NodeRef one = rect(x, y, 80.0f, 50.0f);
                if (kind == LookKind::Stroke) {
                    document_.setShapesColor({one}, LookKind::Fill, std::nullopt);
                    document_.setShapeLook(one, LookKind::Stroke, {{"width", 10.0f}, {"visible", 1.0f}});
                }
                document_.setShapeGradient(one, kind, g);
                if (turn != 0.0f) {
                    document_.setObjectTransform(document_.itemOf(one), {{"px", x + 40.0f}, {"py", y + 25.0f}, {"rot", turn}, {"sx", 0.8f}});
                }
                return one;
            };
            Gradient g = redToBlue();
            g.stops.insert(g.stops.begin() + 1, stop(0.3, 1.0f, 1.0f, 0.0f));
            add(g);
            g.angle = 30.0;
            add(g, LookKind::Fill, 25.0f);
            g.kind = Gradient::Kind::Radial;
            g.aspect = 0.6;
            add(g);
            add(g, LookKind::Fill, 25.0f);
            g = redToBlue();
            g.axis = Gradient::Axis::Box;
            g.startX = 0.3;
            g.startY = 0.3;
            g.endX = 0.5;
            g.endY = 0.5;
            g.spread = Gradient::Spread::Repeat;
            add(g);
            g.spread = Gradient::Spread::Reflect;
            g.skew = 0.5;
            add(g, LookKind::Fill, -20.0f);
            g.kind = Gradient::Kind::Radial;
            add(g);
            g.spread = Gradient::Spread::Pad;
            g.stops.back().a = 0.1f;
            add(g);
            g = redToBlue();
            add(g, LookKind::Stroke);
            g.alongStroke = true;
            add(g, LookKind::Stroke);
            g.alongStroke = false;
            g.stops.front().a = 0.2f;
            document_.setShapeLook(add(g, LookKind::Fill, 15.0f), LookKind::Fill, {{"opacity", 0.7f}});
            g.blend = Gradient::Blend::Linear;
            g.stops = {stop(0.0, 0.0f, 0.0f, 0.0f), stop(1.0, 1.0f, 1.0f, 1.0f)};
            add(g);
            SketchDocument::PathLook look;
            const NodeRef text = document_.addText(layer_, "Gradient", 20.0f, 285.0f, "", 50.0f, look, "");
            document_.setShapeGradient(document_.itemOf(text), LookKind::Fill, redToBlue());
        }

        // How far the page is from itself after going out and in again, without what is in `except`.
        rendererpair::Difference after(const std::string& text, curvy::FileFormat& format, const BLBoxI& except, const std::string& expected = "") {
            TestOwner owner;
            SketchDocument& back = *owner.make<SketchDocument>();
            curvy::TaskProgress progress;
            const curvy::IoResult result = format.importer()->read(text, back, curvy::FormatOptions(), progress);
            EXPECT_TRUE(result.ok) << result.problem;
            for (const std::string& warning : result.warnings) {
                if (warning != expected) {
                    EXPECT_EQ(std::string::npos, warning.find("gradient")) << warning;
                }
            }
            jitnodes::Image one = drawn(), two = rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8));
            for (jitnodes::Image* image : {&one, &two}) {
                for (int y = except.y0; y < except.y1; ++y) {
                    for (int x = except.x0; x < except.x1; ++x) {
                        image->pixels[std::size_t(y) * std::size_t(image->width) + std::size_t(x)] = 0xFFFFFFFFu;
                    }
                }
            }
            return rendererpair::compare(one, two);
        }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_, shape_;
    };

    int countOf(const std::string& text, const std::string& what) {
        int count = 0;
        for (std::size_t i = text.find(what); i != std::string::npos; i = text.find(what, i + what.size())) {
            ++count;
        }
        return count;
    }

}

TEST(GradientModel, stopsAreTextAndBack) {
    Gradient::Stops stops = {stop(0.0, 0.1f, 0.2f, 0.3f), stop(0.25, 1.0f, 0.0f, 0.5f, 0.5f), stop(1.0, 0.0f, 0.0f, 1.0f)};
    stops[1].link = 7;
    EXPECT_TRUE(Gradient::stopsFrom(Gradient::textOf(stops)) == stops) << Gradient::textOf(stops);
    std::string problem;
    EXPECT_TRUE(Gradient::stopsFrom("0 1 1", &problem).empty());
    EXPECT_FALSE(problem.empty());
    Gradient g = redToBlue(Gradient::Kind::Radial);
    g.spread = Gradient::Spread::Reflect;
    g.axis = Gradient::Axis::Box;
    g.aspect = 0.5;
    g.skew = 0.25;
    EXPECT_EQ(Gradient::fromText(g.text()).text(), g.text());
}

TEST(GradientModel, srgbAndLinearBlendsDifferInTheMiddle) {
    const Gradient::Stops stops = {stop(0.0, 0.0f, 0.0f, 0.0f), stop(1.0, 1.0f, 1.0f, 1.0f)};
    EXPECT_NEAR(Gradient::colorAt(stops, 0.5, Gradient::Blend::Srgb).r, 0.5f, 1e-4f);
    EXPECT_NEAR(Gradient::colorAt(stops, 0.5, Gradient::Blend::Linear).r, 0.7354f, 1e-3f);
}

TEST_F(Gradients, aLinearOneAtItsStartMiddleAndEnd) {
    paint(redToBlue());
    const jitnodes::Image image = drawn();
    for (const int x : {21, 45, 70, 95, 118}) {
        colourNear(mix((x + 0.5 - 20.0) / 100.0), at(image, x, 50), 2, "x " + std::to_string(x));
    }
    colourNear({255, 255, 255}, at(image, 10, 50), 0, "beside the shape");
    sameInBoth("linear");

    Gradient down = redToBlue();
    down.angle = 90.0;
    paint(down);
    colourNear(mix(0.5 / 60.0), at(drawn(), 70, 20), 3, "the top, turned by 90 degrees");
    colourNear(mix(1.0), at(drawn(), 70, 79), 3, "the bottom");
}

TEST_F(Gradients, aRadialOneFromItsCentreToItsRim) {
    paint(redToBlue(Gradient::Kind::Radial));
    const jitnodes::Image image = drawn();
    colourNear(mix(0.01), at(image, 70, 50), 3, "the centre");
    colourNear(mix(25.5 / 50.0), at(image, 95, 50), 3, "halfway");
    colourNear(mix(25.5 / 50.0), at(image, 70, 75), 3, "halfway down");
    colourNear(mix(0.98), at(image, 118, 50), 3, "the rim");
    sameInBoth("radial");
}

TEST_F(Gradients, padRepeatAndReflectPastTheEnds) {
    Gradient g = redToBlue();
    g.axis = Gradient::Axis::Box;
    g.startX = 0.25;
    g.endX = 0.5;
    const std::vector<std::pair<Gradient::Spread, double>> spreads = {{Gradient::Spread::Pad, 1.0}, {Gradient::Spread::Repeat, 0.2}, {Gradient::Spread::Reflect, 0.8}};
    for (const auto& [spread, past] : spreads) {
        g.spread = spread;
        paint(g);
        const std::string what = "spread " + std::to_string(int(spread));
        const jitnodes::Image image = drawn();
        colourNear(mix(0.02), at(image, 45, 50), 3, what + ", the start");
        colourNear(mix(0.5), at(image, 57, 50), 3, what + ", the middle");
        colourNear(mix(past + 0.02 * (spread == Gradient::Spread::Reflect ? -1.0 : 1.0)), at(image, 75, 50), 3, what + ", past the end");
        sameInBoth(what);
    }
}

TEST_F(Gradients, oneInTheBoxFollowsTheShapeAndOneInUserSpaceStays) {
    Gradient box = redToBlue();
    box.axis = Gradient::Axis::Box;
    box.startX = 0.0;
    box.endX = 1.0;
    Gradient user = box;
    user.axis = Gradient::Axis::User;
    user.startX = 20.0;
    user.endX = 120.0;
    user.startY = user.endY = 50.0;
    const NodeRef node = generator(shape_);

    paint(box);
    document_.setGraphFloats(node, {{"x", 60.0f}, {"width", 50.0f}}, "Move");
    colourNear(mix(0.5), at(drawn(), 85, 50), 3, "the middle of the moved and narrowed shape");
    paint(user);
    colourNear(mix(0.65), at(drawn(), 85, 50), 3, "user space: where it was");
    sameInBoth("user space");

    // The object's own transform takes both with it.
    document_.setObjectTransform(layer_, {{"tx", 40.0f}});
    colourNear(mix(0.65), at(drawn(), 125, 50), 3, "moved with its layer");
}

TEST_F(Gradients, turningTheShapeTurnsTheGradient) {
    document_.setGraphFloats(generator(shape_), {{"x", 40.0f}, {"y", 30.0f}, {"width", 60.0f}, {"height", 60.0f}}, "Square");
    Gradient g = redToBlue();
    g.axis = Gradient::Axis::Box;
    paint(g);
    const jitnodes::Image before = drawn();
    colourNear(mix(0.1), at(before, 46, 60), 4, "left");
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 70.0f}, {"py", 60.0f}, {"rot", 90.0f}});
    const jitnodes::Image after = drawn();
    colourNear(mix(0.5), at(after, 46, 60), 4, "left, turned");
    const Color3 top = at(after, 70, 36), bottom = at(after, 70, 84);
    EXPECT_GT(std::abs(top[0] - bottom[0]), 180) << "it goes down the page now";
    sameInBoth("turned");
}

TEST_F(Gradients, aspectMakesAnEllipseAndSkewLeans) {
    Gradient g = redToBlue(Gradient::Kind::Radial);
    g.aspect = 0.5;
    paint(g);
    jitnodes::Image image = drawn();
    colourNear(mix(0.5), at(image, 95, 50), 4, "along the axis");
    colourNear(mix(0.5), at(image, 70, 62), 4, "across it, half as far");

    g = redToBlue();
    g.axis = Gradient::Axis::Box;
    g.skew = 0.5;
    paint(g);
    image = drawn();
    colourNear(mix(0.5), at(image, 70, 50), 4, "on the axis");
    EXPECT_NEAR(std::abs(at(image, 70, 30)[2] - at(image, 70, 70)[2]), 255.0 * 0.2, 6.0) << "40 across leans by 20 of the 100";
    sameInBoth("skewed");
}

TEST_F(Gradients, alongTheStrokeByItsLength) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 8.0f}, {"visible", 1.0f}});
    Gradient g = redToBlue();
    g.alongStroke = true;
    document_.setShapeGradient(shape_, LookKind::Stroke, g);
    const jitnodes::Image image = drawn();
    // 320 long, from a corner round the rectangle: the four sides' middles are at 50, 130, 210 and 290.
    std::vector<int> blues = {at(image, 70, 20)[2], at(image, 120, 50)[2], at(image, 70, 80)[2], at(image, 20, 50)[2]};
    std::sort(blues.begin(), blues.end());
    for (std::size_t i = 0; i < blues.size(); ++i) {
        EXPECT_NEAR(blues[i], 255.0 * (50.0 + 80.0 * double(i)) / 320.0, 5.0) << i;
    }
    colourNear({255, 255, 255}, at(image, 70, 50), 0, "inside");
    sameInBoth("along");
}

TEST_F(Gradients, aHalfClearStopShowsWhatIsBelow) {
    Gradient g = redToBlue();
    g.stops = {stop(0.0, 0.0f, 0.0f, 0.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 0.0f, 1.0f)};
    paint(g);
    EXPECT_NEAR(at(drawn(), 70, 50)[0], 127, 3);
    document_.setShapeLook(shape_, LookKind::Fill, {{"opacity", 0.5f}});
    EXPECT_NEAR(at(drawn(), 70, 50)[0], 191, 3);
    sameInBoth("clear");
}

TEST_F(Gradients, linearLightAndIntensity) {
    Gradient g;
    g.stops = {stop(0.0, 0.0f, 0.0f, 0.0f), stop(1.0, 1.0f, 1.0f, 1.0f)};
    paint(g);
    EXPECT_NEAR(at(drawn(), 70, 50)[0], 128, 3);
    g.blend = Gradient::Blend::Linear;
    paint(g);
    EXPECT_NEAR(at(drawn(), 70, 50)[0], 188, 3);
    sameInBoth("linear light");

    Gradient grey;
    grey.stops = {stop(0.0, 0.2f, 0.2f, 0.2f), stop(1.0, 0.4f, 0.4f, 0.4f)};
    paint(grey);
    document_.setShapeLook(shape_, LookKind::Fill, {{"intensity", 1.0f}});
    const jitnodes::Image image = drawn();
    const auto doubled = [](float c) { return 255.0f * jitnodes::FloatImage::linearToSrgb(2.0f * jitnodes::FloatImage::srgbToLinear(c)); };
    EXPECT_NEAR(at(image, 21, 50)[0], doubled(0.203f), 3.0f);
    EXPECT_NEAR(at(image, 70, 50)[0], doubled(0.3f), 3.0f);
    sameInBoth("intensity");
}

TEST_F(Gradients, aTextsLettersShareTheWholeTextsBox) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    SketchDocument::PathLook look;
    const NodeRef text = document_.addText(layer_, "IIIIIIIIII", 20.0f, 80.0f, "", 50.0f, look, "");
    Gradient g = redToBlue();
    g.stops.front().b = g.stops.back().r = 0.0f;
    document_.setShapeGradient(document_.itemOf(text), LookKind::Fill, g);
    const jitnodes::Image image = drawn();
    int first = -1, last = -1;
    for (int x = 0; x < image.width; ++x) {
        const Color3 c = at(image, x, 65);
        if (c[1] < 20) {
            first = first < 0 ? c[2] : first;
            last = c[2];
        }
    }
    EXPECT_GE(first, 0);
    EXPECT_LT(first, 50) << "the first letter is red";
    EXPECT_GT(last, 205) << "the last is blue";
}

TEST_F(Gradients, stopsAreKeyedAsOneList) {
    paint(redToBlue());
    const NodeRef look = fill(shape_);
    document_.setAutoKey(true);
    document_.setTime(0.0);
    document_.setGradientStopsLive(look, {stop(0.0, 1.0f, 0.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 1.0f)});
    document_.setTime(1.0);
    document_.setGradientStopsLive(look, {stop(0.5, 0.0f, 1.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 1.0f)});
    document_.setTime(2.0);
    document_.setGradientStopsLive(look, {stop(0.0, 0.0f, 0.0f, 0.0f), stop(0.5, 1.0f, 1.0f, 1.0f), stop(1.0, 0.0f, 0.0f, 0.0f)});
    document_.setAutoKey(false);

    const auto& node = dynamic_cast<const AppearanceNode&>(document_.node(look));
    ASSERT_EQ(node.keyframes(AppearanceNode::stopsKeyParam).size(), 3u);
    const Gradient::Stops half = node.stopsAt(0.5);
    ASSERT_EQ(half.size(), 2u);
    EXPECT_NEAR(half[0].offset, 0.25, 0.01);
    EXPECT_NEAR(half[0].g, 0.5f, 0.02f);
    EXPECT_NEAR(half[1].b, 1.0f, 1e-4f);
    EXPECT_TRUE(node.stopsAt(1.5) == node.stopsAt(1.0)) << "another count holds";
    EXPECT_EQ(node.stopsAt(2.0).size(), 3u);

    document_.setTime(0.5);
    colourNear({128, 128, 0}, at(drawn(), 45, 50), 6, "drawn between the keys");

    // Copied keys bring their lists along.
    const auto copies = document_.copyGraphKeys({{look, AppearanceNode::stopsKeyParam, 1.0}});
    ASSERT_EQ(copies.size(), 1u);
    document_.pasteGraphKeys(copies, 3.0, "Paste");
    EXPECT_TRUE(node.stopsAt(3.0) == node.stopsAt(1.0));
    EXPECT_EQ(node.keyframes(AppearanceNode::stopsKeyParam).size(), 4u);
}

TEST_F(Gradients, aNumberIsKeyedAsAnyParameter) {
    paint(redToBlue());
    document_.setAutoKey(true);
    document_.setTime(0.0);
    document_.setGraphParam(fill(shape_), "angle", 0.0f);
    document_.setTime(1.0);
    document_.setGraphParam(fill(shape_), "angle", 180.0f);
    colourNear(mix(0.98), at(drawn(), 21, 50), 4, "turned round");
    EXPECT_NEAR(document_.shapeGradient(shape_, LookKind::Fill)->angle, 180.0, 0.01);
    document_.setTime(0.0);
    colourNear(mix(0.02), at(drawn(), 21, 50), 4, "at the start");
}

TEST_F(Gradients, aStopFollowsItsSwatch) {
    paint(redToBlue());
    curvy::Swatch swatch;
    swatch.r = 0.0f;
    swatch.g = 0.5f;
    swatch.b = 0.0f;
    const std::size_t palette = document_.addPalette("Mine");
    const std::size_t index = document_.addSwatch(palette, swatch);
    document_.setSwatchLinked(palette, index, true);
    const std::uint32_t link = document_.palettes().at(palette).swatches.at(index).link;
    document_.tieStopSwatch(fill(shape_), 0, link);
    EXPECT_EQ(document_.shapeGradient(shape_, LookKind::Fill)->stops.at(0).link, link);
    EXPECT_NEAR(at(drawn(), 21, 50)[1], 127, 4);

    swatch.g = 1.0f;
    swatch.link = link;
    document_.replaceSwatch(palette, index, swatch);
    EXPECT_NEAR(at(drawn(), 21, 50)[1], 253, 4) << "the swatch's new colour";
    std::vector<NodeRef> users;
    document_.swatchUse(palette, index, &users);
    EXPECT_EQ(users.size(), 1u);
    EXPECT_THROW(document_.tieStopSwatch(fill(shape_), 9, link), std::runtime_error);
    document_.setSwatchLinked(palette, index, false);
    EXPECT_EQ(document_.shapeGradient(shape_, LookKind::Fill)->stops.at(0).link, 0u);
    EXPECT_NEAR(at(drawn(), 21, 50)[1], 253, 4);
}

TEST_F(Gradients, aColourMakesItSolidAndSwappingTakesTheGradientAlong) {
    const std::size_t depth = document_.undoStack().depth();
    paint(redToBlue());
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    document_.setShapeLook(shape_, LookKind::Stroke, {{"r", 0.0f}, {"g", 1.0f}, {"b", 0.0f}, {"width", 4.0f}, {"visible", 1.0f}});
    document_.swapShapesColors({shape_});
    EXPECT_FALSE(document_.shapeGradient(shape_, LookKind::Fill));
    ASSERT_TRUE(document_.shapeGradient(shape_, LookKind::Stroke));
    EXPECT_TRUE(document_.shapeGradient(shape_, LookKind::Stroke)->stops == redToBlue().stops);
    colourNear({0, 255, 0}, at(drawn(), 70, 50), 1, "the fill is the stroke's green");

    document_.setShapesColor({shape_}, LookKind::Stroke, newui::Color(0.0f, 0.0f, 0.0f, 1.0f));
    EXPECT_FALSE(document_.shapeGradient(shape_, LookKind::Stroke));
    document_.undoStack().undo();
    EXPECT_TRUE(document_.shapeGradient(shape_, LookKind::Stroke));
}

TEST_F(Gradients, itIsSavedAndLoaded) {
    Gradient g = redToBlue(Gradient::Kind::Radial);
    g.spread = Gradient::Spread::Reflect;
    g.aspect = 0.75;
    paint(g);
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyGradient.curvy";
    ASSERT_TRUE(document_.save(file.u8string()));
    SketchDocument& loaded = *owner_.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file.u8string()));
    std::filesystem::remove(file);
    const NodeRef again = loaded.itemsOf(loaded.childrenOf().at(0)).at(0);
    ASSERT_TRUE(loaded.shapeGradient(again, LookKind::Fill));
    EXPECT_EQ(loaded.shapeGradient(again, LookKind::Fill)->text(), document_.shapeGradient(shape_, LookKind::Fill)->text());
}

// A solid fill goes the old way: to the pixel what Blend2D makes of the same colours, without a paint column, and as fast.
TEST_F(Gradients, aSolidFillIsDrawnAsBefore) {
    const jitnodes::GeometryHandle geometry = artwork();
    ASSERT_TRUE(geometry);
    for (const char* column : {"fill.paint", "stroke.paint"}) {
        EXPECT_FALSE(geometry->hasAttrib(jitnodes::AttribClass::primitive, column)) << column;
    }
    EXPECT_FALSE(geometry->hasPointAttrib("fill.u"));
    const auto picture = [](const std::function<void(BLContext&)>& draw) {
        BLImage image(200, 120, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        draw(ctx);
        ctx.end();
        BLImageData data;
        image.get_data(&data);
        std::vector<std::uint32_t> pixels;
        for (int y = 0; y < 120; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride);
            pixels.insert(pixels.end(), row, row + 200);
        }
        return pixels;
    };
    const auto ours = picture([&](BLContext& ctx) {
        curvy::ArtworkPainter::paint(ctx, *geometry, BLRect(0, 0, 200, 120), 0.0, 0.0, 1.0, curvy::ArtworkPainter::EffectMap());
    });
    const auto plain = picture([](BLContext& ctx) { ctx.fill_rect(BLRect(20, 20, 100, 60), BLRgba(0.5f, 0.5f, 0.5f, 1.0f)); });
    EXPECT_TRUE(ours == plain);
}

TEST(GradientTimes, solidFillsPaintAsFastBesideOneGradientAsWithoutAny) {
    curvy::registerObjectNodes();
    curvy::registerAppearanceNodes();
    jitnodes::Network net;
    const jitnodes::NodeId merge = net.addNode("merge");
    jitnodes::NodeId first = jitnodes::invalidNodeId;
    constexpr int kCount = 3000;
    for (int i = 0; i < kCount; ++i) {
        const jitnodes::NodeId circle = net.addNode("circle"), look = net.addNode(curvy::fillNodeType);
        net.node(circle).setFloat("cx", 10.0f + float(i % 80) * 10.0f);
        net.node(circle).setFloat("cy", 10.0f + float(i / 80) * 10.0f);
        net.node(circle).setFloat("radius", 7.0f);
        net.node(look).setFloat("r", float(i % 7) / 7.0f);
        net.connect(circle, look);
        net.connect(look, merge, i);
        first = i == 0 ? look : first;
    }
    net.setDisplayNode(merge);
    const auto best = [&net] {
        const jitnodes::GeometryHandle geometry = net.cookDisplay();
        double least = 1e9;
        for (int run = 0; run < 9; ++run) {
            BLImage image(820, 420, BL_FORMAT_PRGB32);
            BLContext ctx(image);
            ctx.clear_all();
            const auto start = std::chrono::steady_clock::now();
            curvy::ArtworkPainter::paint(ctx, *geometry, BLRect(0, 0, 820, 420), 0.0, 0.0, 1.0, curvy::ArtworkPainter::EffectMap());
            ctx.end();
            least = (std::min)(least, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
        return least;
    };
    const double without = best();
    net.node(first).setFloat("paint", 1.0f);
    net.markDirty(first);
    const double with = best();
    RecordProperty("solidMs", std::to_string(without));
    std::printf("3000 solid fills: %.2f ms; with one gradient among them: %.2f ms\n", without, with);
    EXPECT_LT(with, without * 1.5 + 2.0);
}

TEST_F(Gradients, svgSaysItInTheShapesBoxWhereItCan) {
    Gradient g = redToBlue();
    g.stops = {stop(0.0, 1.0f, 0.0f, 0.0f, 0.5f), stop(0.25, 0.0f, 1.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 1.0f)};
    g.spread = Gradient::Spread::Reflect;
    paint(g);
    std::string text = svg();
    EXPECT_NE(text.find("<linearGradient id=\"gradient\" x1=\"0\" y1=\"0.5\" x2=\"1\" y2=\"0.5\" gradientUnits=\"objectBoundingBox\" spreadMethod=\"reflect\">"), std::string::npos) << text;
    EXPECT_NE(text.find("<stop offset=\"0\" stop-color=\"#ff0000\" stop-opacity=\"0.5\"/>"), std::string::npos) << text;
    EXPECT_NE(text.find("<stop offset=\"0.25\" stop-color=\"#00ff00\"/>"), std::string::npos) << text;
    EXPECT_NE(text.find("fill=\"url(#gradient)\""), std::string::npos) << text;

    Gradient radial = redToBlue(Gradient::Kind::Radial);
    radial.aspect = 0.5;
    paint(radial);
    text = svg();
    EXPECT_NE(text.find("<radialGradient"), std::string::npos) << text;
    EXPECT_NE(text.find("gradientTransform=\"matrix("), std::string::npos) << text;
    EXPECT_EQ(text.find("linearGradient"), std::string::npos) << text;

    Gradient user = redToBlue();
    user.axis = Gradient::Axis::User;
    user.startX = 20.0;
    user.endX = 120.0;
    user.startY = user.endY = 50.0;
    paint(user);
    text = svg();
    EXPECT_NE(text.find("x1=\"20\" y1=\"50\" x2=\"120\" y2=\"50\" gradientUnits=\"userSpaceOnUse\""), std::string::npos) << text;

    // Two shapes alike share one.
    const NodeRef other = rect(20.0f, 90.0f, 100.0f, 20.0f);
    document_.setShapeGradient(other, LookKind::Fill, user);
    EXPECT_EQ(countOf(svg(), "<linearGradient"), 1);
}

TEST_F(Gradients, svgWritesAStrokeAlongItsLengthAsPieces) {
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 6.0f}, {"visible", 1.0f}});
    Gradient g = redToBlue();
    g.alongStroke = true;
    document_.setShapeGradient(shape_, LookKind::Stroke, g);
    std::vector<std::string> warnings;
    const std::string text = svg(&warnings);
    EXPECT_GT(countOf(text, "stroke=\"#"), 50) << text.substr(0, 2000);
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_EQ(warnings[0], "1 gradient along a stroke written as short pieces of one colour");
}

TEST_F(Gradients, pdfWritesAxialAndRadialShadings) {
    Gradient g = redToBlue();
    g.stops.insert(g.stops.begin() + 1, stop(0.25, 0.0f, 1.0f, 0.0f));
    paint(g);
    const NodeRef second = rect(130.0f, 20.0f, 60.0f, 60.0f);
    Gradient radial = redToBlue(Gradient::Kind::Radial);
    radial.stops.back().a = 0.0f;
    document_.setShapeGradient(second, LookKind::Fill, radial);
    document_.setShapeLook(second, LookKind::Fill, {{"opacity", 0.5f}});
    const std::string data = pdf();

    curvy::pdf::File file;
    curvy::TaskProgress progress;
    ASSERT_TRUE(file.load(data, progress)) << file.problem();
    int axial = 0, radials = 0, greys = 0, stitched = 0, exponential = 0, masks = 0, patterns = 0;
    for (const auto& [number, object] : file.objects()) {
        const int shading = int(file.get(object, "ShadingType").n), function = int(file.get(object, "FunctionType").n);
        axial += shading == 2;
        radials += shading == 3;
        greys += file.get(object, "ColorSpace").isName("DeviceGray") && shading != 0;
        stitched += function == 3;
        exponential += function == 2;
        patterns += int(file.get(object, "PatternType").n) == 2;
        masks += file.get(file.get(object, "SMask"), "S").isName("Luminosity");
    }
    EXPECT_EQ(axial, 1);
    EXPECT_EQ(radials, 2) << "the colours and how clear they are";
    EXPECT_EQ(greys, 1);
    EXPECT_EQ(stitched, 1) << "three stops are two functions stitched";
    EXPECT_EQ(exponential, 4);
    EXPECT_EQ(patterns, 2);
    EXPECT_EQ(masks, 1);
}

TEST_F(Gradients, aPageOfThemComesBackTheSame) {
    makeAllKinds();
    // A focus too.
    const NodeRef one = rect(108.0f, 226.0f, 80.0f, 50.0f);
    Gradient g = redToBlue(Gradient::Kind::Radial);
    g.focusX = 0.5;
    g.focusY = -0.3;
    g.aspect = 0.7;
    document_.setShapeGradient(one, LookKind::Fill, g);
    sameInBoth("with a focus");
    curvy::SvgFormat svgFormat;
    curvy::PdfFormat pdfFormat;
    const std::string svgText = svg(), pdfText = pdf();
    EXPECT_GT(countOf(svgText, " fx="), 0);
    // The stroke coloured along itself has its corners as round caps in a PDF, which are not read yet.
    const BLBoxI nothing(0, 0, 0, 0), alongItself(100, 146, 200, 218);
    for (const auto& [name, off] : {std::make_pair("SVG", after(svgText, svgFormat, nothing)), std::make_pair("PDF", after(pdfText, pdfFormat, alongItself))}) {
        EXPECT_EQ(0u, off.inside) << name << ": the worst is " << off.worst << " levels off";
        EXPECT_LT(off.mean, 0.1) << name;
    }
}

// Blend2D's table of colours had none for stops this near each other, nor for two at the end, and past the end its last one holds.
TEST_F(Gradients, stopsAtOnePlaceKeepTheirColours) {
    for (const double gap : {0.0, 0.0001, 0.003}) {
        Gradient g;
        g.axis = Gradient::Axis::Box;
        g.startX = 0.2;
        g.startY = 0.5;
        g.endX = 0.8;
        g.endY = 0.5;
        g.stops = {stop(0.0, 1.0f, 0.0f, 0.0f), stop(0.5 - gap, 1.0f, 0.0f, 0.0f), stop(0.5, 0.0f, 1.0f, 0.0f), stop(1.0 - gap, 0.0f, 1.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 1.0f)};
        paint(g);
        const jitnodes::Image image = drawn();
        for (int x = 21; x < 119; ++x) {
            const Color3 colour = at(image, x, 50);
            EXPECT_GE(colour[0] + colour[1] + colour[2], 250) << "a dark line at " << x << ", stops " << gap << " apart";
        }
        colourNear({0, 0, 255}, at(image, 110, 50), 1, "past the end");
        sameInBoth("stops gap each other");
    }
}

// Every kind at once, for looking at in other programs (CURVY_KEEP_EXPORTS=<folder>); here only that both are written.
TEST_F(Gradients, aPageOfThemIsExported) {
    makeAllKinds();
    const std::string svgText = svg(), pdfText = pdf();
    EXPECT_GT(countOf(svgText, "Gradient id="), 9);
    EXPECT_GT(countOf(pdfText, "/PatternType 2"), 9);
    keep("gradients.svg", svgText);
    keep("gradients.pdf", pdfText);
    if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
        const auto display = artwork();
        BLImage image(800, 600, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        curvy::ArtworkPainter::paint(ctx, *display, BLRect(0, 0, 400, 300), 0.0, 0.0, 2.0, curvy::ArtworkPainter::EffectMap());
        ctx.end();
        image.write_to_file((std::filesystem::u8path(folder) / "gradients.png").u8string().c_str());
    }
}

namespace {

    GradientStop point(double x, double y, double radius, float r, float g, float b, float a = 1.0f) {
        GradientStop s = stop(0.0, r, g, b, a);
        s.x = x;
        s.y = y;
        s.radius = radius;
        return s;
    }

    Gradient threePoints(double radius = 0.45) {
        Gradient g;
        g.kind = Gradient::Kind::Points;
        g.stops = {point(0.2, 0.3, radius, 1.0f, 0.0f, 0.0f), point(0.8, 0.2, radius * 0.7, 0.0f, 1.0f, 0.0f), point(0.5, 0.9, radius * 1.3, 0.0f, 0.0f, 1.0f)};
        return g;
    }

    // The colour as the plan words it: the mean by nearness in units of the radius, in parts of the longer side.
    Color3 meant(const Gradient& gradient, double x, double y, double w, double h) {
        double sum[3] = {0.0, 0.0, 0.0}, total = 0.0;
        for (const GradientStop& s : gradient.stops) {
            const double away = std::hypot(x - s.x * w, y - s.y * h) / (s.radius * std::max(w, h)), weight = std::exp(-2.0 * away * away);
            total += weight;
            sum[0] += weight * s.r;
            sum[1] += weight * s.g;
            sum[2] += weight * s.b;
        }
        return {int(std::lround(sum[0] / total * 255.0)), int(std::lround(sum[1] / total * 255.0)), int(std::lround(sum[2] / total * 255.0))};
    }

}

// PN-07.
TEST(GradientModel, pointsAreTextAndBack) {
    GradientStop linked = point(0.25, -0.5, 0.3, 1.0f, 0.5f, 0.0f, 0.5f);
    linked.link = 7;
    GradientStop later = point(0.75, 0.75, 0.45, 0.0f, 0.0f, 1.0f);
    later.offset = 1.0;
    const Gradient::Stops stops = {linked, later};
    std::string problem;
    EXPECT_EQ(stops, Gradient::stopsFrom(Gradient::textOf(stops), &problem)) << Gradient::textOf(stops) << problem;
    EXPECT_EQ("0 1 0 0 1", Gradient::textOf({stop(0.0, 1.0f, 0.0f, 0.0f)})) << "a stop without a place is as before";

    const Gradient::Stops between = Gradient::between(stops, {stop(0.0, 0.0f, 0.5f, 0.0f), later}, 0.5, Gradient::Blend::Srgb);
    ASSERT_EQ(2u, between.size());
    EXPECT_NEAR(0.25, between[0].x, 1e-9) << "one without a place has it a quarter into the box";
    EXPECT_NEAR(-0.125, between[0].y, 1e-9);
    EXPECT_NEAR(0.375, between[0].radius, 1e-9);
    EXPECT_NEAR(0.5, between[0].r, 1e-6);
}

TEST_F(Gradients, pointsHaveTheMeanOfTheirColoursByNearness) {
    for (const double radius : {0.06, 0.2, 0.45, 1.5}) {
        const Gradient g = threePoints(radius);
        paint(g);
        const jitnodes::Image image = drawn();
        int worst = 0;
        for (int y = 0; y < 60; ++y) {
            for (int x = 0; x < 100; ++x) {
                const Color3 expected = meant(g, x + 0.5, y + 0.5, 100.0, 60.0), actual = at(image, 20 + x, 20 + y);
                for (int c = 0; c < 3; ++c) {
                    worst = std::max(worst, std::abs(expected[c] - actual[c]));
                }
            }
        }
        EXPECT_LE(worst, 2) << "radius " << radius;
        sameInBoth("points");
    }
    colourNear({255, 255, 255}, at(drawn(), 15, 50), 0, "beside the shape");
}

TEST_F(Gradients, pointsStartFromTheColourAtTheTopLeftToWhite) {
    Gradient g;
    g.kind = Gradient::Kind::Points;
    g.stops = Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    paint(g);
    const jitnodes::Image image = drawn();
    Gradient same = g;
    same.stops = {point(0.25, 0.25, 0.45, 1.0f, 0.0f, 0.0f), point(0.75, 0.75, 0.45, 1.0f, 1.0f, 1.0f)};
    for (const auto& [x, y] : {std::make_pair(22, 22), std::make_pair(70, 50), std::make_pair(117, 77)}) {
        colourNear(meant(same, x - 19.5, y - 19.5, 100.0, 60.0), at(image, x, y), 2, "at " + std::to_string(x));
    }
    g.stops.pop_back();
    paint(g);
    colourNear({255, 0, 0}, at(drawn(), 100, 60), 0, "one point is its colour");
}

TEST_F(Gradients, pointsTurnWithTheShapeAndPaintStrokesAndTexts) {
    const Gradient g = threePoints();
    paint(g);
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 70.0f}, {"py", 50.0f}, {"rot", 90.0f}});
    // A quarter turn about the middle: what was (dx, dy) from it is at (-dy, dx).
    colourNear(meant(g, 50.0 + 30.5, 30.0 - 15.5, 100.0, 60.0), at(drawn(), 85, 80), 2, "turned");
    sameInBoth("turned");
    document_.undoStack().undo();

    Gradient halfClear = g;
    halfClear.stops[0].a = 0.3f;
    halfClear.blend = Gradient::Blend::Linear;
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 12.0f}, {"visible", 1.0f}});
    document_.setShapeGradient(shape_, LookKind::Stroke, halfClear);
    // Below it nothing brighter than white, which only the float renderer keeps.
    document_.setShapeLook(shape_, LookKind::Fill, {{"opacity", 0.6f}});
    sameInBoth("a stroke in linear light, half clear");
    const NodeRef bright = rect(140.0f, 20.0f, 50.0f, 50.0f);
    document_.setShapeGradient(bright, LookKind::Fill, g);
    const Color3 dim = at(drawn(), 165, 40);
    document_.setShapeLook(bright, LookKind::Fill, {{"intensity", 0.8f}});
    EXPECT_GT(at(drawn(), 165, 40)[0], dim[0] + 10);
    sameInBoth("brightened");
    const NodeRef text = document_.addText(layer_, "Points", 20.0f, 115.0f, "", 30.0f, SketchDocument::PathLook(), "");
    document_.setShapeGradient(document_.itemOf(text), LookKind::Fill, g);
    sameInBoth("a text");
}

TEST_F(Gradients, aPointPictureIsKeptUntilSomethingChanges) {
    Gradient g = threePoints();
    const auto pixels = [&](const Gradient& gradient, BLFormat format) {
        BLImageData data;
        const Gradient::DrawnPicture picture = gradient.drawnPicture(BLBox(5.0, 5.0, 105.0, 65.0), 0.0, 2.0, false, 0.0f, format);
        EXPECT_EQ(BL_SUCCESS, picture.image.get_data(&data));
        EXPECT_LT(picture.image.width(), 200) << "soft colours need fewer pixels";
        return data.pixel_data;
    };
    const void* const first = pixels(g, BL_FORMAT_PRGB32);
    EXPECT_EQ(first, pixels(g, BL_FORMAT_PRGB32));
    g.stops[0].x += 0.1;
    EXPECT_NE(first, pixels(g, BL_FORMAT_PRGB32));
}

TEST_F(Gradients, pointsAreKeyedSavedAndUsedAsASwatch) {
    Gradient g = threePoints();
    paint(g);
    const NodeRef node = fill(shape_);
    document_.keyGraphParams({{node, AppearanceNode::stopsKeyParam}}, "Key Stops");
    document_.setTime(1.0);
    Gradient moved = g;
    moved.stops[1].x = 0.4;
    moved.stops[1].radius = 0.515;
    paint(moved);
    document_.setTime(0.5);
    const Gradient half = *document_.shapeGradient(shape_, LookKind::Fill);
    EXPECT_NEAR(0.6, half.stops[1].x, 1e-3);
    EXPECT_NEAR((0.315 + 0.515) / 2.0, half.stops[1].radius, 1e-3);

    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyPointGradients.curvy";
    document_.save(file.u8string());
    back.load(file.u8string());
    std::filesystem::remove(file);
    back.setTime(0.5);
    const rendererpair::Difference d = rendererpair::compare(drawn(), rendererpair::bytes(rendererpair::drawn(back, RenderPixels::Bits8)));
    EXPECT_EQ(0u, d.inside + d.edges);

    const NodeRef other = rect(130.0f, 20.0f, 50.0f, 50.0f);
    document_.applyGradientSwatch({other}, LookKind::Fill, curvy::Swatch::ofGradient(g));
    EXPECT_EQ(Gradient::Kind::Points, document_.shapeGradient(other, LookKind::Fill)->kind);
    EXPECT_EQ(g.stops, document_.shapeGradient(other, LookKind::Fill)->stops);
}

TEST_F(Gradients, pointsAreExportedAsPictures) {
    Gradient g = threePoints();
    g.stops[1].a = 0.5f;
    paint(g);
    curvy::PdfFormat pdfFormat;
    const rendererpair::Difference off = after(pdf(), pdfFormat, BLBoxI(0, 0, 0, 0));
    EXPECT_EQ(0u, off.inside) << "PDF: the worst is " << off.worst << " levels off";
    EXPECT_LT(off.mean, 0.2);

    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 70.0f}, {"py", 50.0f}, {"rot", 20.0f}});
    TestOwner owner;
    curvy::TaskProgress progress;
    const curvy::IoResult turned = pdfFormat.importer()->read(pdf(), *owner.make<SketchDocument>(), curvy::FormatOptions(), progress);
    EXPECT_TRUE(turned.ok) << turned.problem;
    EXPECT_FALSE(turned.warnings.empty()) << "a picture cut to anything but an upright box comes in whole";

    const NodeRef other = rect(140.0f, 20.0f, 50.0f, 50.0f);
    document_.setShapesColor({other}, LookKind::Fill, std::nullopt);
    document_.setShapeLook(other, LookKind::Stroke, {{"width", 12.0f}, {"visible", 1.0f}});
    document_.setShapeGradient(other, LookKind::Stroke, threePoints());
    const NodeRef text = document_.addText(layer_, "Points", 20.0f, 115.0f, "", 26.0f, SketchDocument::PathLook(), "");
    document_.setShapeGradient(document_.itemOf(text), LookKind::Fill, threePoints());
    std::vector<std::string> warnings;
    const std::string svgText = svg(&warnings), pdfText = pdf();
    EXPECT_EQ(3, countOf(svgText, "<pattern id="));
    EXPECT_EQ(3, countOf(svgText, "data:image/png"));
    EXPECT_EQ(3, countOf(svgText, "<image width=")) << "a tile's picture is at the tile's corner";
    EXPECT_EQ(1, countOf(svgText, "stroke=\"url(#"));
    EXPECT_EQ(1, int(std::count(warnings.begin(), warnings.end(), "3 point gradients, drawn as pictures: " + names({shape_, other, text})))) << ::testing::PrintToString(warnings);
    EXPECT_EQ(1, countOf(pdfText, "/PatternType 1"));
    TestOwner svgOwner;
    SketchDocument& plain = *svgOwner.make<SketchDocument>();
    curvy::SvgFormat svgFormat;
    EXPECT_TRUE(svgFormat.importer()->read(svgText, plain, curvy::FormatOptions(), progress).ok);
    colourNear({85, 85, 85}, at(rendererpair::bytes(rendererpair::drawn(plain, RenderPixels::Bits8)), 70, 50), 1, "the mean colour where patterns are not read");
    keep("points.svg", svgText);
    keep("points.pdf", pdfText);
    if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
        BLImage image(400, 240, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        curvy::ArtworkPainter::paint(ctx, *artwork(), BLRect(0, 0, 200, 120), 0.0, 0.0, 2.0, curvy::ArtworkPainter::EffectMap());
        ctx.end();
        image.write_to_file((std::filesystem::u8path(folder) / "points.png").u8string().c_str());
    }
}

TEST(GradientModel, aConicOneIsTextAndBack) {
    Gradient g = redToBlue(Gradient::Kind::Conic);
    EXPECT_FALSE(Gradient::fromText(g.text()).perLetter);
    g.perLetter = true;
    const Gradient back = Gradient::fromText(g.text());
    EXPECT_EQ(Gradient::Kind::Conic, back.kind);
    EXPECT_TRUE(back.perLetter);
    EXPECT_EQ(0.0, back.focusX);
    EXPECT_EQ(g.stops, back.stops);
}

TEST(GradientModel, stopsGoFromKeyToKeyInTheSpaceOfTheBlend) {
    const Gradient::Stops black = {stop(0.0, 0.0f, 0.0f, 0.0f), stop(1.0, 0.0f, 0.0f, 0.0f)}, white = {stop(0.0, 1.0f, 1.0f, 1.0f), stop(1.0, 1.0f, 1.0f, 1.0f)};
    EXPECT_NEAR(0.5f, Gradient::between(black, white, 0.5, Gradient::Blend::Srgb)[0].r, 1e-3f);
    EXPECT_NEAR(0.735f, Gradient::between(black, white, 0.5, Gradient::Blend::Linear)[0].r, 2e-3f);
}

namespace {

    // Once round the middle of a rectangle, from its right: red, green at the half turn, blue.
    Gradient roundTheMiddle() {
        Gradient g = redToBlue(Gradient::Kind::Conic);
        g.stops.insert(g.stops.begin() + 1, stop(0.5, 0.0f, 1.0f, 0.0f));
        return g;
    }

}

TEST_F(Gradients, aConicOneGoesRoundItsCentreClockwise) {
    paint(roundTheMiddle());
    jitnodes::Image image = drawn();
    colourNear({255, 0, 0}, at(image, 110, 51), 8, "just after the start");
    colourNear({0, 0, 255}, at(image, 110, 48), 10, "just before it");
    colourNear({128, 128, 0}, at(image, 70, 75), 4, "a quarter on is down");
    colourNear({0, 255, 0}, at(image, 25, 50), 4, "half way is left");
    colourNear({0, 128, 128}, at(image, 70, 25), 4, "three quarters is up");
    sameInBoth("conic");

    Gradient g = roundTheMiddle();
    g.angle = 90.0;
    paint(g);
    image = drawn();
    colourNear({128, 128, 0}, at(image, 25, 50), 6, "it starts at its angle, down, so a quarter on is left");
    colourNear({0, 255, 0}, at(image, 70, 25), 6, "and half way is up");

    g = roundTheMiddle();
    g.stops[1].a = 0.3f;
    paint(g);
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 70.0f}, {"py", 50.0f}, {"rot", 30.0f}, {"sx", 1.2f}});
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 10.0f}, {"visible", 1.0f}});
    document_.setShapeGradient(shape_, LookKind::Stroke, redToBlue(Gradient::Kind::Conic));
    sameInBoth("turned, half clear and as a stroke");
}

TEST_F(Gradients, aConicStrokeCanGoAlongItsLength) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 10.0f}, {"visible", 1.0f}});
    Gradient g = redToBlue();
    g.alongStroke = true;
    document_.setShapeGradient(shape_, LookKind::Stroke, g);
    const jitnodes::Image linear = drawn();
    for (const Gradient::Kind kind : {Gradient::Kind::Radial, Gradient::Kind::Conic}) {
        g.kind = kind;
        document_.setShapeGradient(shape_, LookKind::Stroke, g);
        const rendererpair::Difference d = rendererpair::compare(linear, drawn());
        EXPECT_EQ(0u, d.inside + d.edges) << "along a stroke the kind does not matter";
    }
}

TEST_F(Gradients, aConicOneIsAMeshInPdfAndAPictureInSvg) {
    paint(roundTheMiddle());
    const NodeRef clear = rect(130.0f, 20.0f, 50.0f, 50.0f);
    Gradient g = roundTheMiddle();
    g.stops[1].a = 0.2f;
    document_.setShapeGradient(clear, LookKind::Fill, g);
    const std::string pdfText = pdf();
    EXPECT_EQ(3, countOf(pdfText, "/ShadingType 4")) << "two of colours, one of how opaque";
    EXPECT_EQ(0, countOf(pdfText, "/Subtype /Image"));
    std::vector<std::string> warnings;
    const std::string svgText = svg(&warnings);
    EXPECT_EQ(2, countOf(svgText, "<pattern id="));
    EXPECT_EQ(1, int(std::count(warnings.begin(), warnings.end(), "2 conic gradients, drawn as pictures: " + names({shape_, clear})))) << ::testing::PrintToString(warnings);
    keep("conic.svg", svgText);
    keep("conic.pdf", pdfText);
    if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
        BLImage image(400, 240, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        curvy::ArtworkPainter::paint(ctx, *artwork(), BLRect(0, 0, 200, 120), 0.0, 0.0, 2.0, curvy::ArtworkPainter::EffectMap());
        ctx.end();
        image.write_to_file((std::filesystem::u8path(folder) / "conic.png").u8string().c_str());
    }
    document_.setShapeLook(clear, LookKind::Fill, {{"visible", 0.0f}});
    curvy::PdfFormat format;
    const rendererpair::Difference off = after(pdf(), format, BLBoxI(0, 0, 0, 0), "1 gradient by a function or a mesh, drawn as a picture");
    EXPECT_LT(off.mean, 0.5) << "read in again, the worst is " << off.worst << " levels off";
}

TEST_F(Gradients, anExportListsWhatItDrawsAsAPicture) {
    using curvy::DrawnPictures;
    const auto drawnBy = [this](curvy::Exporter& format, int resolution, std::string& text) {
        curvy::FormatOptions options;
        options.set(curvy::Exporter::kPictureResolution, resolution);
        curvy::TaskProgress progress;
        const curvy::IoResult result = format.write(document_, options, text, progress);
        EXPECT_TRUE(result.ok) << result.problem;
        return result.pictures;
    };
    curvy::SvgFormat svgFormat;
    curvy::PdfFormat pdfFormat;
    std::string text;
    paint(redToBlue());
    EXPECT_TRUE(drawnBy(svgFormat, 144, text).empty()) << "a linear one stays as it is";

    paint(roundTheMiddle());
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 10.0f}, {"visible", 1.0f}});
    document_.setShapeGradient(shape_, LookKind::Stroke, roundTheMiddle());
    const NodeRef letters = document_.addText(layer_, "HOHO", 20.0f, 115.0f, "", 26.0f, SketchDocument::PathLook(), "");
    Gradient points = redToBlue(Gradient::Kind::Points);
    points.perLetter = true;
    document_.setShapeGradient(document_.itemOf(letters), LookKind::Fill, points);
    const DrawnPictures inSvg = drawnBy(svgFormat, 144, text);
    ASSERT_EQ(3u, inSvg.entries().size()) << "the letters of a text are one object";
    EXPECT_EQ(2u, inSvg.objectCount());
    EXPECT_EQ(names({shape_}) + ": conic gradient (fill)", DrawnPictures::textOf(inSvg.entries()[0]));
    EXPECT_EQ(names({shape_}) + ": conic gradient (stroke)", DrawnPictures::textOf(inSvg.entries()[1]));
    EXPECT_EQ(names({letters}) + ": point gradient (fill)", DrawnPictures::textOf(inSvg.entries()[2]));
    EXPECT_EQ(document_.itemOf(shape_), document_.itemOf(document_.nodeForShapeKey(inSvg.entries()[0].key)));
    EXPECT_EQ((std::vector<std::string>{"1 point gradient, drawn as a picture: " + names({letters}), "2 conic gradients, drawn as pictures: " + names({shape_})}),
              inSvg.warnings());
    std::string fine;
    drawnBy(svgFormat, 288, fine);
    EXPECT_GT(fine.size(), text.size() * 3 / 2) << "twice the pixels each way";

    const DrawnPictures inPdf = drawnBy(pdfFormat, 144, text);
    ASSERT_EQ(1u, inPdf.entries().size()) << "PDF keeps the conic ones";
    EXPECT_EQ(names({letters}) + ": point gradient (fill)", DrawnPictures::textOf(inPdf.entries()[0]));
}

TEST_F(Gradients, aConicOneOnStrokesAndTextsIsExported) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    document_.setShapeLook(shape_, LookKind::Stroke, {{"width", 14.0f}, {"visible", 1.0f}});
    document_.setShapeGradient(shape_, LookKind::Stroke, roundTheMiddle());
    document_.setObjectTransform(document_.itemOf(shape_), {{"px", 70.0f}, {"py", 50.0f}, {"rot", 15.0f}});
    const NodeRef text = document_.itemOf(document_.addText(layer_, "HO", 130.0f, 70.0f, "", 40.0f, SketchDocument::PathLook(), ""));
    Gradient g = roundTheMiddle();
    document_.setShapeGradient(text, LookKind::Fill, g);
    const std::string pdfText = pdf(), svgText = svg();
    EXPECT_EQ(2, countOf(pdfText, "/ShadingType 4")) << "the letters share one";
    EXPECT_EQ(2, countOf(svgText, "<pattern id="));
    keep("conicStroke.pdf", pdfText);
    keep("conicStroke.svg", svgText);
    g.perLetter = true;
    document_.setShapeGradient(text, LookKind::Fill, g);
    EXPECT_EQ(3, countOf(pdf(), "/ShadingType 4")) << "each has its own";
    if (const char* folder = std::getenv("CURVY_KEEP_EXPORTS")) {
        g.perLetter = false;
        document_.setShapeGradient(text, LookKind::Fill, g);
        BLImage image(400, 240, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(BLRgba32(0xFFFFFFFFu));
        curvy::ArtworkPainter::paint(ctx, *artwork(), BLRect(0, 0, 200, 120), 0.0, 0.0, 2.0, curvy::ArtworkPainter::EffectMap());
        ctx.end();
        image.write_to_file((std::filesystem::u8path(folder) / "conicStroke.png").u8string().c_str());
    }
}

TEST_F(Gradients, theConicPictureIsWhatThePainterDraws) {
    Gradient g = roundTheMiddle();
    g.angle = 20.0;
    paint(g);
    const Gradient::DrawnPicture picture = g.drawnPicture(BLBox(20.0, 20.0, 120.0, 80.0), 0.0, 1.0, true, 0.0f, BL_FORMAT_PRGB32);
    BLImage page(200, 120, BL_FORMAT_PRGB32);
    BLContext ctx(page);
    ctx.fill_all(BLRgba32(0xFFFFFFFFu));
    ctx.fill_rect(BLRect(20, 20, 100, 60), BLPattern(picture.image, BL_EXTEND_MODE_PAD, picture.place()));
    ctx.end();
    BLImageData data;
    ASSERT_EQ(BL_SUCCESS, page.get_data(&data));
    const jitnodes::Image direct = drawn();
    for (const auto& [x, y] : {std::pair<int, int>{30, 30}, {110, 70}, {70, 25}, {30, 70}, {100, 30}}) {
        const std::uint32_t px = reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + y * data.stride)[x];
        colourNear(at(direct, x, y), {int((px >> 16) & 255u), int((px >> 8) & 255u), int(px & 255u)}, 4, "at " + std::to_string(x) + ", " + std::to_string(y));
    }
}

TEST_F(Gradients, eachLetterCanHaveTheWholeGradient) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    const NodeRef text = document_.itemOf(document_.addText(layer_, "HHHH", 20.0f, 80.0f, "", 50.0f, SketchDocument::PathLook(), ""));
    Gradient g = redToBlue();
    g.angle = 90.0;
    document_.setShapeGradient(text, LookKind::Fill, g);
    g.angle = 0.0;
    const auto turnsBack = [&]() {   // how often the colour jumps back to red along the crossbars
        const jitnodes::Image image = drawn();
        int jumps = 0, before = 0;
        for (int x = 0; x < image.width; ++x) {
            const Color3 c = at(image, x, 62);
            if (c[1] < 20) {
                jumps += before - c[2] > 100 ? 1 : 0;
                before = c[2];
            }
        }
        return jumps;
    };
    document_.setShapeGradient(text, LookKind::Fill, g);
    EXPECT_EQ(0, turnsBack());
    g.perLetter = true;
    document_.setShapeGradient(text, LookKind::Fill, g);
    EXPECT_TRUE(document_.shapeGradient(text, LookKind::Fill)->perLetter);
    EXPECT_EQ(3, turnsBack());
    sameInBoth("each letter");
    EXPECT_EQ(0, countOf(svg(), "<text")) << "an SVG text has one box for all its letters";
}

TEST_F(Gradients, aTextAnimatorColoursTheStopsOfEachLetter) {
    document_.setShapesColor({shape_}, LookKind::Fill, std::nullopt);
    const NodeRef text = document_.itemOf(document_.addText(layer_, "HHHH", 20.0f, 80.0f, "", 50.0f, SketchDocument::PathLook(), ""));
    document_.setShapeGradient(text, LookKind::Fill, redToBlue());
    const NodeRef animator = document_.animateTexts({text}, "").front();
    for (const auto& [name, value] : std::vector<std::pair<const char*, float>>{{"units", 1.0f}, {"start", 0.0f}, {"end", 2.0f}, {"colour", 1.0f}, {"g", 1.0f}}) {
        document_.setGraphParam(animator, name, value);
    }
    const auto letterColours = [&]() {
        const jitnodes::GeometryHandle made = artwork();
        curvy::PaintColumns paints(*made, "fill");
        std::vector<Gradient::Stops> all;
        for (const jitnodes::ShapeRange& shape : made->shapes()) {
            if (paints.on(shape.first)) {
                all.push_back(paints.at(shape).gradient.stops);
            }
        }
        return all;
    };
    const Gradient::Stops plain = redToBlue().stops, green = {stop(0.0, 0.0f, 1.0f, 0.0f), stop(1.0, 0.0f, 1.0f, 0.0f)};
    EXPECT_EQ((std::vector<Gradient::Stops>{green, green, plain, plain}), letterColours());
    document_.setGraphParam(animator, "end", 0.5f);
    const std::vector<Gradient::Stops> half = letterColours();
    ASSERT_EQ(4u, half.size());
    EXPECT_NEAR(0.5f, half[0][0].r, 1e-3f);
    EXPECT_NEAR(0.5f, half[0][0].g, 1e-3f);
    EXPECT_NEAR(0.5f, half[0][1].b, 1e-3f);
    sameInBoth("letters on the way to green");
}

TEST_F(Gradients, pythonConicAndEachLetter) {
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import curvy\n"
        "fill = doc.fill_of(doc.layers[0].items[0])\n"
        "fill.gradient = curvy.Gradient('conic', [(0, (1, 0, 0, 1)), (1, (0, 0, 1, 1))], angle=45, per_letter=True)\n"
        "g = fill.gradient\n"
        "print(g.kind, g.angle, g.per_letter)\n"
        "g.per_letter = False\n"
        "fill.gradient = g\n"
        "print(fill.gradient.per_letter)\n",
        &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "conic 45.0 True\nFalse\n");
}

TEST_F(Gradients, pythonPoints) {
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import curvy\n"
        "fill = doc.fill_of(doc.layers[0].items[0])\n"
        "P = curvy.GradientStop.point\n"
        "fill.gradient = curvy.Gradient('points', [P((0.25, 0.25), (1, 0, 0, 1)), P((0.75, 0.5), (0, 0, 1, 1), radius=0.25)])\n"
        "g = fill.gradient\n"
        "print(g.kind, [(s.place, s.radius) for s in g.stops])\n"
        "s = g.stops[1]\n"
        "s.color = (0, 1, 0, 1)\n"
        "print(s.place, s.radius, s.color)\n"
        "s.place = None\n"
        "print(s.place, curvy.GradientStop(0, (0, 0, 0, 1)).place)\n"
        "try:\n"
        "    s.radius = 0\n"
        "except ValueError as e:\n"
        "    print(e)\n",
        &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "points [((0.25, 0.25), 0.45), ((0.75, 0.5), 0.25)]\n(0.75, 0.5) 0.25 (0.0, 1.0, 0.0, 1.0)\nNone None\na radius is more than 0\n");
}

TEST_F(Gradients, pythonUsesAGradientSwatch) {
    const curvy::ScriptResult result = curvytest::sharedConsole().run(
        "import curvy\n"
        "fill = doc.fill_of(doc.layers[0].items[0])\n"
        "s = curvy.Swatch(0, 0, 0, name='Sky')\n"
        "print(s.gradient)\n"
        "s.gradient = curvy.Gradient('radial', [(0, (0, 0, 1, 1)), (1, (1, 1, 1, 1))], axis=(0, 0, 1, 1))\n"
        "print(s.name, s.b, s.gradient.kind, s.gradient.axis)\n"
        "i = doc.add_swatch(0, s)\n"
        "fill.use_swatch(doc.palettes[0].swatches[i])\n"
        "print(fill.gradient.kind, [x.offset for x in fill.gradient.stops])\n"
        "try:\n"
        "    fill.use_swatch(curvy.Swatch(1, 0, 0))\n"
        "except RuntimeError as e:\n"
        "    print(e)\n",
        &document_);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None\nSky 1.0 radial None\nradial [0.0, 1.0]\nthe swatch has no gradient\n");
}

TEST_F(Gradients, python) {
    const auto run = [&](const std::string& code) { return curvytest::sharedConsole().run(code, &document_); };
    const std::size_t depth = document_.undoStack().depth();
    curvy::ScriptResult result = run(
        "import curvy\n"
        "node = doc.layers[0].items[0]\n"
        "fill = doc.fill_of(node)\n"
        "print(fill.gradient)\n"
        "fill.gradient = curvy.Gradient('linear', [(1, (0, 0, 1, 1)), (0, (1, 0, 0, 1))], spread='repeat', angle=90)\n"
        "g = fill.gradient\n"
        "print(g.kind, g.spread, g.axis, g.axis_space, g.angle, g.aspect, g.skew, g.along_stroke, g.space, [s.offset for s in g.stops], g.stops[0].color)\n"
        "print(tuple(round(c, 2) for c in g.color_at(0.5)))\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output, "None\nlinear repeat None box 90.0 1.0 0.0 False srgb [0.0, 1.0] (1.0, 0.0, 0.0, 1.0)\n(0.5, 0.0, 0.5, 1.0)\n");
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);

    result = run("import curvy\n"
                 "node = doc.layers[0].items[0]\n"
                 "stroke = doc.stroke_of(node)\n"
                 "g = curvy.Gradient('radial', [curvy.GradientStop(0, (1, 1, 1, 1)), (1, (0, 0, 0, 1))], axis=(0.5, 0.5, 1, 0.5), along_stroke=True, space='linear')\n"
                 "stroke.gradient = g\n"
                 "print(stroke.gradient.axis, stroke.gradient.along_stroke, stroke.gradient.space, stroke.node is not None)\n"
                 "stroke.key_stops(1.0)\n"
                 "print(len(stroke.node.keyframes('stopsKey')))\n"
                 "stroke.gradient = None\n"
                 "print(stroke.gradient)\n"
                 "for bad in (lambda: curvy.Gradient('cone', [(0, (0, 0, 0, 1))]), lambda: curvy.Gradient('linear', []), lambda: curvy.Gradient('linear', [(0, (0, 0, 0, 1))], angle=float('nan'))):\n"
                 "    try:\n"
                 "        bad()\n"
                 "    except ValueError as e:\n"
                 "        print(e)\n");
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.output,
              "(0.5, 0.5, 1.0, 0.5) True linear True\n1\nNone\na gradient's kind is one of 'linear', 'radial', 'points', 'conic', 'function'\na gradient has at least one stop\nan angle is a finite number\n");
}

namespace {

    class GradientPanel : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            SketchDocument& document = window().document();
            document.newBlank("Panel", 200.0f, 120.0f);
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.0f, 0.0f, 0.0f, 1.0f);
            shape_ = document.addShape(document.addLayer(), "rect", {{"x", 20.0f}, {"y", 20.0f}, {"width", 100.0f}, {"height", 60.0f}}, look);
            fill_ = document.lookNodeOf(shape_, LookKind::Fill);
            panel().show(fill_);
        }

        curvy::NodePanel& panel() { return window().nodePanel(); }
        curvy::GradientSection& section() { return panel().gradientSection(); }
        curvy::GradientBar& bar() { return section().bar(); }
        SketchDocument& document() { return window().document(); }
        std::size_t depth() { return document().undoStack().depth(); }
        Gradient::Stops stops() { return dynamic_cast<const AppearanceNode&>(document().node(fill_)).stopsAt(document().time()); }
        bool hasRow(const std::string& name) {
            for (std::size_t row = 0; row < panel().paramCount(); ++row) {
                if (panel().paramCaption(row) == name) {
                    return true;
                }
            }
            return false;
        }

        void press(const newui::Point& at) { bar().onMouseDown(bar(), at, newui::mbmLeftButton, 0); }
        void moveTo(const newui::Point& at) { bar().onMouseMove(bar(), at, newui::mbmLeftButton, 0); }
        void release(const newui::Point& at) { bar().onMouseUp(bar(), at, 0, 0); }

        NodeRef shape_, fill_;
    };

}

TEST_F(GradientPanel, theKindDecidesWhatIsShown) {
    EXPECT_TRUE(section().isVisible());
    EXPECT_FALSE(section().gradientShown());
    EXPECT_TRUE(hasRow("color"));
    EXPECT_FALSE(hasRow("paint") || hasRow("angle") || hasRow("spread"));
    const std::size_t before = depth();
    section().chooseKind(Gradient::Kind::Linear);
    EXPECT_EQ(depth(), before + 1);
    EXPECT_TRUE(section().gradientShown());
    EXPECT_TRUE(hasRow("angle") && hasRow("spread") && hasRow("skew") && hasRow("colorSpace") && hasRow("axis"));
    EXPECT_FALSE(hasRow("color") || hasRow("startX") || hasRow("aspect"));
    ASSERT_EQ(bar().stops().size(), 2u) << "the colour fading to white";
    document().setGraphParam(fill_, "axis", 1.0f);
    panel().show(fill_);
    EXPECT_TRUE(hasRow("startX") && !hasRow("angle"));
    section().chooseKind(Gradient::Kind::Radial);
    EXPECT_TRUE(hasRow("aspect"));
    document().undoStack().undo();
    document().undoStack().undo();
    document().undoStack().undo();
    panel().show(fill_);
    EXPECT_FALSE(section().gradientShown());
    panel().show(document().itemOf(shape_));
    EXPECT_FALSE(section().isVisible());
}

TEST_F(GradientPanel, theBarAddsDragsAndRemovesStopsEachAsOneStep) {
    section().chooseKind(Gradient::Kind::Linear);
    bar().setBounds(newui::Rect(0.0f, 0.0f, 212.0f, 34.0f));
    std::size_t before = depth();
    press(bar().barPosition(0.5));
    release(bar().barPosition(0.5));
    EXPECT_EQ(depth(), before + 1);
    ASSERT_EQ(stops().size(), 3u);
    EXPECT_NEAR(stops()[1].offset, 0.5, 0.01);
    EXPECT_NEAR(stops()[1].r, 0.5f, 0.01f) << "coloured as the gradient is there";
    EXPECT_EQ(bar().selected(), 1u);

    // Past its neighbour: it stays the selected one.
    section().setStopColor("#FF0000");
    before = depth();
    press(bar().markerPosition(1));
    moveTo(bar().barPosition(0.75));
    newui::Point end = bar().barPosition(1.0);
    end.x += 50.0f;
    moveTo(end);
    EXPECT_EQ(depth(), before) << "nothing recorded while it is dragged";
    release(end);
    EXPECT_EQ(depth(), before + 1);
    EXPECT_EQ(bar().selected(), 2u);
    EXPECT_EQ(section().stopColorText(), "#FF0000");
    EXPECT_NEAR(stops()[2].offset, 1.0, 1e-6);

    // Off the bar it goes, and back on it is there again.
    before = depth();
    press(bar().markerPosition(0));
    newui::Point off = bar().barPosition(0.2);
    off.y += 80.0f;
    moveTo(off);
    EXPECT_EQ(stops().size(), 2u);
    moveTo(bar().barPosition(0.2));
    EXPECT_EQ(stops().size(), 3u);
    moveTo(off);
    release(off);
    EXPECT_EQ(stops().size(), 2u);
    EXPECT_EQ(depth(), before + 1);

    press(bar().markerPosition(0));
    moveTo(off);
    release(off);
    EXPECT_EQ(stops().size(), 2u) << "two always stay";
    document().undoStack().undo();
    document().undoStack().undo();
    EXPECT_EQ(stops().size(), 3u);

    // A click on a marker only selects it.
    panel().show(fill_);
    before = depth();
    press(bar().markerPosition(1));
    release(bar().markerPosition(1));
    EXPECT_EQ(depth(), before);
    ASSERT_TRUE(bar().isFocused()) << "the click gives it the keyboard";
    bar().onKeyDown(bar(), 0, 0, 0, newui::vkDelete);
    EXPECT_EQ(stops().size(), 2u);
    EXPECT_EQ(depth(), before + 1);
}

TEST_F(GradientPanel, theFieldsTheKeyAndTheColourCard) {
    section().chooseKind(Gradient::Kind::Linear);
    std::string refused;
    panel().onRefused += [&refused](curvy::NodePanel&, const std::string& why) {
        refused = why;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    };
    std::size_t before = depth();
    section().setStopOffset("25%");
    EXPECT_NEAR(stops()[0].offset, 0.25, 1e-6);
    section().setStopColor("#00FF0080");
    EXPECT_EQ(section().stopColorText(), "#00FF0080");
    EXPECT_EQ(depth(), before + 2);
    section().setStopColor("green-ish");
    EXPECT_NE(refused, "");
    EXPECT_EQ(depth(), before + 2);

    section().toggleKey();
    document().setTime(1.0);
    panel().followTime();
    section().setStopColor("#0000FF");
    const auto& node = dynamic_cast<const AppearanceNode&>(document().node(fill_));
    EXPECT_EQ(node.keyframes(AppearanceNode::stopsKeyParam).size(), 2u) << "a keyed list gets a key";
    document().setTime(0.0);
    panel().followTime();
    EXPECT_EQ(section().stopColorText(), "#00FF0080");

    section().onColourRequested(section());
    EXPECT_TRUE(panel().colorPickerOpen());
    EXPECT_NEAR(panel().colorPicker()->green(), 1.0, 0.01);
    before = depth();
    panel().colorPicker()->applyColor(1.0f, 0.0f, 0.0f, 1.0f);
    EXPECT_EQ(section().stopColorText(), "#FF0000");
    EXPECT_EQ(depth(), before + 1);
    bar().select(1);
    EXPECT_NEAR(panel().colorPicker()->red(), 1.0, 0.01) << "white: the card follows the selected stop";
    EXPECT_NEAR(panel().colorPicker()->green(), 1.0, 0.01);
    section().chooseKind(Gradient::Kind::Solid);
    EXPECT_FALSE(panel().colorPickerOpen());
}

TEST_F(GradientPanel, theListChoosesTheKind) {
    const std::size_t before = depth();
    section().kindList().setSelectedIndex(1);
    EXPECT_EQ(depth(), before + 1);
    EXPECT_TRUE(section().gradientShown());
    section().kindList().setSelectedIndex(2);
    section().kindList().setSelectedIndex(0);
    EXPECT_EQ(depth(), before + 3);
    EXPECT_FALSE(section().gradientShown());

    // With nothing on show the hidden list does nothing.
    panel().show(curvy::kNoNode);
    section().kindList().setSelectedIndex(2);
    EXPECT_EQ(depth(), before + 3);
}

TEST_F(GradientPanel, aConicOneHasAnAngleAndOnlyATextALetterRow) {
    section().kindList().setSelectedIndex(4);
    EXPECT_EQ(Gradient::Kind::Conic, document().shapeGradient(shape_, LookKind::Fill)->kind);
    EXPECT_TRUE(hasRow("angle") && hasRow("skew") && hasRow("colorSpace"));
    EXPECT_FALSE(hasRow("spread") || hasRow("aspect") || hasRow("focusX") || hasRow("perLetter"));
    const NodeRef text = document().itemOf(document().addText(document().addLayer(), "ab", 20.0f, 80.0f, "", 50.0f, SketchDocument::PathLook(), ""));
    document().setShapeGradient(text, LookKind::Fill, redToBlue());
    panel().show(document().lookNodeOf(text, LookKind::Fill));
    EXPECT_TRUE(hasRow("perLetter"));
}

TEST_F(GradientPanel, pointsAreFieldsOfTheBarWithAReach) {
    section().kindList().setSelectedIndex(3);
    EXPECT_TRUE(section().gradientShown());
    EXPECT_TRUE(hasRow("colorSpace"));
    EXPECT_FALSE(hasRow("spread") || hasRow("axis") || hasRow("startX") || hasRow("angle") || hasRow("aspect") || hasRow("skew") || hasRow("focusX"));
    bar().setBounds(newui::Rect(0.0f, 0.0f, 212.0f, 34.0f));
    ASSERT_EQ(bar().stops().size(), 2u);
    std::size_t before = depth();
    press(bar().barPosition(0.7));
    moveTo(bar().barPosition(0.1));
    release(bar().barPosition(0.1));
    EXPECT_EQ(bar().selected(), 1u);
    EXPECT_EQ(stops().size(), 2u) << "a click only chooses";
    EXPECT_EQ(depth(), before);
    EXPECT_EQ(section().stopOffsetText(), "45%");
    section().setStopOffset("30%");
    EXPECT_EQ(depth(), before + 1);
    EXPECT_NEAR(stops()[1].radius, 0.3, 1e-6);
    EXPECT_NEAR(stops()[1].x, 0.75, 1e-6);
    section().setStopColor("#0000FF");
    EXPECT_NEAR(stops()[1].radius, 0.3, 1e-6) << "a colour keeps the place";
}
