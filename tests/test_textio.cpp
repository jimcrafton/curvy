#include "curvy/document/appearancenode.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/document/textlayout.h"
#include "curvy/document/textnode.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "curvy/io/svg/svgtext.h"
#include "curvy/io/svg/svgxml.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <thread>
#include <vector>

// TX-16 (docs/text-plan.md): text to outlines, live text in SVG import and export and in PDF import.

using curvy::FormatOptions;
using curvy::IoResult;
using curvy::NodeRef;
using curvy::SketchDocument;
using curvy::TaskProgress;
namespace textfonts = curvy::textfonts;

namespace {

    using Points = std::vector<BLPoint>;

    std::string svgOf(const std::string& body) {
        // A user unit is a point: 100 px are 75 pt, shown as 75 units.
        return R"~(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="800" height="400" viewBox="0 0 600 300">)~" +
               body + "</svg>";
    }

    class TextIo : public ::testing::Test {
    protected:
        void SetUp() override {
            const std::vector<std::string>& families = textfonts::families();
            for (const char* wanted : {"Arial", "Liberation Sans", "DejaVu Sans"}) {
                if (textfonts::available(wanted)) {
                    font_ = wanted;
                    break;
                }
            }
            if (font_.empty() && !families.empty()) {
                font_ = families.front();
            }
            ASSERT_FALSE(font_.empty());
        }

        IoResult svg(const std::string& body, SketchDocument* into = nullptr) {
            TaskProgress progress;
            return svg_.read(svgOf(body), into != nullptr ? *into : doc_, FormatOptions(), progress);
        }

        // Every text of the document as its Text node.
        std::vector<jitnodes::Node*> texts(SketchDocument* in = nullptr) {
            SketchDocument& document = in != nullptr ? *in : doc_;
            std::vector<jitnodes::Node*> found;
            for (const NodeRef& text : document.texts()) {
                found.push_back(&document.node(document.textNodeOf(text)));
            }
            return found;
        }

        static Points drawn(SketchDocument& document) {
            Points points;
            const jitnodes::GeometryHandle art = document.artwork();
            const jitnodes::AttribArray* fill = art ? art->findAttrib(jitnodes::AttribClass::primitive, "fill.a") : nullptr;
            for (std::size_t p = 0; fill != nullptr && p < art->primitiveCount(); ++p) {
                const jitnodes::Primitive& contour = art->primitives()[p];
                for (std::uint32_t i = contour.start; fill->at(p) > 0.0f && i < contour.start + contour.count; ++i) {
                    points.emplace_back(art->x()[i], art->y()[i]);
                }
            }
            return points;
        }

        static void expectSame(const Points& expected, const Points& actual, double tolerance, const std::string& what) {
            ASSERT_FALSE(expected.empty()) << what;
            ASSERT_EQ(expected.size(), actual.size()) << what;
            double worst = 0.0;
            for (std::size_t i = 0; i < expected.size(); ++i) {
                worst = std::max({worst, std::fabs(expected[i].x - actual[i].x), std::fabs(expected[i].y - actual[i].y)});
            }
            EXPECT_LE(worst, tolerance) << what;
        }

        std::string exported(SketchDocument& document, const char* text, std::vector<std::string>* warnings = nullptr, const char* structure = "layers") {
            FormatOptions options;
            options.set("text", std::string(text));
            options.set("structure", std::string(structure));
            TaskProgress progress;
            std::string out;
            const IoResult result = svg_.write(document, options, out, progress);
            EXPECT_TRUE(result.ok) << result.problem;
            if (warnings != nullptr) {
                *warnings = result.warnings;
            }
            return out;
        }

        SketchDocument& fresh() {
            SketchDocument& made = *owner_.make<SketchDocument>();
            made.newBlank("Text", 600.0f, 300.0f);
            layer_ = made.addLayer("A");
            return made;
        }

        NodeRef add(SketchDocument& document, const std::string& text, float x, float y, float size, const std::optional<BLSize>& box = std::nullopt) {
            SketchDocument::PathLook look;
            look.hasFill = true;
            look.fill = newui::Color(1.0f, 0.0f, 0.0f, 1.0f);
            look.hasStroke = false;
            return document.addText(layer_, text, x, y, font_, size, look, "", box);
        }

        std::string font_;
        curvy::SvgFormat svg_;
        curvy::PdfFormat pdf_;
        TestOwner owner_;
        SketchDocument& doc_ = *owner_.make<SketchDocument>();
        NodeRef layer_;
    };

}

// ---- Outlines ----

TEST_F(TextIo, ATextBecomesThePathItDraws) {
    SketchDocument& document = fresh();
    const NodeRef text = add(document, "Hi\nyou", 50.0f, 80.0f, 40.0f);
    document.setTextKerning(text, {{1, 100.0}});
    document.setGraphFloats(text, {{"rot", 20.0f}, {"tx", 15.0f}}, "Move");
    const Points before = drawn(document);
    const std::size_t shapes = document.artwork()->shapes().size(), steps = document.undoStack().depth();
    const NodeRef path = document.convertToPath(text);
    EXPECT_FALSE(document.isText(text));
    EXPECT_EQ(document.node(path).typeName(), "geometry");
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    EXPECT_EQ(document.artwork()->shapes().size(), shapes) << "a shape per glyph, as before";
    expectSame(before, drawn(document), 1e-3, "outlines");
    EXPECT_EQ(curvy::shapeChainOf(document, text).size(), 2u) << "the points and the fill";
    std::vector<SketchDocument::PathPoint> points = document.pathPoints(path);
    points[0].x += 5.0f;
    document.setPathPoints(path, points);
    EXPECT_FLOAT_EQ(document.pathPoints(path)[0].x, points[0].x);
    document.undoStack().undo();
    document.undoStack().undo();
    EXPECT_TRUE(document.isText(text));
    expectSame(before, drawn(document), 1e-3, "undone");
}

TEST_F(TextIo, OutlinesOfSeveralTextsAreOneStepAndOnesOnACurveStayThere) {
    SketchDocument& document = fresh();
    SketchDocument::PathLook line;
    line.hasFill = false;
    line.hasStroke = true;
    const NodeRef curve = document.itemOf(document.addPath(layer_, {{0, 100}, {100, 0}, {200, 0}, {300, 100}}, false, true, line));
    const NodeRef bent = add(document, "Along", 0.0f, 0.0f, 30.0f);
    document.putTextOnPath(bent, {curve, 20.0f});
    const NodeRef plain = add(document, "Plain", 20.0f, 250.0f, 30.0f);
    const NodeRef empty = add(document, " ", 20.0f, 280.0f, 30.0f);
    const Points before = drawn(document);
    const std::size_t steps = document.undoStack().depth();
    EXPECT_EQ(document.convertTextsToOutlines({bent, plain, empty}), 2u);
    EXPECT_EQ(document.undoStack().depth(), steps + 1);
    EXPECT_FALSE(document.isText(bent));
    EXPECT_FALSE(document.isText(plain));
    EXPECT_TRUE(document.isText(empty));
    expectSame(before, drawn(document), 1e-3, "outlines");
    document.setGraphFloats(curve, {{"tx", 90.0f}}, "Move");
    EXPECT_EQ(document.convertTextsToOutlines({bent, curve, empty}), 0u);
    EXPECT_THROW(document.convertToPath(empty), std::runtime_error);
}

// ---- SVG import ----

TEST(SvgText, AnElementKeepsWhereItsChildrenAreInItsText) {
    const auto root = curvy::svg::parseXml("<text>one <b>two</b> three <b>four</b><!-- x --> five</text>");
    ASSERT_TRUE(root);
    EXPECT_EQ("one  three  five", root->text);
    EXPECT_EQ((std::vector<std::size_t>{4, 11}), root->childAt);
    EXPECT_EQ("one two three four five", root->allText());
}

TEST(SvgText, FontValuesAreRead) {
    curvy::svg::Properties font;
    curvy::svg::expandFont("italic bold 12px/30px 'My Font', serif", font);
    EXPECT_EQ("12px", font["font-size"]);
    EXPECT_EQ("30px", font["line-height"]);
    EXPECT_EQ("'My Font', serif", font["font-family"]);
    EXPECT_EQ("bold", font["font-weight"]);
    EXPECT_EQ("italic", font["font-style"]);
    EXPECT_DOUBLE_EQ(30.0, curvy::svg::fontSizeFrom("1.5em", 20.0));
    EXPECT_DOUBLE_EQ(10.0, curvy::svg::fontSizeFrom("50%", 20.0));
    EXPECT_DOUBLE_EQ(16.0, curvy::svg::fontSizeFrom("medium", 20.0));
    EXPECT_DOUBLE_EQ(16.0, curvy::svg::fontSizeFrom("12pt", 20.0));
    EXPECT_DOUBLE_EQ(20.0, curvy::svg::fontSizeFrom("nonsense", 20.0));
    EXPECT_DOUBLE_EQ(700.0, curvy::svg::fontWeightFrom("bolder", 400.0));
    EXPECT_DOUBLE_EQ(300.0, curvy::svg::fontWeightFrom("300", 400.0));
    EXPECT_EQ("No Such Font", curvy::svg::familyFrom("'No Such Font', sans-serif")) << "so the text says what it misses";
    EXPECT_TRUE(textfonts::available(curvy::svg::familyFrom("sans-serif")));
}

TEST_F(TextIo, ATextElementIsOneLiveText) {
    const IoResult result = svg("<text id='title' x='40' y='60' transform='translate(10 5)' fill='#ff0000' opacity='.5' letter-spacing='2' "
                                "text-anchor='middle' font-weight='bold' font-style='italic' font-size='20' font-family=\"'" + font_ + "', serif\">\n"
                                "   Hello  <!-- no --> big\n world </text>");
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
    const std::vector<NodeRef> found = doc_.texts();
    ASSERT_EQ(1u, found.size());
    EXPECT_EQ("title", doc_.node(found[0]).name());
    EXPECT_FLOAT_EQ(10.0f, doc_.node(found[0]).getFloat("tx"));
    EXPECT_FLOAT_EQ(0.5f, doc_.node(found[0]).getFloat("opacity"));
    const jitnodes::Node& text = *texts()[0];
    EXPECT_EQ("Hello big world", text.getString("text"));
    EXPECT_EQ(font_, text.getString("font"));
    EXPECT_FLOAT_EQ(20.0f, text.getFloat("size"));
    EXPECT_FLOAT_EQ(40.0f, text.getFloat("x"));
    EXPECT_FLOAT_EQ(60.0f, text.getFloat("y"));
    EXPECT_FLOAT_EQ(1.0f, text.getFloat("bold"));
    EXPECT_FLOAT_EQ(1.0f, text.getFloat("italic"));
    EXPECT_FLOAT_EQ(1.0f, text.getFloat("align"));
    EXPECT_FLOAT_EQ(100.0f, text.getFloat("tracking"));
    EXPECT_FALSE(drawn(doc_).empty());
}

TEST_F(TextIo, LinesBecomeOneTextAndLooksOneEach) {
    const IoResult result = svg("<text x='40' y='60' font-size='20'><tspan x='40' y='60'>First</tspan>\n<tspan x='40' dy='30'>second</tspan>"
                                "<tspan x='40' dy='1.5em'>third</tspan><tspan x='40' dy='3em'>fifth</tspan></text>"
                                "<g id='mixed'><text id='m' x='10' y='200' font-size='20'>Plain <tspan font-weight='bold' fill='blue'>bold</tspan> after</text></g>");
    ASSERT_TRUE(result.ok) << result.problem;
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(4u, found.size());
    EXPECT_EQ("First\nsecond\nthird\n\nfifth", found[0]->getString("text"));
    EXPECT_FLOAT_EQ(1.5f, found[0]->getFloat("leading"));
    EXPECT_EQ("Plain", found[1]->getString("text"));
    EXPECT_EQ("bold", found[2]->getString("text"));
    EXPECT_EQ("after", found[3]->getString("text"));
    EXPECT_FLOAT_EQ(1.0f, found[2]->getFloat("bold"));
    EXPECT_FLOAT_EQ(10.0f, found[1]->getFloat("x"));
    EXPECT_GT(found[2]->getFloat("x"), found[1]->getFloat("x") + 40.0f) << "after the space";
    EXPECT_GT(found[3]->getFloat("x"), found[2]->getFloat("x") + 30.0f);
    const NodeRef group = doc_.parentOfScope(doc_.texts()[1].scope);
    EXPECT_EQ("m", doc_.node(group).name()) << "the element's three texts are together";
}

TEST_F(TextIo, LettersPlacedOneByOneAreKerned) {
    // Each letter 20 further than the one before it, which is wider than any of them; the last far off.
    ASSERT_TRUE(svg("<text y='60' x='40 60 80 400' font-size='20'>lilt</text><text y='90' x='40' dx='0 5' font-size='20'>AB</text>").ok);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(3u, found.size());
    EXPECT_EQ("lil", found[0]->getString("text"));
    EXPECT_EQ("t", found[1]->getString("text"));
    EXPECT_FLOAT_EQ(400.0f, found[1]->getFloat("x"));
    EXPECT_EQ("1:250", found[2]->getString("kerning"));
    const auto kerning = curvy::kerningFromText(found[0]->getString("kerning"));
    ASSERT_EQ(2u, kerning.size());
    const curvy::TextLayout layout = curvy::textLayoutOf(*found[0]);
    EXPECT_NEAR(layout.glyphs[2].x + (kerning[0].second + kerning[1].second) / 1000.0 * 20.0, 40.0, 0.05);
}

TEST_F(TextIo, AnchorsAlignARunOfLooksTogether) {
    ASSERT_TRUE(svg("<text x='300' y='60' text-anchor='end' font-size='20'>One<tspan fill='red'>Two</tspan></text>").ok);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(2u, found.size());
    const Points points = drawn(doc_);
    const auto last = std::max_element(points.begin(), points.end(), [](const BLPoint& a, const BLPoint& b) { return a.x < b.x; });
    EXPECT_NEAR(300.0, last->x, 2.0);
    EXPECT_LT(found[0]->getFloat("x"), found[1]->getFloat("x"));
    EXPECT_FLOAT_EQ(0.0f, found[0]->getFloat("align"));
}

TEST_F(TextIo, ATextPathRunsOnTheDrawnCurveOrOneOfItsOwn) {
    const IoResult result = svg("<defs><path id='hidden' d='M0 200 L300 200'/></defs>"
                                "<text font-size='20'><textPath href='#seen' startOffset='50%' text-anchor='middle'>Later</textPath></text>"
                                "<text font-size='20'><textPath xlink:href='#hidden' startOffset='30'>Own <tspan fill='red'>two</tspan></textPath></text>"
                                "<path id='seen' d='M0 100 L200 100' fill='none' stroke='black'/>"
                                "<text><textPath href='#gone'>Nothing</textPath></text>");
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(std::vector<std::string>{"1 text on a path that is missing skipped"}, result.warnings);
    const std::vector<NodeRef> found = doc_.texts();
    ASSERT_EQ(3u, found.size());
    for (const NodeRef& text : found) {
        EXPECT_TRUE(doc_.isPathText(text));
        EXPECT_TRUE(doc_.textCurveOf(text).valid());
    }
    EXPECT_EQ("seen", doc_.node(doc_.textCurveOf(found[0])).name());
    EXPECT_NEAR(50.0, texts()[0]->getFloat("pathOffset"), 0.01);
    EXPECT_NEAR(10.0, texts()[1]->getFloat("pathOffset"), 0.01);
    EXPECT_GT(texts()[2]->getFloat("pathOffset"), 20.0f);
    EXPECT_EQ(doc_.textCurveOf(found[1]), doc_.textCurveOf(found[2])) << "one curve for both";
    EXPECT_FALSE(doc_.shapeLook(doc_.textCurveOf(found[1]), SketchDocument::LookKind::Stroke).has_value()) << "it does not show";
    const std::optional<BLPoint> start = doc_.pathTextStart(found[0]);
    ASSERT_TRUE(start.has_value());
    EXPECT_NEAR(100.0, start->y, 0.01);
}

TEST_F(TextIo, WhatATextCannotSayIsCounted) {
    const IoResult result = svg("<text font-family='No Such Font' x='1' y='20'>a</text><text x='1' y='40' rotate='10 20'>ab</text>"
                                "<text x='1' y='60' text-decoration='underline'>c</text><text x='1' y='80' writing-mode='tb'>d</text>"
                                "<text display='none' x='1' y='90'>e</text><text>  </text><flowRoot/>");
    ASSERT_TRUE(result.ok);
    EXPECT_EQ((std::vector<std::string>{"1 text in a font that is not installed shown in a substitute", "1 text with letters turned one by one kept straight",
                                        "1 vertical text written across", "1 underlined or struck text drawn without the line",
                                        "1 flowed text (<flowRoot>) skipped"}),
              result.warnings);
    EXPECT_EQ("No Such Font", texts()[0]->getString("font"));
}

TEST_F(TextIo, TextIsReadOnAWorkerThread) {
    IoResult result;
    std::thread worker([&] { result = svg("<text x='10' y='30' font-size='20'>Worker<tspan fill='red'>Bee</tspan></text>"); });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(2u, doc_.texts().size());
}

// ---- SVG export ----

TEST_F(TextIo, ExportsOutlinesUnlessAskedForText) {
    SketchDocument& document = fresh();
    add(document, "Hi", 50.0f, 80.0f, 40.0f);
    const std::string outlines = exported(document, "outlines");
    EXPECT_EQ(std::string::npos, outlines.find("<text"));
    const std::string live = exported(document, "live");
    EXPECT_NE(std::string::npos, live.find("<tspan x=\"50\" y=\"80\">Hi</tspan></text>")) << live;
    EXPECT_NE(std::string::npos, live.find("font-family=\"'" + font_ + "', "));
    EXPECT_NE(std::string::npos, live.find("font-size=\"40\""));
    EXPECT_EQ(std::string::npos, live.find("<path"));
}

TEST_F(TextIo, LiveTextComesBackAsItWas) {
    const std::pair<const char*, std::function<void(SketchDocument&)>> cases[] = {
        {"lines", [this](SketchDocument& d) { add(d, "One  two\nthree & <four>", 50.0f, 80.0f, 40.0f); }},
        {"styled", [this](SketchDocument& d) {
             const NodeRef text = add(d, "Styled AVA", 150.0f, 80.0f, 30.0f);
             d.setTextFloats({text}, {{"bold", 1.0f}, {"italic", 1.0f}, {"tracking", 50.0f}, {"align", 1.0f}, {"baseline", 6.0f}, {"autoKern", 0.0f}}, "Set");
             d.setTextKerning(text, {{1, 80.0}, {8, -60.0}});
         }},
        {"moved", [this](SketchDocument& d) {
             const NodeRef text = add(d, "Turned", 50.0f, 80.0f, 30.0f);
             d.setGraphFloats(text, {{"rot", 30.0f}, {"sx", 1.5f}, {"tx", 60.0f}}, "Move");
             const NodeRef local = d.addLocalTransform(d.textNodeOf(text));
             d.setGraphFloats(local, {{"tx", 12.0f}}, "Move");
         }},
        {"box", [this](SketchDocument& d) {
             const NodeRef text = add(d, "Words that wrap in a box of their own, and more", 40.0f, 30.0f, 20.0f, BLSize(160.0, 200.0));
             d.setTextFloats({text}, {{"align", 2.0f}}, "Set");
         }},
        {"justified", [this](SketchDocument& d) {
             const NodeRef text = add(d, "Words that wrap in a box of their own, and more", 40.0f, 30.0f, 20.0f, BLSize(160.0, 200.0));
             d.setTextFloats({text}, {{"align", 3.0f}}, "Set");
         }},
        {"curve", [this](SketchDocument& d) {
             SketchDocument::PathLook line;
             line.hasFill = false;
             line.hasStroke = false;
             const NodeRef curve = d.itemOf(d.addPath(layer_, {{20, 200}, {120, 50}, {250, 50}, {380, 200}}, false, true, line));
             d.putTextOnPath(add(d, "Along a curve", 0.0f, 0.0f, 24.0f), {curve, 10.0f, true});
         }}};
    for (const auto& [name, build] : cases) {
        for (const char* structure : {"layers", "flat"}) {
            SCOPED_TRACE(std::string(name) + " " + structure);
            SketchDocument& document = fresh();
            build(document);
            std::vector<std::string> warnings;
            const std::string text = exported(document, "live", &warnings, structure);
            EXPECT_TRUE(warnings.empty()) << warnings.front();
            EXPECT_NE(std::string::npos, text.find("<text"));
            SketchDocument& back = *owner_.make<SketchDocument>();
            TaskProgress progress;
            const IoResult read = svg_.read(text, back, FormatOptions(), progress);
            ASSERT_TRUE(read.ok) << read.problem;
            EXPECT_TRUE(read.warnings.empty()) << read.warnings.front();
            EXPECT_FALSE(back.texts().empty());
            expectSame(drawn(document), drawn(back), 0.25, name);
        }
    }
}

TEST_F(TextIo, LettersChangedOneByOneAreWrittenAsOutlines) {
    SketchDocument& document = fresh();
    const NodeRef text = add(document, "HHH", 50.0f, 80.0f, 40.0f);
    add(document, "Kept", 50.0f, 180.0f, 40.0f);
    jitnodes::Network& chain = *document.node(text).childNetwork();
    const NodeRef inner = document.textNodeOf(text);
    const jitnodes::NodeId glyphs = document.outlineNodeOf(inner).id;
    const jitnodes::NodeId wrangle = chain.addNode("wrangle", "wave");
    chain.node(wrangle).setString("code", "shift = character == 1 ? 7 : shift;");
    chain.connect(inner.id, wrangle);
    chain.connect(wrangle, glyphs);
    std::vector<std::string> warnings;
    const std::string out = exported(document, "live", &warnings);
    EXPECT_EQ(std::vector<std::string>{"1 text with letters changed one by one written as outlines"}, warnings);
    EXPECT_NE(std::string::npos, out.find("Kept</tspan>"));
    EXPECT_NE(std::string::npos, out.find("<path"));
    EXPECT_EQ(std::string::npos, out.find("HHH"));
}

// ---- PDF import ----

namespace {

    class PdfText : public TextIo {
    protected:
        // A line of Arial text at (x, y) from the bottom left, `width` wide by its spaces, or as wide as it comes.
        static std::string lineAt(const std::string& text, double x, double y, double size, double width = 0.0) {
            curvy::TextStyle style;
            style.font = "Arial";
            style.size = size;
            const auto spaces = std::count(text.begin(), text.end(), ' ');
            const double more = width > 0.0 ? (width - curvy::layoutText(text, style).lines.front().width) / double(spaces) : 0.0;
            char head[160];
            std::snprintf(head, sizeof(head), "/F1 %.6g Tf %.6g Tw 1 0 0 1 %.6g %.6g Tm (", size, more, x, y);
            return head + text + ") Tj ";
        }

        static double widthOf(const std::string& text, double size) {
            curvy::TextStyle style;
            style.font = "Arial";
            style.size = size;
            return curvy::layoutText(text, style).lines.front().width;
        }

        std::vector<std::string> said() {
            std::vector<std::string> all;
            for (const jitnodes::Node* text : texts()) {
                all.push_back(text->getString("text"));
            }
            return all;
        }

        const char* paragraphs_ = nullptr;

        IoResult pdf(const std::string& content, const std::string& font, const char* text = nullptr, TaskProgress* given = nullptr) {
            std::string data = "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                               "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 600 300] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >> endobj\n"
                               "4 0 obj << /Length " + std::to_string(content.size()) + " >> stream\n" + content + "\nendstream endobj\n"
                               "5 0 obj << /Type /Font " + font + " >> endobj\ntrailer << /Root 1 0 R >>\n";
            FormatOptions options;
            if (text != nullptr) {
                options.set("text", std::string(text));
            }
            if (paragraphs_ != nullptr) {
                options.set("paragraphs", std::string(paragraphs_));
            }
            TaskProgress progress;
            doc_.newBlank("Page", 600.0f, 300.0f);
            return pdf_.read(data, doc_, options, given != nullptr ? *given : progress);
        }
    };

    const char* const helvetica = "/Subtype /Type1 /BaseFont /Helvetica";

}

TEST_F(PdfText, TextInAFontThatIsHereIsLive) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    const IoResult result = pdf("BT /F1 20 Tf 1 0 0 rg 50 200 Td (Hello) Tj [( wor) -100 (ld)] TJ 0 -50 Td (Next) Tj ET", helvetica);
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(2u, found.size());
    EXPECT_EQ("Hello world", found[0]->getString("text")) << "one text for the line";
    EXPECT_EQ("Arial", found[0]->getString("font"));
    EXPECT_FLOAT_EQ(20.0f, found[0]->getFloat("size"));
    EXPECT_FLOAT_EQ(50.0f, found[0]->getFloat("x"));
    EXPECT_FLOAT_EQ(100.0f, found[0]->getFloat("y"));
    EXPECT_EQ("9:100", found[0]->getString("kerning"));
    EXPECT_EQ("Next", found[1]->getString("text"));
    EXPECT_FLOAT_EQ(150.0f, found[1]->getFloat("y"));
    const auto red = doc_.shapeColor(doc_.textNodeOf(doc_.texts()[0]), SketchDocument::LookKind::Fill);
    ASSERT_TRUE(red.has_value());
    EXPECT_FLOAT_EQ(1.0f, red->r);
}

TEST_F(PdfText, LinesOfAParagraphAreOneText) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    using All = std::vector<std::string>;
    const std::string left = lineAt("One line", 50, 200, 20) + lineAt("another", 50, 176, 20) + lineAt("the end", 50, 152, 20);
    ASSERT_TRUE(pdf("BT " + left + "ET", helvetica).ok);
    EXPECT_EQ((All{"One line\nanother\nthe end"}), said());
    const jitnodes::Node& text = *texts().front();
    EXPECT_FLOAT_EQ(1.2f, text.getFloat("leading"));
    EXPECT_FLOAT_EQ(0.0f, text.getFloat("align"));
    EXPECT_FLOAT_EQ(50.0f, text.getFloat("x"));
    EXPECT_FLOAT_EQ(100.0f, text.getFloat("y"));

    paragraphs_ = "off";
    ASSERT_TRUE(pdf("BT " + left + "ET", helvetica).ok);
    EXPECT_EQ((All{"One line", "another", "the end"}), said());
    paragraphs_ = nullptr;

    // A heading in another size, an uneven step, an object between and another colour each start a text.
    ASSERT_TRUE(pdf("BT " + lineAt("Heading", 50, 250, 30) + left + "ET", helvetica).ok);
    EXPECT_EQ((All{"Heading", "One line\nanother\nthe end"}), said());
    ASSERT_TRUE(pdf("BT " + left + lineAt("apart", 50, 120, 20) + lineAt("too", 50, 96, 20) + "ET", helvetica).ok);
    EXPECT_EQ((All{"One line\nanother\nthe end", "apart\ntoo"}), said());
    ASSERT_TRUE(pdf("BT " + lineAt("One", 50, 200, 20) + "ET 50 190 100 1 re f BT " + lineAt("two", 50, 176, 20) + "ET", helvetica).ok);
    EXPECT_EQ((All{"One", "two"}), said());
    ASSERT_TRUE(pdf("BT " + lineAt("One", 50, 200, 20) + "1 0 0 rg " + lineAt("two", 50, 176, 20) + "ET", helvetica).ok);
    EXPECT_EQ((All{"One", "two"}), said());

    // A heading in the same size further up is left alone; so is an indented first line.
    ASSERT_TRUE(pdf("BT " + lineAt("Heading", 50, 236, 20) + left + "ET", helvetica).ok);
    EXPECT_EQ((All{"Heading", "One line\nanother\nthe end"}), said());
}

TEST_F(PdfText, ColumnsAreApart) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    using All = std::vector<std::string>;
    const std::string a1 = lineAt("Left one", 50, 200, 20), a2 = lineAt("left two", 50, 176, 20);
    const std::string b1 = lineAt("Right one", 300, 200, 20), b2 = lineAt("right two", 300, 176, 20);
    ASSERT_TRUE(pdf("BT " + a1 + a2 + b1 + b2 + "ET", helvetica).ok);
    EXPECT_EQ((All{"Left one\nleft two", "Right one\nright two"}), said());
    ASSERT_TRUE(pdf("BT " + a1 + b1 + a2 + b2 + "ET", helvetica).ok);
    EXPECT_EQ((All{"Left one", "Right one", "left two", "right two"}), said()) << "row by row, nothing is consecutive";
}

TEST_F(PdfText, CentredAndRightAlignedParagraphsStayInPlace) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    const std::vector<std::string> lines{"Lines", "paragraph of", "three"};
    for (const double align : {0.5, 1.0}) {
        std::string content = "BT ";
        for (std::size_t i = 0; i < lines.size(); ++i) {
            content += lineAt(lines[i], 300.0 - align * widthOf(lines[i], 20), 200.0 - 24.0 * double(i), 20);
        }
        ASSERT_TRUE(pdf(content + "ET", helvetica).ok);
        ASSERT_EQ((std::vector<std::string>{"Lines\nparagraph of\nthree"}), said());
        const jitnodes::Node& text = *texts().front();
        EXPECT_FLOAT_EQ(float(align * 2.0), text.getFloat("align"));
        EXPECT_NEAR(300.0f, text.getFloat("x"), 0.01f);
        const curvy::TextLayout layout = curvy::textLayoutOf(text);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            EXPECT_NEAR(300.0 - align * widthOf(lines[i], 20), text.getFloat("x") + layout.lines[i].left, 0.05) << i;
        }
    }
}

TEST_F(PdfText, AJustifiedParagraphIsWrappedInABox) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    const std::vector<std::string> lines{"The quick brown fox jumps", "over the lazy dog, and then", "it rests."};
    const double width = widthOf(lines[1], 20) + 4.0;
    ASSERT_LT(widthOf(lines[0], 20), width);
    ASSERT_GT(widthOf(lines[0] + " over", 20), width);
    const auto content = [&](const std::vector<std::string>& all) {
        return "BT " + lineAt(all[0], 50, 200, 20, width) + lineAt(all[1], 50, 176, 20, width) + lineAt(all[2], 50, 152, 20) + "ET";
    };
    ASSERT_TRUE(pdf(content(lines), helvetica).ok);
    ASSERT_EQ((std::vector<std::string>{"The quick brown fox jumps over the lazy dog, and then it rests."}), said());
    const jitnodes::Node& text = *texts().front();
    EXPECT_FLOAT_EQ(3.0f, text.getFloat("align"));
    EXPECT_FLOAT_EQ(1.0f, text.getFloat("kind"));
    EXPECT_EQ("", text.getString("kerning"));
    const curvy::TextLayout layout = curvy::textLayoutOf(text);
    ASSERT_EQ(3u, layout.lines.size());
    EXPECT_FALSE(layout.overflows());
    EXPECT_NEAR(100.0, text.getFloat("y") + layout.lines[0].baseline, 0.01);
    EXPECT_NEAR(148.0, text.getFloat("y") + layout.lines[2].baseline, 0.01);
    EXPECT_NEAR(width, layout.lines[0].width, 0.1);

    // Lines a box would not end where the file does keep their ends, and their letters by kerning.
    const std::vector<std::string> cut{"The quick brown fox", "over the lazy dog, and then", "it rests."};
    ASSERT_TRUE(pdf(content(cut), helvetica).ok);
    ASSERT_EQ((std::vector<std::string>{"The quick brown fox\nover the lazy dog, and then\nit rests."}), said());
    EXPECT_FLOAT_EQ(0.0f, texts().front()->getFloat("kind"));
    EXPECT_NE("", texts().front()->getString("kerning"));
}

TEST_F(PdfText, KerningIsOnTheRightLettersOfAParagraph) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    ASSERT_TRUE(pdf("BT /F1 20 Tf 50 200 Td (First) Tj 0 -24 Td [(wor) -100 (ld)] TJ 0 -24 Td [(a) -200 (b)] TJ ET", helvetica).ok);
    ASSERT_EQ((std::vector<std::string>{"First\nworld\nab"}), said());
    const jitnodes::Node& text = *texts().front();
    const curvy::KerningOverrides kerning = curvy::kerningFromText(text.getString("kerning"));
    EXPECT_DOUBLE_EQ(100.0, curvy::kerningAt(kerning, 9)) << "before the l of world";
    EXPECT_NE(0.0, curvy::kerningAt(kerning, 13)) << "before the b";
    EXPECT_EQ(2u, kerning.size());
}

TEST_F(PdfText, StylesMatricesAndSpacingAreKept) {
    if (!textfonts::available("Times New Roman")) {
        GTEST_SKIP() << "no Times New Roman";
    }
    ASSERT_TRUE(pdf("BT /F1 10 Tf 1 Tc 0 2 -2 0 300 100 Tm (Up) Tj ET", "/Subtype /TrueType /BaseFont /ABCDEF+TimesNewRomanPS-BoldItalicMT").ok);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(1u, found.size());
    EXPECT_EQ("Times New Roman", found[0]->getString("font"));
    EXPECT_FLOAT_EQ(1.0f, found[0]->getFloat("bold"));
    EXPECT_FLOAT_EQ(1.0f, found[0]->getFloat("italic"));
    EXPECT_FLOAT_EQ(20.0f, found[0]->getFloat("size"));
    EXPECT_NEAR(100.0f, found[0]->getFloat("tracking"), 0.01f);
    const jitnodes::Node& holder = doc_.node(doc_.texts()[0]);
    EXPECT_NEAR(-90.0f, holder.getFloat("rot"), 0.01f);
    EXPECT_NEAR(300.0f, holder.getFloat("tx"), 0.01f);
    EXPECT_NEAR(200.0f, holder.getFloat("ty"), 0.01f);
}

TEST_F(PdfText, LettersSpacedEvenlyAreTracked) {
    if (!textfonts::available("Arial")) {
        GTEST_SKIP() << "no Arial";
    }
    ASSERT_TRUE(pdf("BT /F1 20 Tf 50 200 Td [(H) -150 (H) -150 (H) -150 (H) -150 (H) -500 (H)] TJ ET", helvetica).ok);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(1u, found.size());
    EXPECT_EQ("HHHHH H", found[0]->getString("text"));
    EXPECT_NEAR(150.0f, found[0]->getFloat("tracking"), 1.0f);
}

TEST_F(PdfText, AMissingFontIsNamedAndItsLineKeepsItsLength) {
    const std::string font = "/Subtype /TrueType /BaseFont /NoSuchFont /FirstChar 65 /LastChar 67 /Widths [900 900 900] /Encoding /WinAnsiEncoding";
    const IoResult result = pdf("BT /F1 20 Tf 50 200 Td (ABC) Tj ET", font);
    ASSERT_TRUE(result.ok);
    EXPECT_EQ(std::vector<std::string>{"1 line of text in a font that is not installed, shown in a substitute"}, result.warnings);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(1u, found.size());
    EXPECT_EQ("No Such Font", found[0]->getString("font"));
    EXPECT_NEAR(36.0, curvy::textLayoutOf(*found[0]).glyphs[2].x, 0.01) << "where the file has the third letter";
    EXPECT_EQ(std::vector<std::string>{"No Such Font"}, doc_.missingFonts());
}

TEST_F(PdfText, TextIsReadOnAWorkerThreadAndACancelStopsIt) {
    std::string content = "BT /F1 20 Tf 50 200 Td ";
    for (int i = 0; i < 2000; ++i) {
        content += "0 -1 Td (Line) Tj ";
    }
    IoResult result;
    std::thread worker([&] { result = pdf("BT /F1 20 Tf 50 200 Td (Worker) Tj ET", helvetica); });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(1u, doc_.texts().size());
    TaskProgress progress;
    progress.cancel();
    EXPECT_THROW(pdf(content + "ET", helvetica, nullptr, &progress), curvy::TaskCancelled);
}

TEST_F(PdfText, SpacesLeftOutOfTheFileAreWritten) {
    const std::string font = "/Subtype /TrueType /BaseFont /NoSuchFont /FirstChar 65 /LastChar 67 /Widths [900 900 900] /Encoding /WinAnsiEncoding";
    ASSERT_TRUE(pdf("BT /F1 20 Tf 50 200 Td [(AB) -300 (C)] TJ 1 0 0 1 120 200 Tm (A) Tj 1 0 0 1 300 200 Tm (B) Tj ET", font).ok);
    const std::vector<jitnodes::Node*> found = texts();
    ASSERT_EQ(2u, found.size());
    EXPECT_EQ("AB C A", found[0]->getString("text"));
    EXPECT_EQ("B", found[1]->getString("text")) << "too far off for the same line";
}

TEST_F(PdfText, WhatCannotBeLiveIsOutlinesOrLeftOut) {
    IoResult result = pdf("BT /F1 20 Tf 50 200 Td (ABC) Tj ET", "/Subtype /Type1 /BaseFont /Symbol");
    ASSERT_TRUE(result.ok);
    EXPECT_EQ(std::vector<std::string>{"1 run of text whose characters the file does not tell, left out"}, result.warnings);
    result = pdf("BT /F1 20 Tf 50 200 Td (ABC) Tj ET", helvetica, "outlines");
    ASSERT_TRUE(result.ok);
    EXPECT_EQ(std::vector<std::string>{"1 run of text in a font the file does not embed, left out"}, result.warnings);
    EXPECT_TRUE(doc_.texts().empty());
}
