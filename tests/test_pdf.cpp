#include "curvy/document/appearancenode.h"
#include "curvy/document/blendmodes.h"
#include "curvy/document/objectnode.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/fileformat.h"
#include "curvy/io/pdf/fontprogram.h"
#include "curvy/io/pdf/pdfcrypt.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/pdf/pdfobjects.h"

#include "testowner.h"

#include <jitnodes/geo/geometry.h>
#include <jitnodes/graph/network.h>

#include <gtest/gtest.h>
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

using curvy::FormatOptions;
using curvy::IoResult;
using curvy::ObjectNode;
using curvy::PdfFormat;
using curvy::SketchDocument;
using curvy::TaskProgress;
using curvy::pdf::FontProgram;
using jitnodes::Network;

namespace {

    using Lines = std::vector<std::string>;

    std::string stream(int number, const std::string& entries, const std::string& data) {
        return std::to_string(number) + " 0 obj << " + entries + " /Length " + std::to_string(data.size()) + " >>\nstream\n" + data +
               "\nendstream\nendobj\n";
    }

    // A one-page file of 100 x 100 points without a cross-reference table. The content is object 4; `objects` start at 5.
    std::string pdfOf(const std::string& content, const std::string& resources = "", const std::string& objects = "", const std::string& page = "") {
        return "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
               "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
               "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << " +
               resources + " >> " + page + " >> endobj\n" + stream(4, "", content) + objects + "trailer << /Root 1 0 R >>\n%%EOF\n";
    }

    // Three pages with a square at x = 10, 20 and 30; the last page is larger.
    std::string threePages() {
        std::string pdf = "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                          "2 0 obj << /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 100 100] >> endobj\n";
        for (int i = 0; i < 3; ++i) {
            pdf += std::to_string(3 + i) + " 0 obj << /Type /Page /Parent 2 0 R /Contents " + std::to_string(6 + i) + " 0 R " +
                   (i == 2 ? "/MediaBox [0 0 200 300] " : "") + ">> endobj\n";
            pdf += stream(6 + i, "", std::to_string(10 * (i + 1)) + " 0 20 20 re f");
        }
        return pdf + "trailer << /Root 1 0 R >>\n%%EOF\n";
    }

    std::string deflated(const std::string& data) {
        z_stream z = {};
        z.zalloc = [](voidpf, uInt items, uInt size) -> voidpf { return std::calloc(items, size); };
        z.zfree = [](voidpf, voidpf address) { std::free(address); };
        EXPECT_EQ(Z_OK, deflateInit(&z, 9));
        std::string out(data.size() + 1000, '\0');
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
        z.avail_in = uInt(data.size());
        z.next_out = reinterpret_cast<Bytef*>(&out[0]);
        z.avail_out = uInt(out.size());
        EXPECT_EQ(Z_STREAM_END, deflate(&z, Z_FINISH));
        out.resize(out.size() - z.avail_out);
        deflateEnd(&z);
        return out;
    }

    // LZW with codes of 9 bits only: a clear code often enough that they never grow.
    std::string lzwed(const std::string& data) {
        std::vector<int> codes;
        for (std::size_t i = 0; i < data.size(); ++i) {
            if (i % 200 == 0) {
                codes.push_back(256);
            }
            codes.push_back((unsigned char)data[i]);
        }
        codes.push_back(257);
        std::string out;
        std::uint32_t bits = 0;
        int held = 0;
        for (const int code : codes) {
            bits = (bits << 9) | std::uint32_t(code);
            held += 9;
            while (held >= 8) {
                held -= 8;
                out += char((bits >> held) & 255u);
            }
        }
        out += char((bits << (8 - held)) & 255u);
        return out;
    }

    std::string hexOf(const std::string& bytes) {
        static const char* digits = "0123456789abcdef";
        std::string out;
        for (const unsigned char c : bytes) {
            out += digits[c >> 4];
            out += digits[c & 15];
        }
        return out;
    }

    std::string bytesOfHex(const std::string& hex) {
        std::string out;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            out += char(std::stoi(hex.substr(i, 2), nullptr, 16));
        }
        return out;
    }

    // A one-page file whose content is encrypted with RC4 under the empty user password (revision 3, 128 bit), the way a writer would.
    std::string encryptedPdf(const std::string& content, bool wantsPassword) {
        using curvy::pdf::md5;
        using curvy::pdf::rc4;
        const std::string padding = bytesOfHex("28bf4e5e4e758a4164004e56fffa01082e2e00b6d0683e802f0ca9fe6453697a");
        const std::string owner(32, 'O'), id = "0123456789abcdef", permissions = bytesOfHex("fcffffff");
        std::string key = md5(padding + owner + permissions + id);
        for (int i = 0; i < 50; ++i) {
            key = md5(key);
        }
        std::string user = rc4(key, md5(padding + id));
        for (int i = 1; i <= 19; ++i) {
            std::string stepped = key;
            for (char& c : stepped) {
                c = char(std::uint8_t(c) ^ i);
            }
            user = rc4(stepped, user);
        }
        user += std::string(16, '\0');
        if (wantsPassword) {
            user[0] = char(user[0] ^ 0x55);
        }
        const std::string cipher = rc4(md5(key + std::string("\x04\x00\x00\x00\x00", 5)), content);
        return "%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
               "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >> endobj\n"
               "3 0 obj << /Type /Page /Parent 2 0 R /Contents 4 0 R >> endobj\n" +
               stream(4, "", cipher) + "5 0 obj << /Filter /Standard /V 2 /R 3 /Length 128 /P -4 /O <" + hexOf(owner) + "> /U <" + hexOf(user) +
               "> >> endobj\ntrailer << /Root 1 0 R /Encrypt 5 0 R /ID [<" + hexOf(id) + "> <" + hexOf(id) + ">] >>\n%%EOF\n";
    }

    void be16(std::string& s, unsigned v) {
        s += char((v >> 8) & 255);
        s += char(v & 255);
    }
    void be32(std::string& s, unsigned v) {
        be16(s, v >> 16);
        be16(s, v & 0xFFFF);
    }

    // A TrueType font of two glyphs: .notdef (empty) and a 500 x 700 box that 'A' maps to, on a 1000 unit em.
    std::string tinyTrueType() {
        std::string head(54, '\0');
        head[18] = char(1000 >> 8);   // unitsPerEm
        head[19] = char(1000 & 255);
        std::string maxp(6, '\0');
        maxp[5] = 2;
        std::string glyf;
        for (const unsigned v : {1, 0, 0, 500, 700, 3, 0}) {   // one contour, its box, its last point, no instructions
            be16(glyf, v);
        }
        glyf += std::string(4, char(1));   // all on the curve, 16-bit deltas
        for (const int delta : {0, 500, 0, -500, 0, 0, 700, 0}) {
            be16(glyf, unsigned(delta) & 0xFFFF);
        }
        std::string loca;
        for (const unsigned v : {0u, 0u, unsigned(glyf.size() / 2)}) {
            be16(loca, v);
        }
        std::string cmap;
        for (const unsigned v : {0, 1, 3, 1, 0, 12, 4, 32, 0, 4, 4, 1, 0, 65, 0xFFFF, 0, 65, 0xFFFF, (1 - 65) & 0xFFFF, 1, 0, 0}) {
            be16(cmap, v);
        }
        const std::pair<const char*, std::string> tables[] = {{"cmap", cmap}, {"glyf", glyf}, {"head", head}, {"loca", loca}, {"maxp", maxp}};
        std::string out;
        be32(out, 0x00010000);
        for (const unsigned v : {5, 64, 2, 16}) {
            be16(out, v);
        }
        unsigned offset = 12 + 16 * 5;
        for (const auto& [name, data] : tables) {
            out += name;
            be32(out, 0);
            be32(out, offset);
            be32(out, unsigned(data.size()));
            offset += unsigned(data.size());
        }
        for (const auto& [name, data] : tables) {
            out += data;
        }
        return out;
    }

    // A CFF font of .notdef and a box glyph from (100,100) to (600,700), on a 1000 unit em.
    std::string tinyCff() {
        const std::string name("\x00\x01\x01\x01\x05Test", 9);
        std::string top("\x00\x01\x01\x01\x07", 5);
        const std::string strings("\x00\x00\x00\x00", 4);
        top += char(29);
        be32(top, 4 + unsigned(name.size()) + unsigned(top.size() - 1 + 6) + 4);
        top += char(17);
        const std::string empty("\x0E");
        const std::string box("\xEF\xEF\x15\xF8\x88\x06\xF8\xEC\x07\xFC\x88\x06\x0E", 13);   // rmoveto, hlineto, vlineto, hlineto, endchar
        std::string glyphs;
        be16(glyphs, 2);
        for (const std::size_t v : {std::size_t(1), std::size_t(1), 1 + empty.size(), 1 + empty.size() + box.size()}) {
            glyphs += char(v);
        }
        return std::string("\x01\x00\x04\x01", 4) + name + top + strings + glyphs + empty + box;
    }

    std::string type1Encrypted(const std::string& plain, unsigned r) {
        std::string out;
        for (const unsigned char p : std::string(4, '\0') + plain) {
            const unsigned char c = (unsigned char)(p ^ (r >> 8));
            out += char(c);
            r = ((c + r) * 52845u + 22719u) & 0xFFFFu;
        }
        return out;
    }

    // A Type 1 font of .notdef, a box glyph "A" from (100,100) to (600,700), and "Aacute", a seac of A with a copy of A moved by (100,50).
    std::string tinyType1() {
        const std::string box("\xEF\xF8\xEC\x0D\x8B\xEF\x15\xF8\x88\x06\xF8\xEC\x07\xFC\x88\x06\x09\x0E", 18);
        const std::string accented("\xEF\xF8\xEC\x0D\xEF\xEF\xBD\xCC\xCC\x0C\x06\x0E", 12);
        std::string sealed = "dup /Private 8 dict dup begin /RD {string currentfile exch readstring pop} executeonly def /ND {noaccess def} "
                             "executeonly def /lenIV 4 def /CharStrings 3 dict dup begin ";
        const auto glyph = [&](const std::string& name, const std::string& code) {
            const std::string bytes = type1Encrypted(code, 4330u);
            sealed += "/" + name + " " + std::to_string(bytes.size()) + " RD " + bytes + " ND ";
        };
        glyph(".notdef", std::string("\x8B\xF7\x6C\x0D\x0E", 5));
        glyph("A", box);
        glyph("Aacute", accented);
        sealed += "end end readonly put";
        return "%!PS-AdobeFont-1.0: Tiny\n/FontMatrix [0.001 0 0 0.001 0 0] readonly def\n/Encoding 256 array\n"
               "0 1 255 {1 index exch /.notdef put} for\ndup 65 /A put\nreadonly def\ncurrentfile eexec\n" +
               type1Encrypted(sealed, 55665u);
    }

    void expectBox(const BLPath& path, double x0, double y0, double x1, double y1) {
        BLBox box;
        ASSERT_EQ(BL_SUCCESS, path.get_bounding_box(&box));
        EXPECT_NEAR(x0, box.x0, 1e-6);
        EXPECT_NEAR(y0, box.y0, 1e-6);
        EXPECT_NEAR(x1, box.x1, 1e-6);
        EXPECT_NEAR(y1, box.y1, 1e-6);
    }

    class PdfImport : public ::testing::Test {
    protected:
        IoResult import(const std::string& data, const FormatOptions& options = FormatOptions()) {
            return format_.read(data, doc_, options, progress_);
        }

        // Imports a file that must open, with exactly these warnings.
        void open(const std::string& data, const Lines& warnings = {}, const FormatOptions& options = FormatOptions()) {
            const IoResult result = import(data, options);
            ASSERT_TRUE(result.ok) << result.problem;
            EXPECT_EQ(warnings, result.warnings);
        }

        ObjectNode& layer(int page = 1) {
            Network& root = doc_.network();
            return *curvy::objecttree::objectAt(root, root.findNode("Page_" + std::to_string(page)));
        }

        // What `container` holds, bottom first.
        static std::vector<ObjectNode*> objectsOf(ObjectNode& container) {
            std::vector<ObjectNode*> out;
            for (const jitnodes::NodeId id : curvy::objecttree::mergeInputs(container.network(), container.mergeId())) {
                out.push_back(curvy::objecttree::objectAt(container.network(), id));
            }
            return out;
        }
        std::vector<ObjectNode*> shapes(int page = 1) { return objectsOf(layer(page)); }

        static jitnodes::Node* nodeOfType(ObjectNode& shape, const char* type) {
            for (const jitnodes::NodeId id : shape.network().nodeIds()) {
                if (shape.network().node(id).typeName() == type) {
                    return &shape.network().node(id);
                }
            }
            return nullptr;
        }

        static void expectColor(ObjectNode& shape, float r, float g, float b, float alpha = 1.0f, const char* type = curvy::fillNodeType) {
            jitnodes::Node* node = nodeOfType(shape, type);
            ASSERT_NE(nullptr, node);
            EXPECT_NEAR(r, node->getFloat("r"), 0.01f);
            EXPECT_NEAR(g, node->getFloat("g"), 0.01f);
            EXPECT_NEAR(b, node->getFloat("b"), 0.01f);
            EXPECT_NEAR(alpha, node->getFloat("alpha"), 0.001f);
        }

        static void expectBounds(ObjectNode& shape, double x0, double y0, double x1, double y1) {
            jitnodes::Node* node = nodeOfType(shape, "geometry");
            ASSERT_NE(nullptr, node);
            const jitnodes::GeometryHandle geometry = node->geometryParam("geometry");
            ASSERT_TRUE(geometry && geometry->pointCount() > 0);
            const auto x = std::minmax_element(geometry->x(), geometry->x() + geometry->pointCount());
            const auto y = std::minmax_element(geometry->y(), geometry->y() + geometry->pointCount());
            EXPECT_NEAR(x0, *x.first, 0.01);
            EXPECT_NEAR(y0, *y.first, 0.01);
            EXPECT_NEAR(x1, *x.second, 0.01);
            EXPECT_NEAR(y1, *y.second, 0.01);
        }

        PdfFormat format_;
        TestOwner owner_;
        SketchDocument& doc_ = *owner_.make<SketchDocument>();
        TaskProgress progress_;
    };

}

TEST(PdfCrypt, MatchesThePublishedTestVectors) {
    using namespace curvy::pdf;
    EXPECT_EQ("d41d8cd98f00b204e9800998ecf8427e", hexOf(md5("")));
    EXPECT_EQ("900150983cd24fb0d6963f7d28e17f72", hexOf(md5("abc")));
    EXPECT_EQ("36a92cc94a9e0fa21f625f8bfb007adf", hexOf(md5(std::string(100, 'a')))) << "spans two blocks";
    EXPECT_EQ("bbf316e8d940af0ad3", hexOf(rc4("Key", "Plaintext")));

    std::string plain;   // FIPS 197, appendix C
    const std::string iv(16, '\0');
    ASSERT_TRUE(aesCbcDecrypt(bytesOfHex("000102030405060708090a0b0c0d0e0f"), iv + bytesOfHex("69c4e0d86a7b0430d8cdb78070b4c55a"), plain));
    EXPECT_EQ("00112233445566778899aabbccddeeff", hexOf(plain));
    ASSERT_TRUE(aesCbcDecrypt(bytesOfHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"),
                              iv + bytesOfHex("8ea2b7ca516745bfeafc49904b496089"), plain));
    EXPECT_EQ("00112233445566778899aabbccddeeff", hexOf(plain));
    EXPECT_FALSE(aesCbcDecrypt("short", std::string(32, '\0'), plain));
}

TEST(PdfFonts, TrueTypeCffAndType1OutlinesAreInEmUnits) {
    const auto trueType = FontProgram::load(tinyTrueType());
    ASSERT_TRUE(trueType);
    EXPECT_EQ(2u, trueType->glyphCount());
    EXPECT_EQ(1u, trueType->glyphForUnicode('A'));
    EXPECT_EQ(0u, trueType->glyphForUnicode('B'));
    BLPath box;
    ASSERT_TRUE(trueType->outline(1, box));
    expectBox(box, 0.0, 0.0, 0.5, 0.7);

    const auto cff = FontProgram::load(tinyCff());
    ASSERT_TRUE(cff);
    EXPECT_EQ(1u, cff->glyphForCid(1));
    BLPath cffBox;
    ASSERT_TRUE(cff->outline(1, cffBox));
    expectBox(cffBox, 0.1, 0.1, 0.6, 0.7);

    const auto type1 = FontProgram::load(tinyType1());
    ASSERT_TRUE(type1);
    EXPECT_EQ(1u, type1->glyphForCode('A'));
    EXPECT_EQ(2u, type1->glyphForName("Aacute"));
    BLPath accented;
    ASSERT_TRUE(type1->outline(2, accented));
    expectBox(accented, 0.1, 0.1, 0.7, 0.75);

    EXPECT_FALSE(FontProgram::load("not a font at all"));
}

TEST(PdfSyntax, ObjectsReadAsWritten) {
    const std::string text = "<< /A#20b 12 0 R /N -.5 /S (a\\(b\\)\\101(c)) /H <414> /L [true null +3 % note\n 4.] >> 1 0 R";
    curvy::pdf::Lexer lexer(text);
    const curvy::pdf::Object dict = lexer.parse(true);
    ASSERT_EQ(curvy::pdf::Object::Dict, dict.type);
    ASSERT_NE(nullptr, dict.find("A b"));
    EXPECT_EQ(curvy::pdf::Object::Ref, dict.find("A b")->type);
    EXPECT_EQ(12.0, dict.find("A b")->n);
    EXPECT_EQ(-0.5, dict.find("N")->n);
    EXPECT_EQ("a(b)A(c)", dict.find("S")->s);
    EXPECT_EQ("A@", dict.find("H")->s);
    ASSERT_EQ(4u, dict.find("L")->a.size());
    EXPECT_EQ(4.0, dict.find("L")->a[3].n);
    EXPECT_EQ("Caf\xC3\xA9", curvy::pdf::textOf("Caf\xE9"));
    EXPECT_EQ("\xC3\xA9", curvy::pdf::textOf(std::string("\xFE\xFF\x00\xE9", 4)));
}

TEST_F(PdfImport, TheFormatIsKnownByItsFirstBytesAndExtensions) {
    EXPECT_TRUE(format_.recognises("%PDF-1.7"));
    EXPECT_TRUE(format_.recognises("junk first\n%PDF-1.4"));
    EXPECT_FALSE(format_.recognises("<svg/>"));
    EXPECT_EQ(Lines({".pdf", ".ai"}), format_.info().extensions);
}

TEST_F(PdfImport, WhatIsNotAReadablePdfSaysWhyAndLeavesTheDocument) {
    const std::size_t nodes = doc_.network().nodeIds().size();
    for (const std::string& data : {std::string("not a pdf"), std::string("%PDF-1.4\n%%EOF\n"), std::string("%PDF-1.4\n1 0 obj << /A 2 >> endobj\n"),
                                    std::string("%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 1 0 R /Kids [1 0 R] >> endobj\n")}) {
        const IoResult result = import(data);
        EXPECT_FALSE(result.ok) << data;
        EXPECT_FALSE(result.problem.empty()) << data;
    }
    EXPECT_EQ(nodes, doc_.network().nodeIds().size());
}

TEST_F(PdfImport, AFileCutShortNeverCrashes) {
    const std::string whole = pdfOf("q 1 0 0 rg 10 10 30 30 re f /F Do Q", "/XObject << /F 5 0 R >>",
                                    stream(5, "/Type /XObject /Subtype /Form /BBox [0 0 9 9] /Filter /FlateDecode", deflated("0 0 5 5 re f")));
    for (std::size_t size = 0; size < whole.size(); size += 7) {
        TestOwner owner;
        TaskProgress progress;
        format_.read(whole.substr(0, size), *owner.make<SketchDocument>(), FormatOptions(), progress);
    }
}

TEST_F(PdfImport, PathsBecomeShapesInPointsWithTheirPaints) {
    open(pdfOf("1 0 0 rg 0 0 1 RG 3 w 10 20 80 40 re B  0 1 0 RG 2 0 0 2 0 0 cm 1 w 5 5 m 10 5 15 10 20 10 c S  0 0 m 9 0 l 9 9 l f"));
    EXPECT_NEAR(100.0f, doc_.pageWidth(), 0.01f);
    EXPECT_NEAR(100.0f, doc_.pageHeight(), 0.01f);
    EXPECT_EQ(0u, doc_.undoStack().depth());
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(3u, made.size());
    expectBounds(*made[0], 10, 40, 90, 80);   // y runs down in the document
    expectColor(*made[0], 1, 0, 0);
    expectColor(*made[0], 0, 0, 1, 1, curvy::strokeNodeType);
    EXPECT_FLOAT_EQ(3.0f, nodeOfType(*made[0], curvy::strokeNodeType)->getFloat("width"));
    expectBounds(*made[1], 10, 80, 40, 90);
    EXPECT_EQ(nullptr, nodeOfType(*made[1], curvy::fillNodeType));
    EXPECT_FLOAT_EQ(2.0f, nodeOfType(*made[1], curvy::strokeNodeType)->getFloat("width")) << "scaled by the matrix";
    const jitnodes::GeometryHandle curve = nodeOfType(*made[1], "geometry")->geometryParam("geometry");
    EXPECT_EQ(jitnodes::PrimKind::cubic, curve->primitives()[0].kind);
    EXPECT_FALSE(curve->primitives()[0].closed);
    EXPECT_TRUE(nodeOfType(*made[2], "geometry")->geometryParam("geometry")->primitives()[0].closed) << "a fill closes its path";
}

TEST_F(PdfImport, TheGraphicsStateIsSavedAndEvenOddIsKept) {
    open(pdfOf("q 0 1 0 rg Q 0 0 50 50 re 10 10 30 30 re f* 0 0 9 9 re f"));
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(2u, made.size());
    expectColor(*made[0], 0, 0, 0);
    EXPECT_FLOAT_EQ(1.0f, nodeOfType(*made[0], curvy::fillNodeType)->getFloat("evenOdd"));
    EXPECT_EQ(2u, nodeOfType(*made[0], "geometry")->geometryParam("geometry")->primitives().size());
    EXPECT_FLOAT_EQ(0.0f, nodeOfType(*made[1], curvy::fillNodeType)->getFloat("evenOdd"));
}

TEST_F(PdfImport, ColoursOfEverySpaceBecomeRgb) {
    const std::string spaces = "/ColorSpace << /Spot [/Separation /Orange /DeviceCMYK << /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0] /C1 [0 0.5 1 0] /N 1 >>] "
                               "/Table [/Separation /Blue /DeviceRGB 5 0 R] /Lab [/Lab << /WhitePoint [0.95 1 1.09] >>] /Icc [/ICCBased 6 0 R] "
                               "/Script [/Separation /Odd /DeviceRGB 7 0 R] >>";
    const std::string sampled = stream(5, "/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [2] /BitsPerSample 8", std::string("\xFF\xFF\xFF\x00\x00\xFF", 6));
    open(pdfOf("0.2 g 0 0 9 9 re f 0 1 0 0 k 0 0 9 9 re f /Spot cs 1 scn 0 0 9 9 re f /Table cs 0.5 scn 0 0 9 9 re f /Lab cs 100 0 0 sc 0 0 9 9 re f "
               "/Icc cs 0 1 0 sc 0 0 9 9 re f /Script cs 0.25 sc 0 0 9 9 re f",
               spaces, sampled + stream(6, "/N 3", "icc") + stream(7, "/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1]", "{ dup dup }")));
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(7u, made.size());
    expectColor(*made[0], 0.2f, 0.2f, 0.2f);
    expectColor(*made[1], 1, 0, 1);
    expectColor(*made[2], 1, 0.5f, 0);
    expectColor(*made[3], 0.5f, 0.5f, 1);
    expectColor(*made[4], 1, 1, 1);
    expectColor(*made[5], 0, 1, 0);
    expectColor(*made[6], 0.75f, 0.75f, 0.75f);   // a function curvy cannot evaluate: as much gray as there is ink
}

TEST_F(PdfImport, RotatedPagesAndFormsAreTurnedAndPlaced) {
    open(pdfOf("q 1 0 0 1 10 0 cm /F Do Q 0 0 1 rg 0 0 5 5 re f", "/XObject << /F 5 0 R >>",
               stream(5, "/Type /XObject /Subtype /Form /BBox [0 0 50 50] /Matrix [2 0 0 2 0 0]", "1 0 0 rg 0 0 5 5 re f"),
               "/Rotate 90 /MediaBox [0 0 100 200]"));
    EXPECT_NEAR(200.0f, doc_.pageWidth(), 0.01f);
    EXPECT_NEAR(100.0f, doc_.pageHeight(), 0.01f);
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(2u, made.size());
    expectColor(*made[0], 1, 0, 0);
    expectBounds(*made[0], 0, 10, 10, 20);   // the page's lower left corner is the upper left one after a quarter turn
    expectColor(*made[1], 0, 0, 1);
    expectBounds(*made[1], 0, 0, 5, 5);
}

TEST_F(PdfImport, AlphaBlendAndTransparencyGroups) {
    open(pdfOf("/M gs 1 0 0 rg 0 0 10 10 re f /N gs 0 0 10 10 re f /M gs /F Do",
               "/ExtGState << /M << /BM /Multiply /ca 0.5 >> /N << /BM [/Hue] /ca 1 >> >> /XObject << /F 5 0 R >>",
               stream(5, "/Type /XObject /Subtype /Form /BBox [0 0 100 100] /Group << /S /Transparency >>", "0 0 1 rg 0 0 10 10 re f 0 0 9 9 re f")),
         {"1 blend mode curvy does not have, drawn as Normal"});
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(3u, made.size());
    ASSERT_EQ("Multiply", curvy::blendmodes::names()[1]);
    expectColor(*made[0], 1, 0, 0, 0.5f);
    EXPECT_FLOAT_EQ(1.0f, made[0]->getFloat("blend"));
    EXPECT_FLOAT_EQ(0.0f, made[1]->getFloat("blend"));
    ASSERT_FALSE(made[2]->isShape());
    EXPECT_TRUE(made[2]->validate().empty());
    EXPECT_FLOAT_EQ(0.5f, made[2]->getFloat("opacity"));
    EXPECT_FLOAT_EQ(1.0f, made[2]->getFloat("blend"));
    const std::vector<ObjectNode*> inside = objectsOf(*made[2]);
    ASSERT_EQ(2u, inside.size());
    expectColor(*inside[0], 0, 0, 1);   // the group's opacity is not applied a second time
    EXPECT_FLOAT_EQ(0.0f, inside[0]->getFloat("blend"));
}

TEST_F(PdfImport, OnlyShapesAClipCutsAreReportedAndHiddenOnesAreLeftOut) {
    open(pdfOf("q 10 10 50 50 re W n 20 20 10 10 re f 80 80 10 10 re f 0 0 100 100 re f Q 0 0 100 100 re W n 0 0 100 100 re f 200 0 10 10 re f"),
         {"1 shape cut by a clip path, drawn whole", "1 shape outside its page left out"});
    EXPECT_EQ(3u, shapes().size());
}

TEST_F(PdfImport, GradientsAreTheirAverageColour) {
    const std::string axial = "<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >>";
    open(pdfOf("/Pattern cs /P1 scn 0 0 50 50 re f /P2 scn 0 0 50 50 re f q 10 10 50 50 re W n /S1 sh Q /S2 sh",
               "/Shading << /S1 " + axial + " /S2 << /ShadingType 7 >> >> /Pattern << /P1 << /PatternType 2 /Shading " + axial + " >> /P2 << /PatternType 1 >> >>"),
         {"2 gradients drawn as a flat average colour", "1 gradient of a kind curvy cannot read, left out", "1 tiling pattern left out"});
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(2u, made.size());
    expectColor(*made[0], 0.5f, 0, 0.5f);
    expectColor(*made[1], 0.5f, 0, 0.5f);
    expectBounds(*made[1], 10, 40, 60, 90);   // the sh operator fills what the clip leaves
}

TEST_F(PdfImport, WhatCurvyCannotDrawIsCountedOnceForEachKind) {
    open(pdfOf("[3 2] 0 d 1 J 0 0 m 9 9 l S 0 0 m 9 9 l S /G gs /I Do BI /W 1 /H 1 /BPC 8 /CS /G ID x EI 0 0 9 9 re f /X Do",
               "/ExtGState << /G << /SMask << /S /Alpha >> >> >> /XObject << /I 5 0 R /X 6 0 R >>",
               stream(5, "/Subtype /Image /Width 1 /Height 1", "x") + stream(6, "/Subtype /Form /BBox [0 0 9 9] /Filter /JBIG2Decode", "x")),
         {"1 image left out", "2 dashed strokes drawn solid", "2 strokes with round or square caps or joins drawn with butt caps and miter joins",
          "1 soft mask dropped", "1 part of the drawing that could not be decoded, left out"});
    EXPECT_EQ(4u, shapes().size()) << "the inline image is read, and drawing goes on after the inline image";
}

TEST_F(PdfImport, TextInAnEmbeddedFontBecomesOutlinesNamedAfterIt) {
    const std::string fonts = "/Font << /F1 5 0 R /F2 8 0 R /F3 9 0 R >>";
    const std::string objects = "5 0 obj << /Type /Font /Subtype /TrueType /FirstChar 65 /LastChar 65 /Widths [600] /FontDescriptor 6 0 R >> endobj\n"
                                "6 0 obj << /Type /FontDescriptor /Flags 32 /FontFile2 7 0 R >> endobj\n" +
                                stream(7, "", tinyTrueType()) + "8 0 obj << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> endobj\n"
                                "9 0 obj << /Type /Font /Subtype /Type3 >> endobj\n";
    FormatOptions outlines;
    outlines.set("text", std::string("outlines"));
    open(pdfOf("BT /F1 10 Tf 10 10 Td (A) Tj [(A) -500 (A)] TJ 2 Tr 1 0 0 RG 0 20 Td (AZ) Tj 3 Tr (A) Tj 0 Tr ( ) Tj "
               "/F2 10 Tf (Hello) Tj ( ) Tj /F3 10 Tf (x) Tj ET",
               fonts, objects),
         {"1 run of text in a font the file does not embed, left out", "1 run of text in a Type 3 font, left out", "1 character missing from its embedded font"},
         outlines);
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(3u, made.size());
    expectBounds(*made[0], 10, 83, 15, 90);
    EXPECT_EQ("A", curvy::objectLabel(*made[0]));
    EXPECT_EQ("A A", curvy::objectLabel(*made[1])) << "a kern of half an em stands for a space";
    expectBounds(*made[1], 16, 83, 32, 90);   // the second letter: 6 on for the first, 5 for the kern
    expectBounds(*made[2], 10, 63, 15, 70);
    expectColor(*made[2], 1, 0, 0, 1, curvy::strokeNodeType);
}

TEST_F(PdfImport, CompositeFontsFindTheirGlyphsAndNames) {
    const std::string objects = "5 0 obj << /Type /Font /Subtype /Type0 /Encoding /Identity-H /DescendantFonts [6 0 R] /ToUnicode 7 0 R >> endobj\n"
                                "6 0 obj << /Type /Font /Subtype /CIDFontType2 /DW 600 /W [1 [500]] /FontDescriptor 8 0 R >> endobj\n" +
                                stream(7, "", "1 beginbfchar <0001> <00E9> endbfchar 1 beginbfrange <0002> <0003> <0058> endbfrange") +
                                "8 0 obj << /Type /FontDescriptor /FontFile2 9 0 R >> endobj\n" + stream(9, "", tinyTrueType());
    open(pdfOf("BT /F1 10 Tf 0 0 Td <00010001> Tj ET", "/Font << /F1 5 0 R >>", objects),
         {"1 run of text kept as outlines, as its font is not installed or its characters are not told"});
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(1u, made.size());
    EXPECT_EQ("\xC3\xA9\xC3\xA9", curvy::objectLabel(*made[0]));
    expectBounds(*made[0], 0, 93, 10, 100);   // the second letter starts after the first one's width of 5
}

TEST_F(PdfImport, EveryFilterIsUndone) {
    const std::string content = "1 0 0 rg 10 10 30 30 re f";
    std::string predicted;   // one row to a line of 5 bytes, each with the PNG "up" predictor
    std::string padded = content;
    padded.resize((content.size() + 4) / 5 * 5, ' ');
    for (std::size_t i = 0; i < padded.size(); ++i) {
        if (i % 5 == 0) {
            predicted += char(2);
        }
        predicted += char(padded[i] - (i >= 5 ? padded[i - 5] : 0));
    }
    const std::pair<const char*, std::string> cases[] = {
        {"/Filter /FlateDecode", deflated(content)},
        {"/Filter /LZWDecode", lzwed(content)},
        {"/Filter [/ASCIIHexDecode /FlateDecode]", hexOf(deflated(content)) + ">"},
        {"/Filter /ASCII85Decode", "0d&.m0H`(m0H`%l@r2~>"},   // "1 0 0 1 0 0 cm"
        {"/Filter /FlateDecode /DecodeParms << /Predictor 12 /Columns 5 >>", deflated(predicted)},
    };
    for (const auto& [entries, data] : cases) {
        const std::string file = pdfOf("/F Do", "/XObject << /F 5 0 R >>", stream(5, std::string("/Subtype /Form ") + entries, data));
        TaskProgress progress;
        curvy::pdf::File parsed;
        ASSERT_TRUE(parsed.load(file, progress));
        curvy::pdf::Object ref;
        ref.type = curvy::pdf::Object::Ref;
        ref.n = 5;
        std::string out, rest;
        ASSERT_TRUE(parsed.streamOf(ref, out, rest)) << entries;
        EXPECT_TRUE(rest.empty());
        if (std::string(entries).find("85") == std::string::npos) {
            EXPECT_EQ(0u, out.find(content)) << entries;
        } else {
            EXPECT_EQ("1 0 0 1 0 0 cm", out);
        }
    }
}

TEST_F(PdfImport, ObjectStreamsAreUnpackedAndTheLaterObjectCounts) {
    const std::string page = "<< /Type /Page /Contents 4 0 R /MediaBox [0 0 100 100] >>";
    const std::string tree = "<< /Type /Pages /Kids [3 0 R] /Count 1 >>";
    const std::string header = "2 0 3 " + std::to_string(tree.size() + 1) + " ";
    const std::string packed = stream(9, "/Type /ObjStm /N 2 /First " + std::to_string(header.size()) + " /Filter /FlateDecode", deflated(header + tree + " " + page));
    open("%PDF-1.5\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n" + stream(4, "", "0 0 9 9 re f") + packed + stream(4, "", "1 0 0 rg 0 0 7 7 re f") +
         "trailer << /Root 1 0 R >>");
    const std::vector<ObjectNode*> made = shapes();
    ASSERT_EQ(1u, made.size());
    expectColor(*made[0], 1, 0, 0);
}

TEST_F(PdfImport, EncryptedFilesOpenWithTheEmptyPasswordOnly) {
    std::string modern = encryptedPdf("0 g", false);
    modern.replace(modern.find("/V 2 /R 3"), 9, "/V 5 /R 6");
    EXPECT_NE(std::string::npos, import(modern).problem.find("AES-256"));
    const IoResult locked = import(encryptedPdf("1 0 0 rg 10 10 30 30 re f", true));
    EXPECT_FALSE(locked.ok);
    EXPECT_NE(std::string::npos, locked.problem.find("password"));

    open(encryptedPdf("1 0 0 rg 10 10 30 30 re f", false));
    ASSERT_EQ(1u, shapes().size());
    expectColor(*shapes()[0], 1, 0, 0);
}

TEST_F(PdfImport, EachPageIsAnArtboardWithItsLayerBesideTheOneBefore) {
    open(threePages());
    EXPECT_NEAR(100.0f, doc_.pageWidth(), 0.01f);
    EXPECT_NEAR(100.0f, doc_.pageHeight(), 0.01f);
    const std::vector<curvy::NodeRef> pages = doc_.artboards();
    ASSERT_EQ(3u, pages.size());
    EXPECT_EQ(pages[0], doc_.activeArtboard());
    const double heights[] = {100.0, 100.0, 300.0};
    for (std::size_t i = 0; i < pages.size(); ++i) {
        EXPECT_EQ("Page " + std::to_string(i + 1), curvy::objectLabel(doc_.node(pages[i])));
        const BLRect rect = doc_.artboard(pages[i]).rect;
        EXPECT_NEAR(double(i == 0 ? 0 : i == 1 ? 140 : 280), rect.x, 0.01) << i;
        EXPECT_NEAR(0.0, rect.y, 0.01) << i;
        EXPECT_NEAR(heights[i], rect.h, 0.01) << i;
    }
    EXPECT_EQ("Page 1", curvy::objectLabel(layer(1)));
    EXPECT_EQ("Page 3", curvy::objectLabel(layer(3)));
    for (int page = 1; page <= 3; ++page) {
        EXPECT_FALSE(layer(page).bypassed()) << page;
        ASSERT_EQ(1u, shapes(page).size()) << page;
    }
    expectBounds(*shapes(1)[0], 10, 80, 30, 100);
    expectBounds(*shapes(2)[0], 160, 80, 180, 100);   // 100 for the page before, 40 for the gap
    expectBounds(*shapes(3)[0], 310, 280, 330, 300);
}

TEST_F(PdfImport, OnlyTheChosenPagesAreReadAndKeepTheirNumbers) {
    FormatOptions options;
    options.set("pages", std::vector<int>{2, 3});
    ASSERT_TRUE(import(threePages(), options).ok);
    EXPECT_EQ(2u, doc_.childrenOf().size());
    const std::vector<curvy::NodeRef> boards = doc_.artboards();
    ASSERT_EQ(2u, boards.size());
    EXPECT_EQ(jitnodes::invalidNodeId, doc_.network().findNode("Page_1")) << "nothing is called after a page that was not read";
    EXPECT_EQ("Page 2", curvy::objectLabel(doc_.node(boards[0])));
    EXPECT_EQ("Page 3", curvy::objectLabel(doc_.node(boards[1])));
    expectBounds(*shapes(2)[0], 20, 80, 40, 100);   // the first page read starts at 0, 0
    expectBounds(*shapes(3)[0], 170, 280, 190, 300);

    options.set("pages", std::vector<int>{7});
    EXPECT_EQ("it has none of the chosen pages (it has 3 pages)", import(threePages(), options).problem);
}

TEST_F(PdfImport, ThePagesAreCountedWithoutReadingThem) {
    EXPECT_EQ(3u, format_.pageCount(threePages(), progress_));
    EXPECT_EQ(1u, format_.pageCount(pdfOf(""), progress_));
    EXPECT_EQ(0u, format_.pageCount("not a pdf", progress_));
    EXPECT_EQ(0u, format_.pageCount(encryptedPdf("0 g", true), progress_));
    progress_.cancel();
    EXPECT_THROW(format_.pageCount(threePages(), progress_), curvy::TaskCancelled);
}

TEST_F(PdfImport, TheDocumentInformationFillsTheMetadata) {
    std::string pdf = pdfOf("0 0 9 9 re f", "", "7 0 obj << /Title (Poster) /Author (Ana; Bo) /Subject <FEFF00E9> /Keywords (red, blue) /CreationDate (D:20021218145122Z) >> endobj\n");
    pdf.replace(pdf.find("/Root 1 0 R"), 11, "/Root 1 0 R /Info 7 0 R");
    open(pdf);
    EXPECT_EQ("Poster", doc_.metadata().title);
    EXPECT_EQ(Lines({"Ana", "Bo"}), doc_.metadata().authors);
    EXPECT_EQ("\xC3\xA9", doc_.metadata().description);
    EXPECT_EQ(Lines({"red", "blue"}), doc_.metadata().keywords);
    EXPECT_EQ("2002-12-18", doc_.metadata().created);
}

TEST_F(PdfImport, AnImportRunsOnAWorkerIntoAScratchDocument) {
    std::string content;
    for (int i = 0; i < 200; ++i) {
        content += std::to_string(i % 90) + " 0 1 1 re f ";
    }
    IoResult result;
    std::thread worker([&]() {
        result = import(pdfOf(content));
    });
    worker.join();
    ASSERT_TRUE(result.ok) << result.problem;
    EXPECT_EQ(200u, shapes().size());
    EXPECT_FLOAT_EQ(1.0f, progress_.fraction());
}

TEST_F(PdfImport, AnImportCancelledPartWayLeavesTheDocumentAsItWas) {
    std::string content;
    for (int i = 0; i < 100000; ++i) {
        content += "0 0 1 1 re f ";
    }
    const std::string pdf = pdfOf(content);
    const std::size_t nodes = doc_.network().nodeIds().size();
    bool cancelled = false;
    std::thread worker([&]() {
        try {
            import(pdf);
        } catch (const curvy::TaskCancelled&) {
            cancelled = true;
        }
    });
    while (progress_.fraction() < 0.105f) {
        std::this_thread::yield();
    }
    progress_.cancel();
    worker.join();
    EXPECT_TRUE(cancelled);
    EXPECT_GT(progress_.fraction(), 0.1f) << "it had begun to draw";
    EXPECT_EQ(nodes, doc_.network().nodeIds().size());
    EXPECT_EQ(0u, doc_.undoStack().depth());
}
