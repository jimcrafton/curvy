#include "curvy/document/artworkpainter.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/pdf/pdfobjects.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <blend2d/blend2d.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

// IO-6 (docs/io-plan.md): the PDF writer. Round trips export a document, read the PDF into a new one and compare the two pages as painted.

using curvy::ArtworkPainter;
using curvy::FormatOptions;
using curvy::IoResult;
using curvy::NodeRef;
using curvy::PdfFormat;
using curvy::SketchDocument;
using curvy::TaskProgress;
using curvy::pdf::Object;

namespace {

    using Lines = std::vector<std::string>;

    // The page at `frame` as the canvas paints it, two pixels to the point, over `paper`.
    BLImage painted(SketchDocument& document, long long frame, BLRgba32 paper) {
        curvy::PageCopy copy(document);
        const curvy::CookedPage page = copy.cookAt(frame);
        const BLRect& sheet = page.artboard.rect;
        BLImage image(int(std::ceil(sheet.w * 2.0)), int(std::ceil(sheet.h * 2.0)), BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.fill_all(paper);
        if (page.geometry) {
            ArtworkPainter::paint(ctx, *page.geometry, sheet, -sheet.x * 2.0, -sheet.y * 2.0, 2.0, page.effects);
        }
        ctx.end();
        return image;
    }

    // The pixels a channel of which differs by more than `tolerance`; -1 when the sizes differ.
    int differentPixels(const BLImage& a, const BLImage& b, int tolerance) {
        BLImageData left, right;
        if (a.get_data(&left) != BL_SUCCESS || b.get_data(&right) != BL_SUCCESS || left.size.w != right.size.w || left.size.h != right.size.h) {
            return -1;
        }
        int count = 0;
        for (int y = 0; y < left.size.h; ++y) {
            const auto* p = static_cast<const std::uint8_t*>(left.pixel_data) + std::ptrdiff_t(y) * left.stride;
            const auto* q = static_cast<const std::uint8_t*>(right.pixel_data) + std::ptrdiff_t(y) * right.stride;
            for (int x = 0; x < left.size.w; ++x) {
                bool same = true;
                for (int c = 0; c < 4; ++c) {
                    same = same && std::abs(int(p[x * 4 + c]) - int(q[x * 4 + c])) <= tolerance;
                }
                count += same ? 0 : 1;
            }
        }
        return count;
    }

    class PdfExport : public ::testing::Test {
    protected:
        // Writes `document` on a worker thread with the document locked for the write, as the editor does.
        IoResult exportOf(SketchDocument& document, std::string& pdf, const FormatOptions& options = FormatOptions()) {
            IoResult result;
            std::thread worker([&]() {
                document.runLocked([&](const SketchDocument& locked) { result = format_.write(locked, options, pdf, progress_); });
            });
            worker.join();
            EXPECT_FALSE(document.isLocked());
            return result;
        }

        IoResult importInto(SketchDocument& document, const std::string& pdf) {
            TaskProgress progress;
            return format_.read(pdf, document, FormatOptions(), progress);
        }

        void roundTrip(SketchDocument& source, const std::string& what, long long frame = 0, int tolerance = 3) {
            FormatOptions options;
            options.set("frame", int(frame));
            std::string pdf;
            const IoResult written = exportOf(source, pdf, options);
            ASSERT_TRUE(written.ok) << what << ": " << written.problem;
            EXPECT_EQ(Lines(), written.warnings) << what;
            TestOwner owner;
            SketchDocument& back = *owner.make<SketchDocument>();
            const IoResult read = importInto(back, pdf);
            ASSERT_TRUE(read.ok) << what << ": " << read.problem;
            EXPECT_EQ(Lines(), read.warnings) << what;
            EXPECT_NEAR(source.pageWidth(), back.pageWidth(), 0.01) << what;
            EXPECT_NEAR(source.pageHeight(), back.pageHeight(), 0.01) << what;

            const BLRgba32 paper(0xFFFFFFFFu);
            const BLImage expected = painted(source, frame, paper);
            BLImage blank(expected.width(), expected.height(), BL_FORMAT_PRGB32);
            BLContext ctx(blank);
            ctx.fill_all(paper);
            ctx.end();
            EXPECT_GT(differentPixels(expected, blank, 3), 100) << what << ": something is drawn";
            EXPECT_EQ(0, differentPixels(expected, painted(back, 0, paper), tolerance)) << what;
        }

        // Every decoded stream of `pdf` whose dictionary has `key` as the name `value` (every one with an empty `key`).
        Lines streamsOf(const std::string& pdf, const std::string& key = "", const std::string& value = "") {
            curvy::pdf::File file;
            TaskProgress progress;
            EXPECT_TRUE(file.load(pdf, progress)) << file.problem();
            Lines found;
            for (const auto& entry : file.objects()) {
                Object ref;
                ref.type = Object::Ref;
                ref.n = entry.first;
                std::string data, rest;
                if ((key.empty() || file.get(entry.second, key).isName(value.c_str())) && file.streamOf(ref, data, rest)) {
                    found.push_back(data);
                }
            }
            return found;
        }

        // Layer Art with a group Pair (moved, turned, half opacity, Multiply) of a stretched, stroked rect and an ellipse; layer Motion with a
        // see-through star that moves between 0 and 1 s.
        void buildDocument(SketchDocument& document) {
            document.newBlank("Export", 400.0f, 300.0f);
            SketchDocument::PathLook look;
            look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
            SketchDocument::PathLook stroked = look;
            stroked.hasStroke = true;
            stroked.stroke = newui::Color(0.9f, 0.1f, 0.1f, 0.6f);
            stroked.strokeWidth = 6.0f;
            const NodeRef art = document.addLayer("Art");
            const NodeRef pair = document.addGroup(art, "Pair");
            const NodeRef rect = document.itemOf(document.addShape(pair, "rect", {}, stroked, "box"));
            document.setGraphFloats(rect, {{"tx", 20.0f}, {"sx", 2.0f}}, "Stretch");
            document.addShape(pair, "ellipse", {}, look, "dot");
            document.setGraphFloats(pair, {{"tx", 120.0f}, {"ty", 80.0f}, {"rot", 20.0f}}, "Move");
            document.setGraphParam(pair, "opacity", 0.5f);
            document.setGraphParam(pair, "blend", 1.0f);

            const NodeRef motion = document.addLayer("Motion");
            look.fill = newui::Color(0.1f, 0.7f, 0.3f, 0.8f);
            const NodeRef star = document.itemOf(document.addShape(motion, "star", {}, look, "spark"));
            document.setAutoKey(true);
            document.setTime(0.0);
            document.setGraphParam(star, "tx", 140.0f);
            document.setTime(1.0);
            document.setGraphParam(star, "tx", 260.0f);
            document.setTime(0.0);
        }

        PdfFormat format_;
        TaskProgress progress_;
        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
    };

}

TEST_F(PdfExport, InstancesOfASymbolAreWrittenAsTheArtworkTheyDraw) {
    TestOwner owner;
    SketchDocument& document = *owner.make<SketchDocument>();
    document.newBlank("Symbols", 300.0f, 200.0f);
    const NodeRef layer = document.addLayer();
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
    const NodeRef first = document.addShape(layer, "rect", {}, look, "box");
    const NodeRef second = document.addCircle(layer, 60, 90, 20, look.fill);
    document.makeSymbol({first, second});
    const NodeRef placed = document.addInstance(document.symbols().at(0), layer, 200, 100);
    document.setObjectTransform(placed, {{"rot", 30.0f}});
    document.setGraphParam(placed, "opacity", 0.5f);
    roundTrip(document, "symbols");
}

TEST_F(PdfExport, InstancesAtOneTimeShareOneFormAndTheFileIsSmaller) {
    SketchDocument& document = document_;
    document.newBlank("Symbols", 400.0f, 300.0f);
    const NodeRef layer = document.addLayer();
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.2f, 0.4f, 0.8f, 1.0f);
    look.hasStroke = true;
    look.stroke = newui::Color(0.9f, 0.1f, 0.1f, 0.6f);
    look.strokeWidth = 2.0f;
    std::vector<NodeRef> parts;
    for (int i = 0; i < 6; ++i) {
        parts.push_back(document.itemOf(document.addShape(layer, "star", {}, look, "spark")));
        document.setGraphFloats(parts.back(), {{"tx", 30.0f + 3.0f * float(i)}, {"ty", 40.0f}, {"rot", 11.0f * float(i)}, {"sx", 0.2f}, {"sy", 0.2f}}, "Place");
    }
    const NodeRef first = document.makeSymbol(parts, "Sparks");
    const NodeRef symbol = document.definitionOf(first);
    document.setGraphParam(document.itemsOf(symbol).at(5), "opacity", 0.5f);
    const NodeRef mover = document.itemsOf(symbol).at(0);
    const float at = document.node(mover).getFloat("tx");
    document.node(mover).setKeyframes("tx", {jitnodes::Keyframe{0.0, at, jitnodes::KeyInterp::linear}, jitnodes::Keyframe{1.0, at + 24.0f, jitnodes::KeyInterp::linear}});
    document.networkOf(mover.scope).markDirty(mover.id);
    for (int i = 1; i < 12; ++i) {
        const NodeRef made = document.addInstance(symbol, layer, 40.0f + 90.0f * float(i % 4), 50.0f + 90.0f * float(i / 4));
        document.setObjectTransform(made, {{"rot", 25.0f * float(i)}});
    }
    const int rounded = 20;   // the small stars' tips, with coordinates of a few decimals
    roundTrip(document, "one time", 0, rounded);
    const auto formsOf = [this](const std::string& pdf) {
        std::size_t forms = 0;
        for (const std::string& stream : streamsOf(pdf, "Subtype", "Form")) {
            forms += stream.find(" c\n") != std::string::npos || stream.find(" l\n") != std::string::npos ? 1 : 0;
        }
        return forms;
    };
    std::string shared, expanded;
    FormatOptions copies;
    copies.set("symbols", std::string("expand"));
    ASSERT_TRUE(exportOf(document, shared).ok);
    ASSERT_TRUE(exportOf(document, expanded, copies).ok);
    EXPECT_EQ(2u, formsOf(shared)) << "the symbol, and the faded star in it";
    EXPECT_EQ(12u, formsOf(expanded));
    EXPECT_LT(shared.size() * 2, expanded.size());
    TestOwner owner;
    SketchDocument& fromForms = *owner.make<SketchDocument>();
    SketchDocument& fromCopies = *owner.make<SketchDocument>();
    ASSERT_TRUE(importInto(fromForms, shared).ok);
    ASSERT_TRUE(importInto(fromCopies, expanded).ok);
    const BLRgba32 paper(0xFFFFFFFFu);
    EXPECT_EQ(0, differentPixels(painted(fromForms, 0, paper), painted(fromCopies, 0, paper), 3)) << "the two files look the same";
    std::printf("12 instances: %zu bytes with one form, %zu as copies\n", shared.size(), expanded.size());

    const std::vector<NodeRef> instances = document.instancesOf(symbol);
    document.setGraphParam(document.instanceNodeOf(instances.at(3)), "timeOffset", -6.0f);
    document.setGraphParam(document.instanceNodeOf(instances.at(4)), "timeOffset", -6.0f);
    roundTrip(document, "two times", 0, rounded);
    ASSERT_TRUE(exportOf(document, shared).ok);
    EXPECT_EQ(4u, formsOf(shared));
}

TEST_F(PdfExport, TheFormatOffersItsOptions) {
    Lines keys;
    for (const curvy::FormatOption& option : format_.exportOptions()) {
        keys.push_back(option.key + "=" + curvy::optionValueText(option.defaultValue));
    }
    EXPECT_EQ((Lines{"frame=-1", "artboards=", "effects=image", "pictureResolution=144", "symbols=once", "pageColor=true", "metadata=true", "includeLocation=false"}), keys);
}

TEST_F(PdfExport, ThePageLooksTheSameReadBackAtEveryFrame) {
    buildDocument(document_);
    roundTrip(document_, "frame 0", 0);
    roundTrip(document_, "half way", std::llround(document_.frameRate() / 2.0));
}

TEST_F(PdfExport, AnOpacityOnALayerAroundAGroupNestsTheTransparencyGroups) {
    buildDocument(document_);
    const NodeRef art(document_.network().findNode("Art"));
    document_.setGraphParam(art, "opacity", 0.7f);
    roundTrip(document_, "nested");
    std::string pdf;
    ASSERT_TRUE(exportOf(document_, pdf).ok);
    EXPECT_EQ(2u, streamsOf(pdf, "Subtype", "Form").size());
    EXPECT_NE(std::string::npos, pdf.find("/BM /Multiply"));
}

TEST_F(PdfExport, TheEvenOddRuleIsKept) {
    const std::string content = "0.8 0 0 rg 10 10 80 80 re 30 30 40 40 re f*";
    ASSERT_TRUE(importInto(document_, "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                                      "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
                                      "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R >> endobj\n4 0 obj << /Length " +
                                          std::to_string(content.size()) + " >>\nstream\n" + content +
                                          "\nendstream\nendobj\ntrailer << /Root 1 0 R >>\n%%EOF\n")
                    .ok);
    roundTrip(document_, "even-odd");
}

TEST_F(PdfExport, TheCrossReferenceTablePointsAtEveryObject) {
    buildDocument(document_);
    std::string pdf;
    ASSERT_TRUE(exportOf(document_, pdf).ok);
    EXPECT_EQ("%PDF-1.4\n", pdf.substr(0, 9));
    const std::size_t table = std::size_t(std::stoull(pdf.substr(pdf.rfind("startxref\n") + 10)));
    ASSERT_EQ("xref\n0 ", pdf.substr(table, 7));
    const int count = std::stoi(pdf.substr(table + 7));
    std::size_t line = pdf.find('\n', table + 7) + 1;
    for (int number = 1; number < count; ++number) {
        line += 20;   // every entry is exactly 20 bytes
        const std::size_t at = std::size_t(std::stoull(pdf.substr(line, 10)));
        const std::string head = std::to_string(number) + " 0 obj\n";
        EXPECT_EQ(head, pdf.substr(at, head.size()));
    }
    EXPECT_EQ("trailer", pdf.substr(line + 20, 7));
}

TEST_F(PdfExport, HiddenObjectsAndShapesOutsideThePageAreLeftOut) {
    buildDocument(document_);
    document_.setObjectVisible(NodeRef(document_.network().findNode("Motion")), false);
    roundTrip(document_, "hidden layer");

    document_.setGraphFloats(NodeRef(document_.network().findNode("Art")), {{"tx", 5000.0f}}, "Away");
    std::string pdf;
    const IoResult written = exportOf(document_, pdf);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ(Lines{"2 shapes outside the page left out"}, written.warnings);
}

TEST_F(PdfExport, ThreeArtboardsAreThreePagesOfTheirSizesAndComeBack) {
    document_.newBlank("Book", 100.0f, 80.0f);
    document_.addArtboard(BLRect(200.0, 0.0, 60.0, 90.0), "Wide");
    document_.addArtboard(BLRect(300.0, -50.0, 40.0, 30.0), "Small");
    SketchDocument::PathLook look;
    look.fill = newui::Color(0.8f, 0.1f, 0.1f, 1.0f);
    const NodeRef layer = document_.addLayer("Art");
    const double at[][2] = {{50, 40}, {230, 45}, {320, -35}, {1000, 1000}};
    for (const auto& place : at) {
        document_.addCircle(layer, float(place[0]), float(place[1]), 10.0f, look.fill);
    }
    std::string pdf;
    const IoResult written = exportOf(document_, pdf);
    ASSERT_TRUE(written.ok) << written.problem;
    EXPECT_EQ(Lines{"1 shape outside every artboard left out"}, written.warnings);
    EXPECT_NE(std::string::npos, pdf.find("/Count 3"));
    EXPECT_EQ(std::string::npos, pdf.find("/TrimBox")) << "no bleed";

    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    const IoResult read = importInto(back, pdf);
    ASSERT_TRUE(read.ok) << read.problem;
    EXPECT_EQ(Lines(), read.warnings);
    const std::vector<NodeRef> before = document_.artboards(), after = back.artboards();
    ASSERT_EQ(3u, after.size());
    ASSERT_EQ(3u, back.childrenOf().size()) << "a layer per page";
    for (std::size_t i = 0; i < after.size(); ++i) {
        EXPECT_NEAR(document_.artboard(before[i]).rect.w, back.artboard(after[i]).rect.w, 0.01) << i;
        EXPECT_NEAR(document_.artboard(before[i]).rect.h, back.artboard(after[i]).rect.h, 0.01) << i;
        EXPECT_EQ(1u, back.itemsOf(back.childrenOf()[i]).size()) << "each page has only its own circle " << i;
        document_.setActiveArtboard(before[i]);
        back.setActiveArtboard(after[i]);
        EXPECT_EQ(0, differentPixels(painted(document_, 0, BLRgba32(0xFFFFFFFFu)), painted(back, 0, BLRgba32(0xFFFFFFFFu)), 3)) << i;
    }
}

TEST_F(PdfExport, TheChosenArtboardsOnlyAndOneThatIsNotThereIsAProblem) {
    document_.newBlank("Book", 100.0f, 80.0f);
    document_.addArtboard(BLRect(200.0, 0.0, 60.0, 90.0));
    document_.addArtboard(BLRect(300.0, 0.0, 40.0, 30.0));
    FormatOptions options;
    options.set("artboards", std::vector<int>{1, 3});
    std::string pdf;
    ASSERT_TRUE(exportOf(document_, pdf, options).ok);
    EXPECT_NE(std::string::npos, pdf.find("/Count 2"));
    EXPECT_NE(std::string::npos, pdf.find("[0 0 40 30]"));
    EXPECT_EQ(std::string::npos, pdf.find("[0 0 60 90]"));
    options.set("artboards", std::vector<int>{2, 5});
    const IoResult refused = exportOf(document_, pdf, options);
    EXPECT_FALSE(refused.ok);
    EXPECT_EQ("there is no artboard 5 (the document has 3 artboards)", refused.problem);
}

TEST_F(PdfExport, TheBleedIsAroundThePageAndTheTrimBoxIsTheArtboard) {
    document_.newBlank("Bleed", 100.0f, 80.0f);
    document_.setArtboardBleed(document_.activeArtboard(), 9.0);
    const NodeRef layer = document_.addLayer("Art");
    document_.addCircle(layer, -5.0f, 40.0f, 3.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));   // in the bleed only
    std::string pdf;
    const IoResult written = exportOf(document_, pdf);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ(Lines(), written.warnings);
    EXPECT_NE(std::string::npos, pdf.find("/MediaBox [0 0 118 98] /BleedBox [0 0 118 98] /TrimBox [9 9 109 89]"));
}

TEST_F(PdfExport, ThePageColourIsAFillUnlessTurnedOffWhiteOrClear) {
    const std::string fill = "0 0 m";
    const auto pageFilled = [&](const FormatOptions& options) {
        std::string pdf;
        EXPECT_TRUE(exportOf(document_, pdf, options).ok);
        const Lines streams = streamsOf(pdf);
        return std::any_of(streams.begin(), streams.end(), [&](const std::string& s) { return s.find(fill) != std::string::npos; });
    };
    document_.newBlank("Colour", 100.0f, 80.0f);
    EXPECT_FALSE(pageFilled(FormatOptions())) << "white";
    document_.setPageColor(newui::Color(0.2f, 0.3f, 0.4f, 1.0f));
    EXPECT_TRUE(pageFilled(FormatOptions()));
    FormatOptions off;
    off.set("pageColor", false);
    EXPECT_FALSE(pageFilled(off));
    document_.setPageColor(newui::Color(0.2f, 0.3f, 0.4f, 0.0f));
    EXPECT_FALSE(pageFilled(FormatOptions())) << "clear";
}

TEST_F(PdfExport, MetadataIsWrittenUnlessTurnedOffAndTheLocationOnlyWhenAsked) {
    buildDocument(document_);
    document_.setMetadataText(SketchDocument::MetadataText::Title, "Tiles (& \\ <D\xC3\xB6ts>)");
    document_.setMetadataText(SketchDocument::MetadataText::Description, "A (test) page");
    document_.setMetadataText(SketchDocument::MetadataText::Licence, "https://creativecommons.org/publicdomain/zero/1.0/");
    document_.setMetadataText(SketchDocument::MetadataText::Copyright, "Nobody");
    document_.setAuthors({"Ann", "Bo"});
    document_.setKeywords({"tiles", "dots"});
    curvy::GeoLocation location;
    location.latitude = -52.5;
    location.longitude = 4.25;
    location.placeName = "Amsterdam";
    document_.setLocation(location);

    std::string pdf;
    ASSERT_TRUE(exportOf(document_, pdf).ok);
    EXPECT_EQ(std::string::npos, pdf.find("Amsterdam")) << "the location is off by default";
    EXPECT_EQ(std::string::npos, pdf.find("exif:GPS"));
    EXPECT_NE(std::string::npos, pdf.find("<xmpRights:WebStatement>https://creativecommons.org/publicdomain/zero/1.0/<"));
    EXPECT_NE(std::string::npos, pdf.find(">Nobody<"));
    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    ASSERT_TRUE(importInto(back, pdf).ok);
    EXPECT_EQ("Tiles (& \\ <D\xC3\xB6ts>)", back.metadata().title);
    EXPECT_EQ("A (test) page", back.metadata().description);
    EXPECT_EQ((Lines{"Ann", "Bo"}), back.metadata().authors);
    EXPECT_EQ((Lines{"tiles", "dots"}), back.metadata().keywords);

    FormatOptions options;
    options.set("includeLocation", true);
    ASSERT_TRUE(exportOf(document_, pdf, options).ok);
    EXPECT_NE(std::string::npos, pdf.find("<exif:GPSLatitude>52,30S</exif:GPSLatitude>"));
    EXPECT_NE(std::string::npos, pdf.find("<exif:GPSLongitude>4,15E</exif:GPSLongitude>"));
    EXPECT_NE(std::string::npos, pdf.find("Amsterdam"));

    options.set("metadata", false);
    ASSERT_TRUE(exportOf(document_, pdf, options).ok);
    EXPECT_EQ(std::string::npos, pdf.find("Amsterdam"));
    EXPECT_EQ(std::string::npos, pdf.find("/Info"));
    EXPECT_EQ(std::string::npos, pdf.find("/Metadata"));
}

TEST_F(PdfExport, SplatsAreDrawnIntoAPictureOrLeftOut) {
    const std::filesystem::path sample = std::filesystem::path(__FILE__).parent_path().parent_path() / "Resources" / "samples" / "dnaWave.curvy";
    ASSERT_TRUE(document_.load(sample.u8string())) << document_.lastError();
    std::string pdf;
    IoResult written = exportOf(document_, pdf);
    ASSERT_TRUE(written.ok);
    EXPECT_EQ(Lines{"splats, drawn as a picture"}, written.warnings);
    const Lines pictures = streamsOf(pdf, "Subtype", "Image");
    ASSERT_EQ(2u, pictures.size()) << "the mask and the colours";
    EXPECT_EQ(pictures[0].size() * 3, pictures[1].size());
    EXPECT_NE(std::string::npos, pictures[0].find_first_not_of('\0')) << "something shows";

    FormatOptions omit;
    omit.set("effects", std::string("omit"));
    written = exportOf(document_, pdf, omit);
    ASSERT_TRUE(written.ok);
    EXPECT_TRUE(streamsOf(pdf, "Subtype", "Image").empty());
    EXPECT_EQ(Lines{"splats left out"}, written.warnings);
}

TEST_F(PdfExport, AnEmptyDocumentIsAnEmptyPage) {
    document_.newBlank("Empty", 120.0f, 90.0f);
    std::string pdf;
    ASSERT_TRUE(exportOf(document_, pdf).ok);
    TaskProgress progress;
    EXPECT_NE(std::string::npos, pdf.find("/MediaBox [0 0 120 90]"));
    EXPECT_EQ(1, format_.pageCount(pdf, progress));
}

TEST_F(PdfExport, ACancelledWriteLeavesTheTextAsItWas) {
    buildDocument(document_);
    std::string pdf = "before";
    progress_.cancel();
    EXPECT_THROW(format_.write(document_, FormatOptions(), pdf, progress_), curvy::TaskCancelled);
    EXPECT_EQ("before", pdf);
}

TEST_F(PdfExport, TheRegistryWritesAPdfButNoIllustratorFile) {
    buildDocument(document_);
    curvy::FormatRegistry registry;
    curvy::addStandardFormats(registry);
    TaskProgress progress;
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "curvyPdfExportTest.pdf";
    const IoResult result = registry.exportFile(document_, path.u8string(), FormatOptions(), progress);
    ASSERT_TRUE(result.ok) << result.problem;
    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    EXPECT_TRUE(registry.importFile(path.u8string(), back, FormatOptions(), progress).ok);
    std::filesystem::remove(path);

    const std::filesystem::path illustrator = std::filesystem::temp_directory_path() / "curvyPdfExportTest.ai";
    EXPECT_FALSE(registry.exportFile(document_, illustrator.u8string(), FormatOptions(), progress).ok);
    EXPECT_FALSE(std::filesystem::exists(illustrator));
}
