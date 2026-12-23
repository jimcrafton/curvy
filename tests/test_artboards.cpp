#include "curvy/document/objectnode.h"
#include "curvy/document/pagecopy.h"
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/renderjob.h"
#include "curvy/document/rendernode.h"
#include "curvy/document/shapegeometry.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/io/pdf/pdfformat.h"
#include "curvy/io/svg/svgformat.h"
#include "testowner.h"

#include <jitnodes/geo/exrFile.h>
#include <jitnodes/geo/floatImage.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>

using curvy::Artboard;
using curvy::NodeRef;
using curvy::SketchDocument;

namespace {

    const newui::Color red(1.0f, 0.0f, 0.0f, 1.0f);
    const newui::Color green(0.0f, 1.0f, 0.0f, 1.0f);

    // A 100 x 80 page with a red circle of radius 20 in its middle.
    class Artboards : public ::testing::Test {
    protected:
        void SetUp() override {
            document_.newBlank("Boards", 100.0f, 80.0f);
            layer_ = document_.addLayer();
            document_.addCircle(layer_, 50.0f, 40.0f, 20.0f, red);
            first_ = document_.activeArtboard();
        }

        std::vector<std::string> labels() const {
            std::vector<std::string> result;
            for (const NodeRef& ref : document_.artboards()) {
                result.push_back(curvy::objectLabel(document_.node(ref)));
            }
            return result;
        }

        curvy::RenderNode& renderNode() { return dynamic_cast<curvy::RenderNode&>(document_.network().node(document_.rendererNode())); }

        jitnodes::Image render() {
            jitnodes::Image pixels;
            const jitnodes::ImageHandle result = document_.network().cookImage(document_.rendererNode());
            EXPECT_TRUE(result != nullptr && result->readPixels(pixels));
            return pixels;
        }
        static std::uint32_t at(const jitnodes::Image& image, int x, int y) {
            return image.pixels[std::size_t(y) * std::size_t(image.width) + std::size_t(x)] & 0xFFFFFFu;
        }

        void expectRect(const NodeRef& ref, double x, double y, double w, double h) const {
            const BLRect rect = document_.artboard(ref).rect;
            EXPECT_DOUBLE_EQ(rect.x, x);
            EXPECT_DOUBLE_EQ(rect.y, y);
            EXPECT_DOUBLE_EQ(rect.w, w);
            EXPECT_DOUBLE_EQ(rect.h, h);
        }

        std::filesystem::path temp(const std::string& name) const { return std::filesystem::temp_directory_path() / name; }

        TestOwner owner_;
        SketchDocument& document_ = *owner_.make<SketchDocument>();
        NodeRef layer_;
        NodeRef first_;
    };

}

TEST_F(Artboards, aNewDocumentHasOneAtTheOriginWithThePagesSize) {
    ASSERT_EQ(document_.artboards().size(), 1u);
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    EXPECT_EQ(labels(), std::vector<std::string>{"Artboard 1"});
    EXPECT_EQ(document_.node(first_).name(), "Artboard_1");
    TestOwner owner;
    SketchDocument& untouched = *owner.make<SketchDocument>();
    EXPECT_EQ(untouched.artboards().size(), 1u);
    EXPECT_TRUE(untouched.graphIsEmpty());
    EXPECT_FALSE(document_.graphIsEmpty());
}

TEST_F(Artboards, addRemoveRenameAndReorderAreOneUndoStepEach) {
    const std::size_t depth = document_.undoStack().depth();
    const NodeRef second = document_.addArtboard(BLRect(140.0, 0.0, 50.0, 60.0));
    const NodeRef third = document_.addArtboard(BLRect(0.0, 120.0, 30.0, 0.0), "Back cover");
    EXPECT_EQ(document_.undoStack().depth(), depth + 2);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Artboard 2", "Back cover"}));
    EXPECT_EQ(document_.activeArtboard(), first_) << "adding one leaves the active one";
    expectRect(third, 0.0, 120.0, 30.0, 1.0);

    document_.reorderArtboards({third, first_, second});
    EXPECT_EQ(document_.artboards(), (std::vector<NodeRef>{third, first_, second}));
    document_.undoStack().undo();
    EXPECT_EQ(document_.artboards(), (std::vector<NodeRef>{first_, second, third}));
    EXPECT_THROW(document_.reorderArtboards({third, first_}), std::runtime_error);
    EXPECT_THROW(document_.reorderArtboards({third, first_, first_}), std::runtime_error);

    document_.renameArtboard(second, "Front cover");
    EXPECT_EQ(document_.node(second).name(), "Front_cover");
    document_.undoStack().undo();
    EXPECT_EQ(labels()[1], "Artboard 2");
    EXPECT_THROW(document_.renameArtboard(second, "  "), std::runtime_error);

    document_.removeArtboard(second);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Back cover"}));
    EXPECT_THROW(document_.artboard(second), std::runtime_error);
    document_.undoStack().undo();
    EXPECT_EQ(document_.artboards().size(), 3u);
    EXPECT_EQ(document_.undoStack().depth(), depth + 2);
}

TEST_F(Artboards, theLastOneIsNotRemoved) {
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_THROW(document_.removeArtboard(first_), std::runtime_error);
    EXPECT_THROW(document_.removeGraphNodes({first_}), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    const NodeRef second = document_.addArtboard(BLRect(140.0, 0.0, 50.0, 60.0));
    EXPECT_THROW(document_.removeGraphNodes({first_, second}), std::runtime_error);
    EXPECT_EQ(document_.artboards().size(), 2u);
}

TEST_F(Artboards, rectBackgroundAndBleedAreEditedWithUndo) {
    const std::size_t depth = document_.undoStack().depth();
    document_.setArtboardRect(first_, BLRect(-10.0, 5.0, 200.0, 100.0));
    document_.setArtboardBackground(first_, green);
    document_.setArtboardBleed(first_, 9.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 3);
    document_.setArtboardBleed(first_, 9.0);
    EXPECT_EQ(document_.undoStack().depth(), depth + 3) << "nothing changed, no step";
    const Artboard board = document_.artboard(first_);
    expectRect(first_, -10.0, 5.0, 200.0, 100.0);
    EXPECT_EQ(board.background, green);
    EXPECT_DOUBLE_EQ(board.bleed, 9.0);
    document_.undoStack().undo();
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_DOUBLE_EQ(document_.artboard(first_).bleed, 0.0);
    EXPECT_FLOAT_EQ(document_.artboard(first_).background.r, 1.0f);
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    EXPECT_THROW(document_.setArtboardBleed(NodeRef(document_.rendererNode()), 1.0), std::runtime_error);
}

TEST_F(Artboards, thePageIsTheActiveOne) {
    const NodeRef second = document_.addArtboard(BLRect(40.0, 30.0, 50.0, 60.0));
    const std::size_t depth = document_.undoStack().depth();
    document_.setActiveArtboard(second);
    EXPECT_EQ(document_.undoStack().depth(), depth) << "choosing one is not an edit";
    EXPECT_FLOAT_EQ(document_.pageWidth(), 50.0f);
    EXPECT_TRUE(document_.onPage(BLPoint(90.0, 90.0)));
    EXPECT_FALSE(document_.onPage(BLPoint(20.0, 40.0)));

    document_.setPageSize(70.0f, 20.0f);
    document_.setPageColor(green);
    expectRect(second, 40.0, 30.0, 70.0, 20.0);
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    EXPECT_FLOAT_EQ(document_.artboard(first_).background.r, 1.0f);

    const jitnodes::Image drawn = render();
    ASSERT_EQ(drawn.width, 70);
    ASSERT_EQ(drawn.height, 20);
    EXPECT_EQ(at(drawn, 10, 10), 0xFF0000u) << "document point 50, 40";
    EXPECT_EQ(at(drawn, 60, 10), 0x00FF00u);

    document_.removeArtboard(second);
    EXPECT_EQ(document_.activeArtboard(), first_);
    EXPECT_EQ(render().width, 100);
    EXPECT_THROW(document_.setActiveArtboard(second), std::runtime_error);
}

TEST_F(Artboards, aKeyedOneMovesOverTimeAndTheRenderFollows) {
    document_.setTime(0.0);
    document_.setGraphKey(first_, "x", 0.0f);
    document_.setTime(1.0);
    document_.setGraphKey(first_, "x", 40.0f);
    EXPECT_DOUBLE_EQ(document_.pageRect().x, 40.0);
    EXPECT_EQ(at(render(), 10, 40), 0xFF0000u);
    document_.setTime(0.0);
    EXPECT_DOUBLE_EQ(document_.pageRect().x, 0.0);
    EXPECT_EQ(at(render(), 10, 40), 0xFFFFFFu);

    curvy::PageCopy copy(document_);
    EXPECT_DOUBLE_EQ(copy.cookAt(std::llround(document_.frameRate())).artboard.rect.x, 40.0);
    EXPECT_DOUBLE_EQ(copy.cookAt(0).artboard.rect.x, 0.0);
    EXPECT_DOUBLE_EQ(document_.time(), 0.0);
}

TEST_F(Artboards, theyAreSavedWithTheActiveOne) {
    const NodeRef second = document_.addArtboard(BLRect(40.0, 30.0, 50.0, 60.0), "Caf\xC3\xA9");
    document_.setArtboardBleed(second, 3.0);
    document_.setArtboardBackground(second, green);
    document_.reorderArtboards({second, first_});
    const std::filesystem::path file = temp("curvyArtboards.curvy");
    ASSERT_TRUE(document_.save(file.u8string())) << document_.lastError();   // the first in order is `second`; the active one is not it

    TestOwner owner;
    SketchDocument& loaded = *owner.make<SketchDocument>();
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    ASSERT_EQ(loaded.artboards().size(), 2u);
    EXPECT_EQ(loaded.activeArtboard(), first_);
    EXPECT_FLOAT_EQ(loaded.pageWidth(), 100.0f);
    const NodeRef back = loaded.artboards().front();
    EXPECT_EQ(curvy::objectLabel(loaded.node(back)), "Caf\xC3\xA9");
    EXPECT_DOUBLE_EQ(loaded.artboard(back).bleed, 3.0);
    EXPECT_EQ(loaded.artboard(back).background, green);

    loaded.setActiveArtboard(back);
    ASSERT_TRUE(loaded.save(file.u8string()));
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    EXPECT_EQ(text.find("activeArtboard"), std::string::npos) << "the first needs no record";
    std::filesystem::remove(file);
}

TEST_F(Artboards, aRenderToDiskDrawsTheActiveOneOrTheOneNamed) {
    const std::filesystem::path folder = temp("curvyArtboardsRender");
    std::filesystem::remove_all(folder);
    const NodeRef second = document_.addArtboard(BLRect(40.0, 30.0, 50.0, 60.0));
    const NodeRef output = document_.ensureOutputNode((folder / "shot.exr").u8string());
    document_.node(output).setFloat("start", 0.0f);
    document_.node(output).setFloat("end", 0.0f);
    const auto width = [&]() {
        const std::vector<std::string> written = curvy::RenderJob(document_, output.id).run(nullptr);
        EXPECT_EQ(written.size(), 1u);
        return written.empty() ? 0 : jitnodes::ExrImage::read(written.front()).toFloatImage().width;
    };
    EXPECT_EQ(width(), 100);
    document_.setActiveArtboard(second);
    EXPECT_EQ(width(), 50);
    renderNode().setString("artboard", document_.node(first_).name());
    EXPECT_EQ(width(), 100);
    document_.renameArtboard(first_, "Poster");
    EXPECT_EQ(renderNode().getString("artboard"), "Poster") << "a rename follows";
    EXPECT_EQ(width(), 100);
    renderNode().setString("artboard", "Nowhere");
    EXPECT_THROW(curvy::RenderJob(document_, output.id).run(nullptr), std::exception);
    std::filesystem::remove_all(folder);
}

TEST_F(Artboards, onAViewTheRenderNodeDrawsAllOfThemAndTheArtworkBesideThem) {
    const NodeRef second = document_.addArtboard(BLRect(140.0, 0.0, 50.0, 80.0), "Second");
    document_.setArtboardBackground(second, green);
    document_.addCircle(layer_, 120.0f, 40.0f, 10.0f, red);   // in the gap, touching neither
    jitnodes::RenderView window;
    window.transform = jitnodes::Matrix2D::scaling(1.0);
    window.width = 200;
    window.height = 80;
    renderNode().setView(window);
    const auto pixel = [&](int x, int y) {
        jitnodes::Image pixels;
        const jitnodes::ImageHandle result = document_.network().cookImage(document_.rendererNode());
        EXPECT_TRUE(result != nullptr && result->readPixels(pixels));
        const auto place = result->drawnAt().transform.apply(x, y);
        return pixels.pixels[std::size_t(place.second) * std::size_t(pixels.width) + std::size_t(place.first)];
    };
    EXPECT_EQ(pixel(5, 5), 0xFFFFFFFFu);
    EXPECT_EQ(pixel(50, 40), 0xFFFF0000u);
    EXPECT_EQ(pixel(150, 5), 0xFF00FF00u) << "one that is not active";
    EXPECT_EQ(pixel(120, 40), 0xFFFF0000u) << "artwork on the pasteboard";
    EXPECT_EQ(pixel(120, 5), 0u) << "the pasteboard is the canvas's to paint";

    document_.setArtboardBackground(second, red);
    EXPECT_EQ(pixel(150, 5), 0xFFFF0000u) << "an edit of one that is not active draws again";
    document_.renameArtboard(second, "Banner");
    document_.setArtboardRect(second, BLRect(160.0, 0.0, 30.0, 80.0));
    EXPECT_EQ(pixel(150, 5), 0u) << "also after a rename";
    const NodeRef third = document_.addArtboard(BLRect(145.0, 0.0, 10.0, 10.0));
    EXPECT_EQ(pixel(150, 5), 0xFFFFFFFFu);
    document_.removeArtboard(third);
    EXPECT_EQ(pixel(150, 5), 0u);
    document_.undoStack().undo();
    EXPECT_EQ(pixel(150, 5), 0xFFFFFFFFu);
}

TEST_F(Artboards, theLastInOrderIsTheOneOnTop) {
    const NodeRef second = document_.addArtboard(BLRect(50.0, 0.0, 100.0, 80.0));
    EXPECT_EQ(document_.artboardAt(BLPoint(10.0, 10.0)), first_);
    EXPECT_EQ(document_.artboardAt(BLPoint(60.0, 10.0)), second);
    document_.reorderArtboards({second, first_});
    EXPECT_EQ(document_.artboardAt(BLPoint(60.0, 10.0)), first_);
    EXPECT_FALSE(document_.artboardAt(BLPoint(60.0, 100.0)).has_value());
}

TEST_F(Artboards, theSnapshotIsTheFirstOneWhicheverIsActive) {
    const NodeRef second = document_.addArtboard(BLRect(200.0, 0.0, 50.0, 100.0));
    document_.setActiveArtboard(second);
    const BLImage picture = curvy::renderPageSnapshot(document_, 100);
    EXPECT_EQ(picture.width(), 100);
    EXPECT_EQ(picture.height(), 80);
}

TEST_F(Artboards, theRulersReadZeroAtTheActiveOneAndGuidesStay) {
    document_.addGuide(true, 30.0);
    const NodeRef second = document_.addArtboard(BLRect(200.0, 50.0, 50.0, 100.0));
    document_.setRulerOrigin(curvy::RulerOrigin{5.0, 6.0});
    EXPECT_DOUBLE_EQ(document_.rulerZero().x, 5.0);
    document_.setActiveArtboard(second);
    EXPECT_DOUBLE_EQ(document_.rulerZero().x, 205.0);
    EXPECT_DOUBLE_EQ(document_.rulerZero().y, 56.0);
    EXPECT_EQ((curvy::RulerOrigin{5.0, 6.0}), document_.rulerOrigin());
    EXPECT_DOUBLE_EQ(document_.guides().front().position, 30.0);
}

TEST_F(Artboards, oneAwayFromTheOriginExportsAndSnapshotsItsOwnArea) {
    document_.setArtboardRect(first_, BLRect(40.0, 30.0, 50.0, 60.0));
    const BLImage picture = curvy::renderPageSnapshot(document_, 60);
    BLImageData data;
    ASSERT_EQ(picture.get_data(&data), BL_SUCCESS);
    ASSERT_EQ(data.size.h, 60);
    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(data.pixel_data) + data.stride * 10);
    EXPECT_EQ(row[10] & 0xFFFFFFu, 0xFF0000u) << "document point 50, 40";
    EXPECT_EQ(row[45] & 0xFFFFFFu, 0xFFFFFFu);

    curvy::TaskProgress progress;
    std::string svg;
    ASSERT_TRUE(curvy::SvgFormat().write(document_, curvy::FormatOptions(), svg, progress).ok);
    EXPECT_NE(svg.find("viewBox=\"40 30 50 60\""), std::string::npos) << svg.substr(0, 600);

    std::string pdf;
    ASSERT_TRUE(curvy::PdfFormat().write(document_, curvy::FormatOptions(), pdf, progress).ok);
    EXPECT_NE(pdf.find("/MediaBox [0 0 50 60]"), std::string::npos);
    TestOwner owner;
    SketchDocument& back = *owner.make<SketchDocument>();
    ASSERT_TRUE(curvy::PdfFormat().read(pdf, back, curvy::FormatOptions(), progress).ok);
    EXPECT_FLOAT_EQ(back.pageWidth(), 50.0f);
    ASSERT_NE(back.artwork(), nullptr);
    const jitnodes::GeometryHandle artwork = back.artwork();
    ASSERT_EQ(artwork->shapes().size(), 1u);
    BLBox box;
    ASSERT_EQ(curvy::ShapeGeometry(*artwork).path(artwork->shapes().front(), 0.0, 0.0, 1.0).get_bounding_box(&box), BL_SUCCESS);
    EXPECT_NEAR(box.x0, -10.0, 0.6) << "the circle's left edge, 30 in the document";
    EXPECT_NEAR(box.y0, -10.0, 0.6);
}

TEST_F(Artboards, oneCannotGoInsideAGroup) {
    const std::uint32_t inside = document_.scopeOfSubnet(layer_);
    EXPECT_THROW(document_.addGraphNodeAt(curvy::artboardNodeType, inside, 0.0f, 0.0f), std::runtime_error);
    const std::string copied = document_.copyGraphNodes(0, {first_.id});
    ASSERT_FALSE(copied.empty());
    EXPECT_THROW(document_.pasteGraphNodes(copied, inside), std::runtime_error);
    EXPECT_EQ(document_.pasteGraphNodes(copied, 0).size(), 1u) << "a copy beside it is a second artboard";
    EXPECT_EQ(document_.artboards().size(), 2u);
    document_.undoStack().undo();
    EXPECT_EQ(document_.artboards().size(), 1u);
}

// ---- EX-22 ----

TEST_F(Artboards, movingOneTakesTheArtworkWhoseMiddleIsOnItAsOneUndoStep) {
    const NodeRef other = document_.addArtboard(BLRect(200.0, 0.0, 100.0, 80.0));
    const NodeRef edge = document_.addCircle(layer_, 95.0f, 40.0f, 10.0f, green);     // hangs over the edge, its middle on it
    const NodeRef outside = document_.addCircle(layer_, 250.0f, 40.0f, 10.0f, green);
    EXPECT_EQ(document_.artworkOn(first_).size(), 2u);
    EXPECT_EQ(document_.artworkOn(other).size(), 1u);
    const auto middle = [this](const NodeRef& shape) {
        double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
        EXPECT_TRUE(document_.itemsBox({document_.itemOf(shape)}, x0, y0, x1, y1));
        return BLPoint((x0 + x1) * 0.5, (y0 + y1) * 0.5);
    };

    const std::size_t depth = document_.undoStack().depth();
    document_.moveArtboard(first_, 10.0, -5.0);
    expectRect(first_, 10.0, -5.0, 100.0, 80.0);
    expectRect(other, 200.0, 0.0, 100.0, 80.0);
    EXPECT_NEAR(middle(edge).x, 105.0, 0.01);
    EXPECT_NEAR(middle(edge).y, 35.0, 0.01);
    EXPECT_NEAR(middle(outside).x, 250.0, 0.01);
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Move Artboard");
    document_.undoStack().undo();
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    EXPECT_NEAR(middle(edge).x, 95.0, 0.01);

    document_.moveArtboard(first_, 10.0, 0.0, false);
    expectRect(first_, 10.0, 0.0, 100.0, 80.0);
    EXPECT_NEAR(middle(edge).x, 95.0, 0.01) << "without the artwork";
}

TEST_F(Artboards, movingAnEmptyOneOrOneWithLockedArtworkMovesTheArtboardAlone) {
    const NodeRef empty = document_.addArtboard(BLRect(200.0, 0.0, 100.0, 80.0));
    document_.moveArtboard(empty, 5.0, 5.0);
    expectRect(empty, 205.0, 5.0, 100.0, 80.0);
    document_.setObjectLocked(layer_, true);
    const auto before = document_.artwork()->shapes().size();
    document_.moveArtboard(first_, 5.0, 5.0);
    expectRect(first_, 5.0, 5.0, 100.0, 80.0);
    EXPECT_EQ(document_.artwork()->shapes().size(), before);
    EXPECT_TRUE(document_.artworkOn(first_).size() == 1u) << "the circle stayed at 50, 40";
}

TEST_F(Artboards, aMoveIsRefusedWhileAnExpressionDrivesThePlace) {
    document_.setGraphExpression(first_, "x", "10+5");
    const std::size_t depth = document_.undoStack().depth();
    EXPECT_THROW(document_.moveArtboard(first_, 10.0, 0.0), std::runtime_error);
    EXPECT_EQ(document_.undoStack().depth(), depth);
    document_.moveArtboard(first_, 0.0, 10.0);
    EXPECT_DOUBLE_EQ(document_.artboard(first_).rect.y, 10.0) << "y is free";
    EXPECT_THROW(document_.duplicateArtboard(first_, 10.0, 0.0), std::runtime_error);
    EXPECT_EQ(document_.artboards().size(), 1u) << "the copy went again";
    EXPECT_EQ(document_.artworkOn(first_).size(), 1u);
}

TEST_F(Artboards, aDuplicateHasItsOwnNameAndArtworkAndIsOneUndoStep) {
    const std::size_t depth = document_.undoStack().depth();
    const auto copy = document_.duplicateArtboard(first_, 160.0, 0.0);
    expectRect(copy.artboard, 160.0, 0.0, 100.0, 80.0);
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    EXPECT_EQ(copy.artwork.size(), 1u);
    EXPECT_EQ(document_.artworkOn(first_).size(), 1u);
    EXPECT_EQ(document_.artworkOn(copy.artboard).size(), 1u);
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1", "Artboard 1 copy"}));
    EXPECT_EQ(document_.undoStack().depth(), depth + 1);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Duplicate Artboard");
    const auto bare = document_.duplicateArtboard(first_, 0.0, 200.0, false);
    EXPECT_TRUE(bare.artwork.empty());
    EXPECT_EQ(labels().back(), "Artboard 1 copy 2");
    document_.undoStack().undo();
    document_.undoStack().undo();
    EXPECT_EQ(labels(), (std::vector<std::string>{"Artboard 1"}));
    ASSERT_NE(document_.artwork(), nullptr);
    EXPECT_EQ(document_.artwork()->shapes().size(), 1u);
}

TEST_F(Artboards, fittingAndTurningAreOneUndoStepEach) {
    document_.fitArtboardToArt(first_);
    expectRect(first_, 30.0, 20.0, 40.0, 40.0);
    EXPECT_EQ(document_.undoStack().undoDescription(), "Fit Artboard");
    document_.undoStack().undo();
    document_.turnArtboard(first_);
    expectRect(first_, 0.0, 0.0, 80.0, 100.0);
    document_.undoStack().undo();
    expectRect(first_, 0.0, 0.0, 100.0, 80.0);
    const NodeRef empty = document_.addArtboard(BLRect(200.0, 0.0, 100.0, 80.0));
    EXPECT_THROW(document_.fitArtboardToArt(empty), std::runtime_error);
}

TEST_F(Artboards, aFreePlaceLiesRightOfWhatIsInTheWay) {
    document_.addArtboard(BLRect(150.0, 0.0, 100.0, 80.0));
    const BLRect free = document_.freeArtboardPlace(BLRect(20.0, 10.0, 50.0, 50.0));
    EXPECT_DOUBLE_EQ(free.x, 310.0);
    EXPECT_DOUBLE_EQ(free.y, 10.0);
    EXPECT_DOUBLE_EQ(document_.freeArtboardPlace(BLRect(0.0, 500.0, 50.0, 50.0)).x, 0.0);
}

TEST_F(Artboards, anActiveArtboardChangeIsFired) {
    const NodeRef other = document_.addArtboard(BLRect(200.0, 0.0, 100.0, 80.0));
    int fired = 0;
    document_.onActiveArtboardChanged.add([&fired](SketchDocument&) {
        ++fired;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    document_.setActiveArtboard(other);
    EXPECT_EQ(fired, 1);
}
