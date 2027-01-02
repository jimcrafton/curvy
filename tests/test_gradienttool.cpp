#include "curvy/document/appearancenode.h"
#include "curvy/document/gradientedit.h"
#include "curvy/document/scrubtags.h"
#include "curvy/document/selectionmodel.h"
#include "curvy/ui/canvas/canvasinputcontroller.h"
#include "curvy/ui/swatches/colorcontroller.h"
#include "curvy/ui/swatches/fillstrokecard.h"
#include "curvy/ui/tools/gradienttool.h"
#include "testsupport.h"

#include <newui/keyboard_constants.h>
#include <newui/mouse_constants.h>
#include <newui/pen.h>
#include <newui/undostack.h>

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using curvy::Gradient;
    using curvy::NodeRef;
    using LookKind = curvy::SketchDocument::LookKind;

    // PN-12. Two grey rectangles on a 400 x 200 page at zoom 1: (20, 20) 100 x 60 and (200, 20) 100 x 120.
    class GradientToolTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Gradients", 400.0f, 200.0f);
            frame_.rootView().updateLayout();
            canvas().setZoom(1.0f);
            canvas().setPan(150.0f, 150.0f);
            layer_ = document().addLayer();
            first_ = rect(20.0f, 20.0f, 100.0f, 60.0f);
            second_ = rect(200.0f, 20.0f, 100.0f, 120.0f);
            window().runCommand("tool.gradient");
        }

        NodeRef rect(float x, float y, float w, float h) {
            curvy::SketchDocument::PathLook look;
            look.fill = newui::Color(0.5f, 0.5f, 0.5f, 1.0f);
            const NodeRef shape = document().addShape(layer_, "rect", {{"x", x}, {"y", y}, {"width", w}, {"height", h}}, look);
            return document().shapesAmong({shape}).front();
        }

        template <typename T>
        T& component() {
            for (newui::Component* each : frame_.rootView().components()) {
                if (auto* found = dynamic_cast<T*>(each)) {
                    return *found;
                }
            }
            throw std::runtime_error("the window has no such controller");
        }

        curvy::CanvasView& canvas() { return window().canvas(); }
        curvy::SketchDocument& document() { return window().document(); }
        curvy::SelectionModel& selection() { return window().graph().selectionModel(); }
        curvy::GradientTool& tool() { return dynamic_cast<curvy::GradientTool&>(*window().tools().current()); }
        curvy::GradientFocusModel& focus() { return component<curvy::CanvasInputController>().gradientFocus(); }
        curvy::FillStrokeCard& card() { return window().colorCard(); }
        std::size_t depth() { return document().undoStack().depth(); }

        newui::Point at(double x, double y) {
            const BLPoint p = canvas().toView(BLPoint(x, y));
            return newui::Point(float(p.x), float(p.y));
        }
        static newui::Point point(const BLPoint& p) { return newui::Point(float(p.x), float(p.y)); }
        void press(const newui::Point& p, std::uint32_t keys = 0) { window().pressed(pen_, p, newui::mbmLeftButton, keys); }
        void moveTo(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseMove(canvas(), p, newui::mbmLeftButton, keys); }
        void release(const newui::Point& p, std::uint32_t keys = 0) { canvas().onMouseUp(canvas(), p, newui::mbmLeftButton, keys); }
        void drag(const newui::Point& from, const newui::Point& to, std::uint32_t keys = 0) {
            press(from, keys);
            moveTo(newui::Point((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f), keys);
            moveTo(to, keys);
            release(to, keys);
        }
        void click(const newui::Point& p, std::uint32_t keys = 0) {
            press(p, keys);
            release(p, keys);
        }
        Gradient fill(const NodeRef& shape) {
            const std::optional<Gradient> found = document().shapeGradient(shape, LookKind::Fill);
            if (!found) {
                throw std::runtime_error("the fill is one colour");
            }
            return *found;
        }
        curvy::GradientTool::Handles handles() {
            const auto found = tool().handles();
            if (!found) {
                throw std::runtime_error("no handles");
            }
            return *found;
        }
        static void expectAxis(const Gradient& g, double x0, double y0, double x1, double y1) {
            EXPECT_NEAR(x0, g.startX, 1e-3);
            EXPECT_NEAR(y0, g.startY, 1e-3);
            EXPECT_NEAR(x1, g.endX, 1e-3);
            EXPECT_NEAR(y1, g.endY, 1e-3);
        }
        static void expectAt(const BLPoint& p, const newui::Point& q) {
            EXPECT_NEAR(p.x, q.x, 0.05);
            EXPECT_NEAR(p.y, q.y, 0.05);
        }

        newui::PenState pen_;
        NodeRef layer_, first_, second_;
    };

}

TEST_F(GradientToolTest, aClickOnlySelectsAndADragMakesTheColourAGradientInOneStep) {
    const std::size_t before = depth();
    click(at(50.0, 50.0));
    EXPECT_EQ(1u, selection().items().size());
    EXPECT_FALSE(tool().handles().has_value()) << "one colour has no axis";
    EXPECT_EQ(before, depth());

    drag(at(40.0, 50.0), at(100.0, 50.0));
    const Gradient g = fill(first_);
    EXPECT_EQ(Gradient::Kind::Linear, g.kind);
    EXPECT_EQ(Gradient::Axis::Box, g.axis);
    expectAxis(g, 0.2, 0.5, 0.8, 0.5);
    ASSERT_EQ(2u, g.stops.size());
    EXPECT_NEAR(0.5, g.stops[0].r, 1e-3);
    EXPECT_NEAR(1.0, g.stops[1].r, 1e-3);
    EXPECT_EQ(before + 1, depth());
    expectAt(handles().start, at(40.0, 50.0));
    expectAt(handles().end, at(100.0, 50.0));

    document().undoStack().undo();
    EXPECT_FALSE(document().shapeGradient(first_, LookKind::Fill).has_value());
}

TEST_F(GradientToolTest, aDragOnAShapeThatIsNotSelectedWorksAtOnce) {
    drag(at(210.0, 80.0), at(290.0, 80.0));
    expectAxis(fill(second_), 0.1, 0.5, 0.9, 0.5);
    EXPECT_FALSE(document().shapeGradient(first_, LookKind::Fill).has_value());
}

TEST_F(GradientToolTest, theEndsAreDraggedAndShiftKeeps45Degrees) {
    drag(at(40.0, 50.0), at(100.0, 50.0));
    const std::size_t before = depth();
    drag(point(handles().end), at(70.0, 74.0), newui::kmShift);
    const Gradient g = fill(first_);
    const double dx = (g.endX - g.startX) * 100.0, dy = (g.endY - g.startY) * 60.0;
    EXPECT_NEAR(dx, dy, 1e-2);
    drag(point(handles().start), at(30.0, 30.0));
    expectAt(handles().start, at(30.0, 30.0));
    EXPECT_NEAR(g.endX, fill(first_).endX, 1e-3) << "the other end stays";
    EXPECT_EQ(before + 2, depth());
}

TEST_F(GradientToolTest, escapeTakesADragBack) {
    drag(at(40.0, 50.0), at(100.0, 50.0));
    const std::size_t before = depth();
    press(point(handles().end));
    moveTo(at(80.0, 30.0));
    EXPECT_NEAR(0.6, fill(first_).endX, 1e-3) << "it is shown while it is dragged";
    component<curvy::CanvasInputController>().toolKeyDown(newui::vkEscape, 0);
    release(at(80.0, 30.0));
    expectAxis(fill(first_), 0.2, 0.5, 0.8, 0.5);
    EXPECT_EQ(before, depth());
}

TEST_F(GradientToolTest, aRadialOnesCentreMovesItWholeAndItsSizeAcrossHasAHandle) {
    drag(at(70.0, 50.0), at(100.0, 50.0));
    Gradient g = fill(first_);
    g.kind = Gradient::Kind::Radial;
    document().setShapeGradient(first_, LookKind::Fill, g);
    ASSERT_TRUE(handles().aspect.has_value());
    EXPECT_NEAR(30.0, std::hypot(handles().aspect->x - handles().start.x, handles().aspect->y - handles().start.y), 0.05);

    drag(point(handles().start), at(60.0, 40.0));
    expectAt(handles().start, at(60.0, 40.0));
    expectAt(handles().end, at(90.0, 40.0));

    drag(point(*handles().aspect), at(60.0, 55.0));
    EXPECT_NEAR(0.5, fill(first_).aspect, 1e-3);
    expectAt(*handles().aspect, at(60.0, 55.0));
}

TEST_F(GradientToolTest, stopsAreAddedMovedCopiedAndDroppedEachInOneStep) {
    drag(at(20.0, 50.0), at(120.0, 50.0));
    std::size_t steps = depth();
    click(at(50.0, 50.0));
    ASSERT_EQ(3u, fill(first_).stops.size());
    EXPECT_NEAR(0.3, fill(first_).stops[1].offset, 1e-3);
    EXPECT_NEAR(0.65, fill(first_).stops[1].r, 1e-2) << "the colour the gradient has there";
    EXPECT_EQ(1u, focus().stop());
    EXPECT_EQ(++steps, depth());

    const auto across = [&](double offset) { return newui::Point(float(at(20.0 + 100.0 * offset, 50.0).x), handles().stops[0].y); };
    drag(across(0.3), across(0.6));
    EXPECT_NEAR(0.6, fill(first_).stops[1].offset, 1e-3);
    EXPECT_EQ(++steps, depth());

    drag(across(0.6), across(0.8), newui::kmAlt);
    ASSERT_EQ(4u, fill(first_).stops.size());
    EXPECT_NEAR(0.6, fill(first_).stops[1].offset, 1e-3);
    EXPECT_NEAR(0.8, fill(first_).stops[2].offset, 1e-3);
    EXPECT_EQ(fill(first_).stops[1].r, fill(first_).stops[2].r);
    EXPECT_EQ(++steps, depth());

    drag(across(0.8), at(100.0, 120.0));
    EXPECT_EQ(3u, fill(first_).stops.size()) << "dragged off the line";
    EXPECT_EQ(++steps, depth());

    click(across(0.6));
    EXPECT_EQ(steps, depth()) << "a click on a stop only chooses it";
    component<curvy::CanvasInputController>().toolKeyDown(newui::vkDelete, 0);
    EXPECT_EQ(2u, fill(first_).stops.size());
    EXPECT_EQ(++steps, depth());
    component<curvy::CanvasInputController>().toolKeyDown(newui::vkDelete, 0);
    EXPECT_EQ(2u, fill(first_).stops.size()) << "two stay";
    EXPECT_TRUE(document().hasNode(first_)) << "Delete is the stop's, not the shape's";
}

TEST_F(GradientToolTest, severalShapesEachTheirOwnOrOneAcrossThem) {
    selection().set(first_);
    selection().add(second_);
    selection().setPrimary(first_);
    const std::size_t before = depth();
    drag(at(20.0, 50.0), at(120.0, 50.0));
    expectAxis(fill(first_), 0.0, 0.5, 1.0, 0.5);
    expectAxis(fill(second_), 0.0, 0.5, 1.0, 0.5);
    EXPECT_EQ(before + 1, depth());
    EXPECT_EQ(2u, selection().items().size()) << "a drag on a selected shape keeps the selection";

    focus().setAcross(true);
    EXPECT_EQ(before + 2, depth()) << "those there become one";
    drag(at(60.0, 40.0), at(290.0, 40.0));
    for (const NodeRef& shape : {first_, second_}) {
        EXPECT_EQ(Gradient::Axis::User, fill(shape).axis);
        expectAxis(fill(shape), 60.0, 40.0, 290.0, 40.0);
    }
    EXPECT_EQ(before + 3, depth());
}

TEST_F(GradientToolTest, theHandlesAreWhereATurnedShapesGradientIs) {
    drag(at(20.0, 50.0), at(120.0, 50.0));
    document().setShapeTransform(first_, {{"rot", 90.0f}});
    const BLPoint start = handles().start, end = handles().end;
    EXPECT_NEAR(start.x, end.x, 0.1);
    EXPECT_NEAR(100.0, std::abs(end.y - start.y), 0.1);
    const newui::Point to(float(end.x + 10.0), float(end.y));
    drag(point(end), to);
    expectAt(handles().end, to);
}

TEST_F(GradientToolTest, theStrokesGradientIsItsOwn) {
    document().setShapeLook(first_, LookKind::Stroke, {{"width", 6.0f}, {"r", 1.0f}});
    focus().setPart(LookKind::Stroke);
    drag(at(40.0, 50.0), at(100.0, 50.0));
    EXPECT_TRUE(document().shapeGradient(first_, LookKind::Stroke).has_value());
    EXPECT_FALSE(document().shapeGradient(first_, LookKind::Fill).has_value());
}

TEST_F(GradientToolTest, aDoubleClickOnAStopOpensTheCardOnItAndThePickerColoursIt) {
    drag(at(20.0, 50.0), at(120.0, 50.0));
    click(at(70.0, 50.0));
    window().doubleClicked(pen_, point(handles().stops[1]), newui::mbmLeftButton, 0);
    ASSERT_TRUE(card().isOpen());
    EXPECT_EQ(1u, card().bar().selected());
    const std::size_t before = depth();
    card().picker().applyColor(1.0, 0.0, 0.0, 1.0);
    EXPECT_EQ(before + 1, depth());
    const Gradient g = fill(first_);
    ASSERT_EQ(3u, g.stops.size()) << "the paint stays a gradient";
    EXPECT_NEAR(1.0, g.stops[1].r, 1e-3);
    EXPECT_NEAR(0.0, g.stops[1].g, 1e-3);
    EXPECT_NEAR(0.5, g.stops[0].g, 1e-3) << "the others keep their colour";
}

TEST_F(GradientToolTest, theCardChoosesTheKindReversesAndDragsStops) {
    selection().set(first_);
    window().runCommand("card.color");
    frame_.rootView().updateLayout();
    const auto view = [&](const char* name) { return frame_.rootView().findView(name); };
    EXPECT_TRUE(view("colorCardPaintRow")->isVisible());
    EXPECT_FALSE(view("colorCardBarRow")->isVisible());
    const float low = card().bounds().height();
    EXPECT_NEAR(curvy::FillStrokeCard::kHeadHeight + 32.0f + card().picker().bounds().height(), low, 0.5) << "room for the row at once";
    const auto pressButton = [&](const char* name) {
        auto& button = dynamic_cast<newui::ToolbarButton&>(*view(name));
        button.onClick.syncCall(button);
    };
    std::size_t steps = depth();
    pressButton("colorCardLinear");
    EXPECT_EQ(Gradient::Kind::Linear, fill(first_).kind);
    EXPECT_EQ(++steps, depth());
    EXPECT_TRUE(view("colorCardBarRow")->isVisible());
    EXPECT_FALSE(view("colorCardAcrossRow")->isVisible()) << "one shape";
    EXPECT_GT(card().bounds().height(), low);
    EXPECT_FALSE(window().colorController().chip(curvy::FillStrokeCard::Target::Fill).stops.empty()) << "the button shows the gradient";

    pressButton("colorCardReverse");
    EXPECT_NEAR(1.0, fill(first_).stops[0].r, 1e-3);
    EXPECT_NEAR(0.5, fill(first_).stops[1].r, 1e-3);
    EXPECT_EQ(++steps, depth());

    pressButton("colorCardRadial");
    EXPECT_EQ(Gradient::Kind::Radial, fill(first_).kind);
    EXPECT_EQ(++steps, depth());

    frame_.rootView().updateLayout();
    curvy::GradientBar& bar = card().bar();
    ASSERT_GT(bar.bounds().width(), 150.0f);
    bar.onMouseDown(bar, bar.barPosition(0.5), newui::mbmLeftButton, 0);
    bar.onMouseMove(bar, bar.barPosition(0.25), newui::mbmLeftButton, 0);
    bar.onMouseUp(bar, bar.barPosition(0.25), 0, 0);
    ASSERT_EQ(3u, fill(first_).stops.size());
    EXPECT_NEAR(0.25, fill(first_).stops[1].offset, 1e-2);
    EXPECT_EQ(1u, focus().stop()) << "the tool's chosen stop is the card's";
    EXPECT_EQ(++steps, depth());

    pressButton("colorCardSolid");
    EXPECT_FALSE(document().shapeGradient(first_, LookKind::Fill).has_value());
    EXPECT_EQ(++steps, depth());
    EXPECT_NEAR(low, card().bounds().height(), 0.5);
}

TEST_F(GradientToolTest, theCardsSwitchMakesOneGradientOfSeveralAndBack) {
    selection().set(first_);
    selection().add(second_);
    window().runCommand("card.color");
    window().colorController().setKind(curvy::FillStrokeCard::Target::Fill, Gradient::Kind::Linear);
    EXPECT_TRUE(frame_.rootView().findView("colorCardAcrossRow")->isVisible());
    const std::size_t before = depth();
    focus().setAcross(true);
    EXPECT_EQ(before + 1, depth());
    for (const NodeRef& shape : {first_, second_}) {
        ASSERT_EQ(Gradient::Axis::User, fill(shape).axis);
        EXPECT_NEAR(20.0, fill(shape).startX, 1e-2);
        EXPECT_NEAR(300.0, fill(shape).endX, 1e-2);
    }
    focus().setAcross(false);
    EXPECT_EQ(before + 2, depth());
    EXPECT_EQ(Gradient::Axis::Angle, fill(first_).axis);
    EXPECT_NEAR(0.0, fill(first_).angle, 1e-3);
}

TEST_F(GradientToolTest, aGradientSavedAsASwatchPaintsOthersAndALinkedOneIsFollowed) {
    drag(at(40.0, 50.0), at(100.0, 50.0));
    window().runCommand("card.color");
    const std::size_t palette = document().activePalette(), index = document().palettes()[palette].swatches.size();
    window().colorController().saveGradient();
    ASSERT_EQ(index + 1, document().palettes()[palette].swatches.size());
    const auto swatch = [&]() { return document().palettes()[palette].swatches[index]; };
    ASSERT_TRUE(swatch().gradient.has_value());
    document().setSwatchLinked(palette, index, true);

    selection().set(second_);
    const std::size_t before = depth();
    window().colorController().useSwatch(swatch());
    EXPECT_EQ(before + 1, depth());
    EXPECT_EQ(fill(first_).stops, fill(second_).stops);
    EXPECT_EQ(Gradient::Axis::Angle, fill(second_).axis) << "the axis is not the swatch's";
    std::vector<NodeRef> users;
    EXPECT_EQ(1u, document().swatchUse(palette, index, &users).rows) << "the first was not painted with it";

    Gradient changed = *swatch().gradient;
    changed.kind = Gradient::Kind::Radial;
    changed.stops[0].r = 1.0f;
    document().replaceSwatch(palette, index, curvy::Swatch::ofGradient(changed));
    EXPECT_EQ(Gradient::Kind::Radial, fill(second_).kind);
    EXPECT_EQ(1.0f, fill(second_).stops[0].r);
    EXPECT_EQ(Gradient::Kind::Linear, fill(first_).kind);
    document().undoStack().undo();
    EXPECT_EQ(Gradient::Kind::Linear, fill(second_).kind);

    drag(at(210.0, 110.0), at(290.0, 110.0));
    EXPECT_EQ(1u, document().swatchUse(palette, index).rows) << "a new axis keeps the tie";
    click(at(250.0, 110.0));
    ASSERT_EQ(3u, fill(second_).stops.size());
    EXPECT_EQ(0u, document().swatchUse(palette, index).rows) << "another stop does not";
    EXPECT_THROW(document().replaceSwatch(palette, index, curvy::Swatch{1.0f, 0.0f, 0.0f, 1.0f, ""}), std::runtime_error);

    const std::filesystem::path file = std::filesystem::temp_directory_path() / "curvyGradientSwatch.curvy";
    const curvy::Swatch saved = swatch();
    ASSERT_TRUE(document().save(file.u8string()));
    ASSERT_TRUE(document().load(file.u8string()));
    std::filesystem::remove(file);
    EXPECT_EQ(saved, swatch());
}

TEST_F(GradientToolTest, theChipScrubsTheAngleTheAspectAndTheChosenStop) {
    const auto keys = [&]() {
        std::string all;
        for (const curvy::ScrubEntry& entry : curvy::scrubEntries(document(), first_, curvy::ShapePart::Fill)) {
            all += entry.key;
        }
        return all;
    };
    const auto has = [&](char key) { return keys().find(key) != std::string::npos; };
    EXPECT_TRUE(has('H') && has('B')) << keys();
    EXPECT_FALSE(has('G') || has('A') || has('U')) << keys();
    Gradient g;
    g.stops = Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    document().setShapeGradient(first_, LookKind::Fill, g);
    EXPECT_TRUE(has('G') && has('U')) << keys();
    EXPECT_FALSE(has('A') || has('H')) << keys();
    g.kind = Gradient::Kind::Radial;
    g.axis = Gradient::Axis::Box;
    document().setShapeGradient(first_, LookKind::Fill, g);
    EXPECT_TRUE(has('A') && has('U')) << keys();
    EXPECT_FALSE(has('G')) << "the angle does not count with an axis of its own: " << keys();

    for (curvy::ScrubEntry entry : curvy::scrubEntries(document(), first_, curvy::ShapePart::Fill)) {
        if (entry.key == 'U') {
            entry.chooseStop(document(), 1);
            EXPECT_EQ(100.0, curvy::scrubValue(document(), entry));
            const std::size_t before = depth();
            document().setScrubValue(entry, 40.0);
            EXPECT_EQ(before + 1, depth());
            EXPECT_NEAR(0.4, fill(first_).stops[1].offset, 1e-6);
            entry.chooseStop(document(), 0);
            EXPECT_NEAR(40.0, entry.fit(70.0, false), 1e-6) << "not past the next stop";
        }
    }
}

TEST_F(GradientToolTest, anotherKindOrKeyedStopsUntieTheGradientSwatch) {
    Gradient g;
    g.stops = Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    const std::size_t palette = document().activePalette();
    const std::size_t index = document().addSwatch(palette, curvy::Swatch::ofGradient(g));
    document().setSwatchLinked(palette, index, true);
    const auto tied = [&]() { return document().swatchUse(palette, index).rows; };
    const auto use = [&]() { document().applyGradientSwatch({first_}, LookKind::Fill, document().palettes()[palette].swatches[index]); };
    use();
    ASSERT_EQ(1u, tied());
    const NodeRef look = document().lookNodeOf(first_, LookKind::Fill);
    document().setGraphFloats(look, {{"angle", 30.0f}}, "Angle");
    EXPECT_EQ(1u, tied()) << "the angle is the shape's own";
    document().setGraphFloats(look, {{"paint", 2.0f}}, "Kind");
    EXPECT_EQ(0u, tied());
    use();
    ASSERT_EQ(1u, tied());
    document().keyGraphParams({{look, curvy::AppearanceNode::stopsKeyParam}}, "Key Stops");
    EXPECT_EQ(0u, tied()) << "keys do not follow a swatch";
    document().undoStack().undo();
    EXPECT_EQ(1u, tied());
}

// PN-07. Where a point is on the first shape: fractions of (20, 20) 100 x 60.
TEST_F(GradientToolTest, pointsAreMovedAddedCopiedAndDroppedEachInOneStep) {
    Gradient g;
    g.kind = Gradient::Kind::Points;
    g.stops = Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    document().setShapeGradient(first_, LookKind::Fill, g);
    selection().set(first_);
    ASSERT_EQ(2u, handles().stops.size());
    ASSERT_EQ(2u, handles().rings.size());
    expectAt(handles().stops[0], at(45.0, 35.0));
    expectAt(handles().stops[1], at(95.0, 65.0));
    std::size_t steps = depth();

    drag(point(handles().stops[0]), at(40.0, 50.0));
    EXPECT_NEAR(0.2, fill(first_).stops[0].x, 1e-3);
    EXPECT_NEAR(0.5, fill(first_).stops[0].y, 1e-3);
    EXPECT_EQ(++steps, depth());

    // The chosen one's reach, in parts of the longer side.
    ASSERT_TRUE(handles().reach.has_value());
    expectAt(*handles().reach, at(85.0, 50.0));
    drag(point(*handles().reach), at(70.0, 50.0));
    EXPECT_NEAR(0.3, fill(first_).stops[0].radius, 1e-3);
    EXPECT_NEAR(0.2, fill(first_).stops[0].x, 1e-3);
    EXPECT_EQ(++steps, depth());

    drag(at(60.0, 72.0), at(100.0, 72.0));
    EXPECT_EQ(steps, depth()) << "there is no axis to draw";
    click(at(70.0, 30.0), newui::kmAlt);
    EXPECT_EQ(++steps, depth());
    ASSERT_EQ(3u, fill(first_).stops.size());
    const curvy::GradientStop added = fill(first_).stops[focus().stop()];
    EXPECT_NEAR(0.5, added.x, 1e-3);
    EXPECT_NEAR(1.0 / 6.0, added.y, 1e-3);
    EXPECT_NEAR(0.375, added.radius, 1e-3) << "the mean of the others";
    EXPECT_GT(added.g, 0.02f);
    EXPECT_LT(added.g, 0.98f) << "the colour the gradient has there";

    // Just outside the box it stays, far off it goes, and back again before the release it is there.
    const newui::Point there = point(handles().stops[focus().stop()]);
    press(there);
    moveTo(at(70.0, 10.0));
    EXPECT_EQ(3u, fill(first_).stops.size());
    moveTo(at(70.0, -30.0));
    EXPECT_EQ(2u, fill(first_).stops.size());
    moveTo(at(70.0, 40.0));
    EXPECT_EQ(3u, fill(first_).stops.size());
    moveTo(at(70.0, -30.0));
    release(at(70.0, -30.0));
    EXPECT_EQ(2u, fill(first_).stops.size());
    EXPECT_EQ(++steps, depth());
    drag(point(handles().stops[0]), at(70.0, -30.0));
    EXPECT_EQ(2u, fill(first_).stops.size()) << "two stay";
    document().undoStack().undo();

    drag(point(handles().stops[1]), at(60.0, 60.0), newui::kmAlt);
    EXPECT_EQ(3u, fill(first_).stops.size()) << "Alt-drag copies one";
    component<curvy::CanvasInputController>().toolKeyDown(newui::vkDelete, 0);
    EXPECT_EQ(2u, fill(first_).stops.size());

    window().doubleClicked(pen_, point(handles().stops[1]), newui::mbmLeftButton, 0);
    ASSERT_TRUE(card().isOpen());
    const curvy::GradientStop place = fill(first_).stops[1];
    card().picker().applyColor(0.0, 1.0, 0.0, 1.0);
    EXPECT_NEAR(1.0, fill(first_).stops[1].g, 1e-3);
    EXPECT_EQ(place.x, fill(first_).stops[1].x);
    EXPECT_EQ(place.radius, fill(first_).stops[1].radius);
}

TEST_F(GradientToolTest, pointsOfATurnedShapeAndOfSeveralShapes) {
    document().setObjectTransform(document().itemOf(first_), {{"px", 70.0f}, {"py", 50.0f}, {"rot", 90.0f}});
    selection().set(first_);
    window().runCommand("card.color");
    frame_.rootView().updateLayout();
    auto& button = dynamic_cast<newui::ToolbarButton&>(*frame_.rootView().findView("colorCardPoints"));
    button.onClick.syncCall(button);
    ASSERT_EQ(Gradient::Kind::Points, fill(first_).kind);
    expectAt(handles().stops[0], at(85.0, 25.0));
    drag(point(handles().stops[0]), at(70.0, 20.0));
    EXPECT_NEAR(0.2, fill(first_).stops[0].x, 1e-3);
    EXPECT_NEAR(0.5, fill(first_).stops[0].y, 1e-3);

    selection().add(second_);
    EXPECT_FALSE(frame_.rootView().findView("colorCardAcrossRow")->isVisible()) << "points go by each shape's box";
    button.onClick.syncCall(button);
    EXPECT_EQ(Gradient::Kind::Points, fill(second_).kind);
    const std::size_t before = depth();
    window().runCommand("card.color");
    auto& reverse = dynamic_cast<newui::ToolbarButton&>(*frame_.rootView().findView("colorCardReverse"));
    const Gradient was = fill(first_);
    reverse.onClick.syncCall(reverse);
    EXPECT_EQ(before + 1, depth());
    EXPECT_EQ(was.stops[0].x, fill(first_).stops[0].x);
    EXPECT_EQ(was.stops[1].r, fill(first_).stops[0].r);
}

TEST_F(GradientToolTest, aConicOnesStopsAreRoundItsCentre) {
    drag(at(70.0, 50.0), at(100.0, 50.0));
    window().runCommand("card.color");
    frame_.rootView().updateLayout();
    auto& button = dynamic_cast<newui::ToolbarButton&>(*frame_.rootView().findView("colorCardConic"));
    button.onClick.syncCall(button);
    ASSERT_EQ(Gradient::Kind::Conic, fill(first_).kind);
    EXPECT_FALSE(handles().aspect.has_value());
    EXPECT_EQ(1u, handles().rings.size());
    ASSERT_EQ(2u, handles().stops.size());
    EXPECT_GT(handles().stops[0].y, handles().start.y) << "the first is just after the start, clockwise";
    EXPECT_LT(handles().stops[1].y, handles().start.y) << "the last just before it";

    std::size_t steps = depth();
    drag(point(handles().end), at(70.0, 75.0), newui::kmShift);
    EXPECT_EQ(++steps, depth());
    expectAt(handles().start, at(70.0, 50.0));
    EXPECT_NEAR(handles().start.x, handles().end.x, 0.05) << "it starts downwards";

    // A click on the ring adds a stop there: a quarter on from down is left.
    const double radius = std::hypot(handles().end.x - handles().start.x, handles().end.y - handles().start.y);
    click(newui::Point(float(handles().start.x - radius), float(handles().start.y)));
    ASSERT_EQ(3u, fill(first_).stops.size());
    EXPECT_NEAR(0.25, fill(first_).stops[1].offset, 0.04);
    EXPECT_EQ(++steps, depth());

    // And is dragged round to the top.
    drag(point(handles().stops[1]), newui::Point(float(handles().start.x), float(handles().start.y - radius - 5.0)));
    EXPECT_NEAR(0.5, fill(first_).stops[1].offset, 0.02);
    EXPECT_EQ(++steps, depth());

    drag(point(handles().start), at(60.0, 45.0));
    expectAt(handles().start, at(60.0, 45.0));
    EXPECT_EQ(++steps, depth());
}

TEST_F(GradientToolTest, theChipScrubsAPointsReach) {
    Gradient g;
    g.kind = Gradient::Kind::Points;
    g.stops = Gradient::startingStops(1.0f, 0.0f, 0.0f, 1.0f);
    document().setShapeGradient(first_, LookKind::Fill, g);
    std::string keys;
    for (curvy::ScrubEntry entry : curvy::scrubEntries(document(), first_, curvy::ShapePart::Fill)) {
        keys += entry.key;
        if (entry.key == 'U') {
            entry.chooseStop(document(), 1);
            EXPECT_EQ("Reach", entry.label);
            EXPECT_NEAR(45.0, curvy::scrubValue(document(), entry), 1e-6);
            document().setScrubValue(entry, 80.0);
            EXPECT_NEAR(0.8, fill(first_).stops[1].radius, 1e-6);
            EXPECT_NEAR(0.75, fill(first_).stops[1].x, 1e-6);
            EXPECT_EQ(1.0, fill(first_).stops[1].offset);
        }
    }
    EXPECT_NE(std::string::npos, keys.find('U')) << keys;
    EXPECT_EQ(std::string::npos, keys.find_first_of("GAH")) << keys;
}
