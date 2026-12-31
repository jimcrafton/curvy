// Placing pictures, the Node panel's image section and the commands on images (DG-53).
#include "curvy/document/pagesnapshot.h"
#include "curvy/document/picture.h"
#include "curvy/services/commandregistry.h"
#include "curvy/ui/canvas/canvasview.h"
#include "curvy/ui/graph/graphview.h"
#include "curvy/ui/panels/imagesection.h"
#include "curvy/ui/panels/nodepanel.h"
#include "curvy/ui/panels/outlinetree.h"
#include "curvy/ui/workspace/documentscontroller.h"
#include "curvy/ui/workspace/workspacecontroller.h"
#include "testsupport.h"

#include <newui/dialogs.h>
#include <newui/dragndrop.h>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using curvy::ImageSection;
using curvy::NodeRef;
using curvy::SketchDocument;
namespace fs = std::filesystem;

namespace {

    std::string png(int width, int height, std::uint32_t colour) {
        BLImage image(width, height, BL_FORMAT_PRGB32);
        BLContext ctx(image);
        ctx.clear_all();
        ctx.fill_all(BLRgba32(colour));
        ctx.end();
        return curvy::encodePng(image);
    }

    class PicturesUiTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            folder_ = curvytest::tempFile((std::string("curvyPicturesUi_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()).c_str());
            fs::remove_all(folder_);
            fs::create_directories(folder_);
            write("photo one.png", png(60, 30, 0xFFFF0000u));
            write("second.png", png(20, 20, 0xFF00FF00u));
            window().newDocument("Pictures", 600.0f, 600.0f);
        }
        void TearDown() override {
            std::error_code ignored;
            fs::remove_all(folder_, ignored);
            WorkspaceTest::TearDown();
        }
        void write(const char* name, const std::string& bytes) { std::ofstream(folder_ / name, std::ios::binary) << bytes; }
        std::string file(const char* name) const { return (folder_ / name).u8string(); }
        SketchDocument& document() { return window().document(); }
        curvy::DocumentsController& controller() {
            for (newui::Component* component : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<curvy::DocumentsController*>(component)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no DocumentsController");
        }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        std::string said() { return window().workspace().hintKeys(); }
        void untilIdle(const std::function<void()>& task) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([this, &loop, &task]() {
                task();
                loop.postDelayed(std::chrono::milliseconds(20), [this, &loop]() {
                    if (window().busy() || window().activity().tasks().pending() > 0) {
                        return false;
                    }
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }
        NodeRef placeOne(bool linked = false) {
            untilIdle([&] { controller().placePictures({file("photo one.png")}, linked, BLPoint(300, 200)); });
            const std::vector<NodeRef> images = document().images();
            return images.empty() ? curvy::kNoNode : images.back();
        }

        fs::path folder_;
    };

}

TEST_F(PicturesUiTest, placedPicturesAreOneStepAndSelected) {
    const std::size_t before = document().undoStack().depth();
    untilIdle([&] { controller().placePictures({file("photo one.png"), file("nothing.png"), file("second.png")}, false, BLPoint(300, 200)); });
    ASSERT_EQ(2u, document().images().size());
    EXPECT_EQ(before + 1, document().undoStack().depth());
    EXPECT_EQ("Place 3 pictures", document().undoStack().undoDescription());
    EXPECT_EQ(document().images(), selection().items());
    EXPECT_NE(std::string::npos, said().find("Placed 3 pictures with 1 warning")) << said();
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ASSERT_TRUE(SketchDocument::copiedItemsBounds(document().copyItems({document().images()[0]}), x0, y0, x1, y1));
    EXPECT_NEAR(270, x0, 0.01);
    EXPECT_NEAR(330, x1, 0.01);
    EXPECT_NEAR(200, (y0 + y1) / 2, 0.01);
    document().undoStack().undo();
    EXPECT_TRUE(document().images().empty());
}

TEST_F(PicturesUiTest, placeTakesAPictureToo) {
    untilIdle([&] { controller().placeFile(file("second.png"), BLPoint(100, 100)); });
    ASSERT_EQ(1u, document().images().size());
    EXPECT_EQ("Placed second.png", said());
    EXPECT_FALSE(window().commands().find("file.placeImage")->planned);
}

TEST_F(PicturesUiTest, aFileThatIsNoPictureChangesNothing) {
    write("bad.png", "not a picture");
    const std::size_t before = document().undoStack().depth();
    untilIdle([&] { controller().placePictures({file("bad.png")}, false, BLPoint(0, 0)); });
    EXPECT_EQ(0u, said().find("bad.png was not placed: ")) << said();
    EXPECT_EQ(before, document().undoStack().depth());
}

TEST_F(PicturesUiTest, filesDroppedOnTheCanvasArePlaced) {
    newui::DropTarget* target = window().canvas().dropTarget();
    ASSERT_NE(nullptr, target);
    untilIdle([&] { target->onFilesDropped(*target, {(folder_ / "photo one.png").wstring()}); });
    EXPECT_EQ(1u, document().images().size());
    controller().placeDropped({file("notes.txt")}, BLPoint(0, 0));
    EXPECT_EQ(0u, said().find("Cannot place notes.txt")) << said();
}

TEST_F(PicturesUiTest, theSectionShowsAndEditsTheImage) {
    const NodeRef image = placeOne();
    ImageSection& section = window().nodePanel().imageSection();
    ASSERT_TRUE(section.isVisible());
    EXPECT_EQ("photo one.png", section.fileText());
    EXPECT_EQ("60 \xC3\x97 30, embedded", section.storeText());
    EXPECT_EQ("", section.missingText());
    EXPECT_FALSE(section.embedButton().isEnabled());
    const NodeRef inner = document().imageNodeOf(image);
    const std::size_t before = document().undoStack().depth();
    section.slider(ImageSection::Opacity).setValue(70.0f);
    section.slider(ImageSection::Opacity).setValue(40.0f);
    EXPECT_NEAR(0.4f, document().node(inner).getFloat("opacity"), 1e-4f);
    EXPECT_EQ(before, document().undoStack().depth());
    section.finishSlide();
    EXPECT_EQ(before + 1, document().undoStack().depth());
    EXPECT_EQ("Set Opacity", document().undoStack().undoDescription());
    section.slider(ImageSection::CropRight).setValue(25.0f);
    section.finishSlide();
    EXPECT_NEAR(0.25f, document().node(inner).getFloat("cropRight"), 1e-4f);
    section.setSmoothing(false);
    EXPECT_EQ(0.0f, document().node(inner).getFloat("smoothing"));
    document().undoStack().undo();
    EXPECT_EQ(1.0f, document().node(inner).getFloat("smoothing"));
    selection().clear();
    EXPECT_FALSE(section.isVisible());
}

TEST_F(PicturesUiTest, replacingAndRelinkingAskWithAFileDialogThatIsAnnounced) {
    selection().set(placeOne(true));
    ASSERT_TRUE(document().save(file("drawing.curvy")));
    fs::remove(folder_ / "photo one.png");
    window().newDocument("Other", 100.0f, 100.0f);
    untilIdle([&] { controller().openFile(file("drawing.curvy")); });
    selection().set(document().images()[0]);
    std::vector<std::string> asked;
    newui::Connection connection = newui::Dialog::onFileDialogOpening().add([&](newui::FileDialogRequest& request) {
        asked.push_back(request.options.title);
        request.cancelled = true;
        return newui::SyncReturn(newui::SyncReturn::Handled);
    });
    window().runCommand("image.relink");
    window().runCommand("image.replace");
    connection.disconnect();
    EXPECT_EQ((std::vector<std::string>{"Find photo one.png", "Replace the picture"}), asked);
}

TEST_F(PicturesUiTest, aLinkedImageIsEmbeddedAndAMissingOneMarked) {
    const NodeRef image = placeOne(true);
    ImageSection& section = window().nodePanel().imageSection();
    EXPECT_EQ("60 \xC3\x97 30, linked", section.storeText());
    ASSERT_TRUE(section.embedButton().isEnabled());
    section.embedButton().onClick(section.embedButton());
    EXPECT_EQ("60 \xC3\x97 30, embedded", section.storeText());
    EXPECT_EQ("Embedded 1 picture", said());
    document().undoStack().undo();
    EXPECT_EQ(file("photo one.png"), document().node(document().imageNodeOf(image)).getString("file"));

    ASSERT_TRUE(document().save(file("drawing.curvy")));
    window().newDocument("Other", 100.0f, 100.0f);
    fs::remove(folder_ / "photo one.png");
    untilIdle([&] { controller().openFile(file("drawing.curvy")); });
    ASSERT_EQ(1u, document().images().size());
    selection().set(document().images()[0]);
    EXPECT_EQ("The file is missing", section.missingText());
    EXPECT_NE(std::string::npos, said().find("is missing")) << said();
    EXPECT_FALSE(section.embedButton().isEnabled());
}

TEST_F(PicturesUiTest, theCommandsNeedAnImage) {
    const curvy::CommandRegistry::Entry* embed = window().commands().find("image.embed");
    ASSERT_NE(nullptr, embed);
    EXPECT_FALSE(embed->enabled());
    placeOne();
    EXPECT_TRUE(embed->enabled());
    EXPECT_TRUE(window().commands().find("image.replace")->enabled());
    EXPECT_TRUE(window().commands().find("file.saveAs")->enabled());
}

TEST_F(PicturesUiTest, aClickOnAClearPartGoesThroughWhenTheSettingSays) {
    write("clear.png", png(60, 60, 0x00000000u));
    untilIdle([&] { controller().placePictures({file("clear.png")}, false, BLPoint(300, 200)); });
    ASSERT_EQ(1u, document().images().size());
    curvy::CanvasView& canvas = window().canvas();
    const BLPoint shown = canvas.toView(BLPoint(300, 200));
    const newui::Point at(float(shown.x), float(shown.y));
    EXPECT_TRUE(canvas.shapeAt(at, 3.0f).has_value());
    canvas.setPickThroughClear(true);
    EXPECT_FALSE(canvas.shapeAt(at, 3.0f).has_value());
}

TEST_F(PicturesUiTest, aTraceImageIsMadeAnImage) {
    ASSERT_NE(nullptr, window().commands().find("trace.toImage"));
    EXPECT_FALSE(window().commands().find("trace.toImage")->enabled());
    document().addTraceImage(file("photo one.png"));
    document().addTraceImage(file("second.png"));
    const std::size_t before = document().undoStack().depth();
    window().runCommand("trace.toImage");
    EXPECT_EQ("Choose a trace image with the Trace image tool first", said());
    EXPECT_EQ(before, document().undoStack().depth());
    document().removeTraceImage(0);
    window().runCommand("trace.toImage");
    ASSERT_EQ(1u, document().images().size());
    EXPECT_EQ("second.png is an image in the drawing now", said());
    EXPECT_TRUE(document().trace().images().empty());
    EXPECT_EQ(before + 2, document().undoStack().depth());
    EXPECT_EQ("Trace Image to Image", document().undoStack().undoDescription());
    EXPECT_EQ(document().images(), selection().items());
}
