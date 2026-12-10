#include "curvy/document/sizetext.h"
#include "curvy/document/sketchdocument.h"
#include "curvy/ui/tools/tooloptionscard.h"
#include "curvy/document/traceimage.h"
#include "curvy/ui/tools/traceimagetool.h"
#include "curvy/base/units.h"
#include "curvy/document/tracelayer.h"

#include "testowner.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>

#include <filesystem>

using curvy::TraceImage;

namespace {

    // A small solid PNG on disk, so the loader and the placement have a real file to read.
    std::filesystem::path makeImage(const char* name, int width, int height) {
        const std::filesystem::path path = curvytest::tempFile(name);
        BLImage image(width, height, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.set_fill_style(BLRgba32(0xFF3070C0u));
        ctx.fill_all();
        ctx.end();
        image.write_to_file(path.u8string().c_str());
        return path;
    }

}

TEST(TraceImage, theBoxIsMovedScaledAndDraggedByACornerInProportion) {
    TraceImage image;
    image.x = 10.0;
    image.y = 20.0;
    image.width = 100.0;
    image.height = 50.0;
    EXPECT_TRUE(image.valid());
    EXPECT_TRUE(image.contains(BLPoint(60.0, 40.0)));
    EXPECT_FALSE(image.contains(BLPoint(5.0, 40.0)));

    const TraceImage moved = image.translated(5.0, -5.0);
    EXPECT_EQ(15.0, moved.x);
    EXPECT_EQ(15.0, moved.y);

    const TraceImage sized = image.withSize(200.0, 30.0);
    EXPECT_EQ(10.0, sized.x) << "the top left corner stays";
    EXPECT_EQ(20.0, sized.y);
    EXPECT_EQ(200.0, sized.width);
    EXPECT_EQ(30.0, sized.height);
    EXPECT_EQ(image, image.withSize(0.0, 30.0)) << "a size that is not positive changes nothing";
    EXPECT_GE(image.withSize(0.001, 0.001).width, TraceImage::kMinSize);

    const TraceImage dragged = image.withCornerAt(TraceImage::Corner::BottomRight, BLPoint(210.0, 50.0));
    EXPECT_EQ(10.0, dragged.x) << "the opposite corner stays";
    EXPECT_EQ(20.0, dragged.y);
    EXPECT_DOUBLE_EQ(200.0, dragged.width);
    EXPECT_DOUBLE_EQ(100.0, dragged.height) << "the proportions are kept";
    const TraceImage flipped = image.withCornerAt(TraceImage::Corner::TopLeft, BLPoint(-90.0, -30.0));
    EXPECT_DOUBLE_EQ(110.0, flipped.x + flipped.width) << "the bottom right corner stays";
    EXPECT_DOUBLE_EQ(70.0, flipped.y + flipped.height);
    EXPECT_GE(image.withCornerAt(TraceImage::Corner::BottomRight, BLPoint(10.0, 20.0)).width, TraceImage::kMinSize);
}

TEST(TraceImage, loadReadsThePixelsAndAMissingFileIsRefused) {
    const std::filesystem::path path = makeImage("curvyTraceImageLoad.png", 40, 20);
    TraceImage image;
    std::string error;
    ASSERT_TRUE(TraceImage::load(path.u8string(), image, &error)) << error;
    EXPECT_TRUE(image.loaded());
    EXPECT_EQ(40, image.pixelWidth);
    EXPECT_EQ(20, image.pixelHeight);
    EXPECT_EQ(40.0, image.width);
    EXPECT_FALSE(TraceImage::load((path.parent_path() / "noSuchPicture.png").u8string(), image, &error));
    EXPECT_FALSE(error.empty());
    std::filesystem::remove(path);
}

TEST(TraceImage, paintDrawsThePictureAtItsBoxAndAHiddenOneNothing) {
    const std::filesystem::path path = makeImage("curvyTraceImagePaint.png", 40, 20);
    TraceImage image;
    ASSERT_TRUE(TraceImage::load(path.u8string(), image));
    image.x = 10.0;
    image.y = 10.0;
    image.opacity = 1.0;
    BLImage target(100, 60, BL_FORMAT_PRGB32);
    {
        BLContext ctx(target);
        ctx.clear_all();
        image.paint(ctx, BLPoint(0.0, 0.0), 1.0);
        image.visible = false;
        image.x = 60.0;
        image.paint(ctx, BLPoint(0.0, 0.0), 1.0);
        ctx.end();
    }
    BLImageData data;
    target.get_data(&data);
    const auto pixel = [&data](int x, int y) {
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(y) * data.stride)[x];
    };
    EXPECT_EQ(0xFF3070C0u, pixel(20, 20));
    EXPECT_EQ(0u, pixel(5, 5));
    EXPECT_EQ(0u, pixel(70, 20)) << "a hidden picture is not drawn";
    std::filesystem::remove(path);
}

TEST(TraceImageDocument, placingFitsCentresAndIsOneUndoStep) {
    const std::filesystem::path path = makeImage("curvyTraceImagePlace.png", 2000, 1000);
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 800.0f);
    EXPECT_EQ(0u, document.addTraceImage(path.u8string()));
    const TraceImage& placed = document.trace().images()[0];
    EXPECT_NEAR(540.0, placed.width, 1e-9) << "fitted inside 90% of the page width";
    EXPECT_NEAR(270.0, placed.height, 1e-9);
    EXPECT_NEAR(30.0, placed.x, 1e-9);
    EXPECT_NEAR(265.0, placed.y, 1e-9);
    EXPECT_TRUE(document.trace().items().empty()) << "a picture is not a shape";

    document.undoStack().undo();
    EXPECT_TRUE(document.trace().images().empty());
    document.undoStack().redo();
    ASSERT_EQ(1u, document.trace().images().size());
    EXPECT_TRUE(document.trace().images()[0].loaded()) << "redo brings the pixels back with it";
    std::filesystem::remove(path);
}

TEST(TraceImageDocument, aSmallPictureIsNotEnlargedAndABadFileOrALockedLayerIsRefused) {
    const std::filesystem::path path = makeImage("curvyTraceImageSmall.png", 100, 50);
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 800.0f);
    document.addTraceImage(path.u8string());
    EXPECT_EQ(100.0, document.trace().images()[0].width);
    EXPECT_THROW(document.addTraceImage((path.parent_path() / "noSuchPicture.png").u8string()), std::runtime_error);
    EXPECT_EQ(1u, document.trace().images().size());
    EXPECT_THROW(document.removeTraceImage(3), std::runtime_error);

    document.setTraceLocked(true);
    EXPECT_THROW(document.addTraceImage(path.u8string()), std::runtime_error);
    EXPECT_THROW(document.removeTraceImage(0), std::runtime_error);
    document.setTraceLocked(false);
    std::filesystem::remove(path);
}

TEST(TraceImageDocument, settingABoxOrOpacityKeepsThePixelsAndUndoRestoresIt) {
    const std::filesystem::path path = makeImage("curvyTraceImageSet.png", 100, 50);
    TestOwner owner;
    auto& document = *owner.make<curvy::SketchDocument>();
    document.newBlank("Trace", 600.0f, 800.0f);
    document.addTraceImage(path.u8string());
    TraceImage image = document.trace().images()[0];
    image.x = 7.0;
    image.opacity = 0.25;
    image.pixels.reset();   // a script's copy that never had pixels
    document.setTraceImage(0, image);
    EXPECT_EQ(7.0, document.trace().images()[0].x);
    EXPECT_TRUE(document.trace().images()[0].loaded());
    image.width = -1.0;
    EXPECT_THROW(document.setTraceImage(0, image), std::runtime_error);
    document.undoStack().undo();
    EXPECT_NE(7.0, document.trace().images()[0].x);
    std::filesystem::remove(path);
}

TEST(TraceImageDocument, theLinkIsSavedRelativeAndAMissingFileKeepsItsBox) {
    const std::filesystem::path picture = makeImage("curvyTraceImageLink.png", 100, 50);
    const std::filesystem::path file = curvytest::tempFile("curvyTraceImageLink.curvy");
    {
        TestOwner scratch;
        auto& document = *scratch.make<curvy::SketchDocument>();
        document.newBlank("Trace", 600.0f, 800.0f);
        document.addTraceImage(picture.u8string());
        TraceImage image = document.trace().images()[0];
        image.opacity = 0.3;
        image.visible = false;
        document.setTraceImage(0, image);
        ASSERT_TRUE(document.save(file.u8string())) << document.lastError();
    }
    TestOwner owner;
    auto& loaded = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(loaded.load(file.u8string())) << loaded.lastError();
    ASSERT_EQ(1u, loaded.trace().images().size());
    const TraceImage& image = loaded.trace().images()[0];
    EXPECT_TRUE(image.loaded());
    EXPECT_EQ(0.3, image.opacity);
    EXPECT_FALSE(image.visible);
    EXPECT_EQ(std::filesystem::path(image.path).filename(), picture.filename());

    std::filesystem::remove(picture);
    auto& orphan = *owner.make<curvy::SketchDocument>();
    ASSERT_TRUE(orphan.load(file.u8string())) << orphan.lastError();
    ASSERT_EQ(1u, orphan.trace().images().size());
    EXPECT_FALSE(orphan.trace().images()[0].loaded());
    EXPECT_EQ(image.width, orphan.trace().images()[0].width) << "the place is kept for when the file comes back";
    std::filesystem::remove(file);
}

namespace {

    class TraceImageToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Trace", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
            canvas().zoomToFit(1.0f);
            picture_ = makeImage("curvyTraceImageTool.png", 200, 100);
            window().document().addTraceImage(picture_.u8string());   // 200 x 100 at (206, 346)
            window().runCommand("tool.traceImage");
        }
        void TearDown() override {
            std::filesystem::remove(picture_);
            WorkspaceTest::TearDown();
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        void drag(double x1, double y1, double x2, double y2) {
            window().pressed(pen_, at(x1, y1), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at((x1 + x2) / 2.0, (y1 + y2) / 2.0), newui::mbmLeftButton, 0);
            canvas().onMouseMove(canvas(), at(x2, y2), newui::mbmLeftButton, 0);
            canvas().onMouseUp(canvas(), at(x2, y2), newui::mbmLeftButton, 0);
        }
        void click(double x, double y) {
            window().pressed(pen_, at(x, y), newui::mbmLeftButton, 0);
            canvas().onMouseUp(canvas(), at(x, y), newui::mbmLeftButton, 0);
        }
        curvy::TraceImageTool& tool() { return static_cast<curvy::TraceImageTool&>(*window().tools().current()); }
        const TraceImage& image() { return window().document().trace().images()[0]; }

        newui::PenState pen_;
        std::filesystem::path picture_;
    };

}

TEST_F(TraceImageToolTest, aClickChoosesAPictureAndAClickAwayDropsIt) {
    EXPECT_FALSE(tool().chosen().has_value());
    click(300.0, 400.0);
    ASSERT_TRUE(tool().chosen().has_value());
    EXPECT_EQ(0u, *tool().chosen());
    click(500.0, 700.0);
    EXPECT_FALSE(tool().chosen().has_value());
}

TEST_F(TraceImageToolTest, theChosenPictureShowsAnOutlineAndFourHandles) {
    const BLPoint corner = canvas().toView(BLPoint(700.0, 900.0));
    BLImage target(int(corner.x) + 20, int(corner.y) + 20, BL_FORMAT_PRGB32);
    const auto painted = [this, &target](const BLPoint& view) {
        BLContext ctx(target);
        ctx.clear_all();
        window().tools().current()->paintOverlay(ctx);
        ctx.end();
        BLImageData data;
        target.get_data(&data);
        return reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(data.pixel_data) + std::ptrdiff_t(int(view.y)) * data.stride)[int(view.x)] >> 24;
    };
    const TraceImage box = image();
    const BLPoint edge = canvas().toView(BLPoint(box.x, box.y + box.height * 0.5));
    const BLPoint handle = canvas().toView(box.corner(TraceImage::Corner::BottomRight));
    EXPECT_EQ(0u, painted(edge)) << "nothing is chosen yet";
    click(300.0, 400.0);
    EXPECT_NE(0u, painted(edge)) << "the outline";
    EXPECT_NE(0u, painted(handle)) << "a corner handle";
    ASSERT_TRUE(tool().cornerAt(newui::Point(float(handle.x), float(handle.y))).has_value());
    EXPECT_EQ(TraceImage::Corner::BottomRight, *tool().cornerAt(newui::Point(float(handle.x), float(handle.y))));
}

TEST_F(TraceImageToolTest, aDragMovesThePictureInOneUndoStep) {
    const double x = image().x, y = image().y;
    drag(300.0, 400.0, 340.0, 380.0);
    EXPECT_NEAR(x + 40.0, image().x, 0.6);
    EXPECT_NEAR(y - 20.0, image().y, 0.6);
    window().document().undoStack().undo();
    EXPECT_NEAR(x, image().x, 1e-9);
    EXPECT_NEAR(y, image().y, 1e-9);
}

TEST_F(TraceImageToolTest, aDragFromACornerResizesInProportionAboutTheOppositeCorner) {
    click(300.0, 400.0);
    const TraceImage before = image();
    const BLPoint corner = before.corner(TraceImage::Corner::BottomRight);
    drag(corner.x, corner.y, corner.x + 100.0, corner.y + 10.0);
    EXPECT_NEAR(before.x, image().x, 1e-9) << "the top left stays";
    EXPECT_NEAR(before.width + 100.0, image().width, 0.6);
    EXPECT_NEAR(image().width / image().height, before.width / before.height, 1e-9);
}

TEST_F(TraceImageToolTest, deleteRemovesTheChosenPictureAndEscapeDropsADrag) {
    click(300.0, 400.0);
    const double x = image().x;
    window().pressed(pen_, at(300.0, 400.0), newui::mbmLeftButton, 0);
    canvas().onMouseMove(canvas(), at(340.0, 400.0), newui::mbmLeftButton, 0);
    EXPECT_TRUE(tool().busy());
    tool().keyDown({newui::vkEscape, 0});
    canvas().onMouseUp(canvas(), at(340.0, 400.0), newui::mbmLeftButton, 0);
    EXPECT_EQ(x, image().x) << "Escape dropped the drag";

    click(300.0, 400.0);
    EXPECT_TRUE(tool().keyDown({newui::vkDelete, 0}));
    EXPECT_TRUE(window().document().trace().images().empty());
    window().document().undoStack().undo();
    EXPECT_EQ(1u, window().document().trace().images().size());
}

TEST_F(TraceImageToolTest, aLockedLayerRefusesTheMove) {
    window().document().setTraceLocked(true);
    const double x = image().x;
    drag(300.0, 400.0, 340.0, 400.0);
    EXPECT_EQ(x, image().x);
}

TEST_F(TraceImageToolTest, theOptionsCardSetsTheOpacityOfTheChosenPicture) {
    click(300.0, 400.0);
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(4u, options.size());
    curvy::ToolOption& opacity = options[3];
    EXPECT_EQ("traceImageOpacity", opacity.id);
    EXPECT_TRUE(opacity.enabled());
    opacity.set(80.0);
    EXPECT_DOUBLE_EQ(0.8, image().opacity);
    click(500.0, 700.0);
    EXPECT_FALSE(opacity.enabled());
}

TEST_F(TraceImageToolTest, widthAndHeightAreTypedInTheDocumentUnitAndTheLockKeepsTheProportions) {
    click(300.0, 400.0);
    std::vector<curvy::ToolOption> options = tool().options();
    ASSERT_EQ(4u, options.size());
    curvy::ToolOption& width = options[0];
    curvy::ToolOption& height = options[1];
    curvy::ToolOption& lock = options[2];
    EXPECT_EQ("traceImageWidth", width.id);
    EXPECT_EQ(curvy::ToolOption::Kind::Text, width.kind);
    EXPECT_EQ(1.0, lock.get()) << "the proportions are locked at first";
    const TraceImage before = image();
    EXPECT_FALSE(width.text().empty());

    EXPECT_FALSE(width.setText("wide")) << "text that is not a length is refused";
    EXPECT_EQ(before, image());
    EXPECT_FALSE(width.setText("-5")) << "and so is a size that is not above zero";

    ASSERT_TRUE(width.setText("300pt"));
    EXPECT_NEAR(300.0, image().width, 1e-6);
    EXPECT_NEAR(300.0 * before.height / before.width, image().height, 1e-6) << "the height follows the lock";
    EXPECT_EQ(before.x, image().x) << "the top left corner stays";
    EXPECT_EQ(before.y, image().y);

    lock.set(0.0);
    const double keptHeight = image().height;
    ASSERT_TRUE(height.setText("100pt"));
    EXPECT_NEAR(100.0, image().height, 1e-6);
    EXPECT_NEAR(300.0, image().width, 1e-6) << "unlocked: only the height changed";
    EXPECT_NE(keptHeight, image().height);

    window().document().undoStack().undo();
    EXPECT_NEAR(keptHeight, image().height, 1e-6) << "one undo step per entry";
}

TEST_F(TraceImageToolTest, theWidthAndHeightRowsAreDimmedWithNothingChosenAndShowTheLengthWithItsUnit) {
    std::vector<curvy::ToolOption> options = tool().options();
    EXPECT_FALSE(options[0].enabled());
    EXPECT_TRUE(options[0].text().empty());
    click(300.0, 400.0);
    EXPECT_TRUE(options[0].enabled());
    EXPECT_NE(std::string::npos, options[0].text().find(curvy::units::name(window().document().units().length))) << options[0].text();
}

TEST_F(TraceImageToolTest, aSizeTypedInTheCardFieldIsAppliedWithEnterAndARefusedOneGoesBack) {
    window().runCommand("tool.traceImage");
    click(300.0, 400.0);
    curvy::ToolOptionsCard& card = window().optionsCard();
    ASSERT_TRUE(card.isOpen());
    auto* field = dynamic_cast<newui::TextField*>(card.controlOf(0));
    ASSERT_NE(nullptr, field);
    const TraceImage before = image();
    field->setText(L"300pt");
    (*field).onReturnPressed(*field);
    EXPECT_NEAR(300.0, image().width, 1e-6);
    EXPECT_EQ(card.textOf(0), curvy::sizetext::format(window().document(), image().width)) << "the field shows the stored size";
    const double width = image().width;
    field->setText(L"wide");
    (*field).onReturnPressed(*field);
    EXPECT_EQ(width, image().width);
    EXPECT_EQ(card.textOf(0), curvy::sizetext::format(window().document(), width)) << "a refused text goes back to the kept value";
    (void)before;
}

TEST_F(TraceImageToolTest, theCardStaysOpenAndShowsTheSizeOfWhatIsChosen) {
    window().runCommand("tool.traceImage");
    curvy::ToolOptionsCard& card = window().optionsCard();
    ASSERT_TRUE(card.isOpen()) << "choosing the tool opens the card";
    EXPECT_EQ("traceImage", card.toolId());
    click(300.0, 400.0);
    EXPECT_TRUE(card.isOpen()) << "a press on the canvas leaves it open";
    EXPECT_EQ(image().width > 0.0, !card.textOf(0).empty());
    drag(image().x + image().width, image().y + image().height, image().x + image().width + 80.0, image().y + image().height + 10.0);
    EXPECT_TRUE(card.isOpen());
    EXPECT_NE(std::string::npos, card.textOf(0).find(curvy::sizetext::format(window().document(), image().width))) << "the field follows a drag";
    window().runCommand("tool.traceSelect");
    EXPECT_EQ("traceSelect", card.toolId()) << "the other tool opens its own card";
    window().runCommand("tool.traceLine");
    EXPECT_FALSE(card.isOpen()) << "a tool without a size card closes it";
}

