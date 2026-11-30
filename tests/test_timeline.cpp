#include "testsupport.h"

#include "curvy/nodepanel.h"
#include "curvy/sketchdocument.h"
#include "curvy/theme.h"

#include <newui/controls.h>
#include <newui/runloop.h>

#include <chrono>
#include <cmath>
#include <functional>

namespace {

    // Counts the repaints a document asks of one of its views.
    class RepaintCounter : public newui::SubView {
    public:
        void redraw() override {
            ++count;
            newui::SubView::redraw();
        }
        int count = 0;
    };

    class TimelineTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            window().newDocument("Timeline", 612.0f, 792.0f);
            frame_.rootView().updateLayout();
        }

        curvy::TimelineController& timeline() { return window().timeline(); }

        double time() { return window().document().time(); }

        curvy::NodeRef xformOf(const curvy::NodeRef& object) {
            return window().graph().selectionModel().find(curvy::SelectionModel::Role::ObjectXform, object);
        }

        template <typename T>
        T& part(const char* name) {
            T* found = dynamic_cast<T*>(timeline().bar().view().findView(name));
            EXPECT_NE(nullptr, found) << name;
            return *found;
        }

        newui::TextField& setting(const char* name) {
            auto* found = dynamic_cast<newui::TextField*>(timeline().panel().findView(name));
            EXPECT_NE(nullptr, found) << name;
            return *found;
        }

        // Types into a field of the Timeline panel and presses Return.
        void type(const char* name, const wchar_t* text) {
            newui::TextField& field = setting(name);
            field.setText(text);
            field.onReturnPressed(field);
        }

        void click(const char* name) {
            newui::Button& button = part<newui::Button>(name);
            button.onClick(button);
        }

        // Runs `during` with the run loop running (timers need it), then ends the loop after `wait`, calling `after` first.
        static void inRunLoop(const std::function<void()>& during, std::chrono::milliseconds wait, const std::function<void()>& after) {
            curvytest::settleRunLoop();
            newui::RunLoop& loop = newui::RunLoop::current();
            loop.post([&loop, &during, &after, wait]() {
                during();
                loop.postDelayed(wait, [&loop, &after]() {
                    after();
                    loop.quit();
                    return true;
                });
            });
            loop.run();
        }
    };

}

TEST_F(TimelineTest, isHiddenByDefaultAndTheViewCommandShowsItInTheBottomDock) {
    EXPECT_FALSE(timeline().isShown());
    EXPECT_TRUE(window().commandWired("view.timeline"));
    const float full = window().canvas().bounds().size().height;
    window().runCommand("view.timeline");
    frame_.rootView().updateLayout();
    ASSERT_TRUE(timeline().isShown());
    EXPECT_FALSE(window().docks().collapsed(curvy::DockSide::Bottom));
    EXPECT_EQ(window().workspace().hintKeys(), "Timeline on");
    EXPECT_LT(window().canvas().bounds().size().height, full);

    newui::SubView& strip = timeline().bar().view();
    ASSERT_EQ(strip.parent(), frame_.rootView().findView("bottomAreaBody"));
    const float body = strip.parent()->bounds().size().width;
    EXPECT_GT(strip.bounds().width(), body * 0.9f);
    EXPECT_FLOAT_EQ(strip.bounds().height(), curvy::TimelineBar::kHeight);
    EXPECT_FLOAT_EQ(strip.findView("timelineBarBox")->bounds().width(), strip.bounds().width());

    window().runCommand("view.timeline");
    frame_.rootView().updateLayout();
    EXPECT_FALSE(timeline().isShown());
    EXPECT_EQ(window().workspace().hintKeys(), "Timeline off");
    EXPECT_FLOAT_EQ(window().canvas().bounds().size().height, full);
}

TEST_F(TimelineTest, openingTheBottomDockShowsTheTimeline) {
    window().docks().setCollapsed(curvy::DockSide::Bottom, false);
    EXPECT_TRUE(timeline().isShown());
}

TEST_F(TimelineTest, aFrameIsATimeAndStaysInTheRange) {
    timeline().setFrame(24);
    EXPECT_DOUBLE_EQ(time(), 1.0);
    EXPECT_EQ(timeline().frame(), 24);
    timeline().step(-1);
    EXPECT_EQ(timeline().frame(), 23);
    timeline().setFrame(999);
    EXPECT_EQ(timeline().frame(), 48);
    timeline().setFrame(-5);
    EXPECT_EQ(timeline().frame(), 0);
    window().document().setFrameRange({10, 20});
    timeline().setFrame(999);
    EXPECT_EQ(timeline().frame(), 20);
    timeline().setFrame(0);
    EXPECT_EQ(timeline().frame(), 10);
}

TEST_F(TimelineTest, theWorkRangeIsSetAtThePlayheadAndBoundsFirstLastAndPlayback) {
    timeline().setFrame(10);
    window().runCommand("timeline.setWorkStart");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{10, 48}));
    timeline().setFrame(20);
    window().runCommand("timeline.setWorkEnd");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{10, 20}));

    timeline().setFrame(30);
    EXPECT_EQ(timeline().frame(), 30) << "the playhead may leave the work range";
    window().runCommand("timeline.firstFrame");
    EXPECT_EQ(timeline().frame(), 10);
    window().runCommand("timeline.lastFrame");
    EXPECT_EQ(timeline().frame(), 20);
    EXPECT_TRUE(timeline().advance(1.5 / 24.0));
    EXPECT_EQ(timeline().frame(), 10) << "past the end of the work range playback starts it over";

    timeline().setFrame(40);
    window().runCommand("timeline.setWorkStart");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{40, 48})) << "a start past the end takes the end with it";
    window().runCommand("timeline.clearWorkRange");
    EXPECT_FALSE(window().document().workRange());
}

TEST_F(TimelineTest, playbackMovesTheTimeOnlyFromOneWholeFrameToTheNext) {
    int moves = 0;
    window().document().onTimeMoved += [&moves](curvy::GraphDocument&) {
        ++moves;
        return newui::SyncReturn::Handled;
    };
    for (int tick = 0; tick < 24; ++tick) {
        EXPECT_TRUE(timeline().advance(1.0 / 96.0));   // four ticks to a frame
        EXPECT_NEAR(time() * 24.0, std::round(time() * 24.0), 1e-9);
    }
    EXPECT_EQ(timeline().frame(), 6);
    EXPECT_EQ(moves, 6);
}

TEST_F(TimelineTest, thePanelIsLastInTheRightDockCollapsedAndShowsTheDocumentsRanges) {
    EXPECT_EQ(window().rightDock().panel("timeline"), &timeline().panel());
    ASSERT_NE(window().panelLayout().find("timeline"), nullptr);
    EXPECT_TRUE(window().panelLayout().find("timeline")->collapsed);

    window().document().setFrameRange({5, 60});
    EXPECT_EQ(setting("timelineStart").text(), L"5");
    EXPECT_EQ(setting("timelineEnd").text(), L"60");
    EXPECT_EQ(setting("timelineWorkStart").text(), L"");
    EXPECT_FLOAT_EQ(part<newui::Slider>("timelineScrub").minValue(), 5.0f);
    EXPECT_FLOAT_EQ(part<newui::Slider>("timelineScrub").maxValue(), 60.0f);
    window().document().setFrameRate(30.0);
    EXPECT_EQ(setting("timelineFps").text(), L"30");
    window().undo();
    EXPECT_EQ(setting("timelineFps").text(), L"24");
}

TEST_F(TimelineTest, whatIsTypedInThePanelSetsTheDocument) {
    type("timelineStart", L"1");
    type("timelineEnd", L"120");
    type("timelineFps", L"12.5");
    EXPECT_EQ(window().document().frameRange(), (curvy::FrameRange{1, 120}));
    EXPECT_DOUBLE_EQ(window().document().frameRate(), 12.5);

    type("timelineWorkStart", L"40");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{40, 120})) << "the other end is the animation's";
    type("timelineWorkEnd", L"60");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{40, 60}));
    type("timelineWorkEnd", L"");
    EXPECT_FALSE(window().document().workRange());
    EXPECT_EQ(setting("timelineWorkStart").text(), L"");
}

TEST_F(TimelineTest, thePanelSaysWhyAValueIsRefusedAndShowsWhatTheDocumentHas) {
    type("timelineEnd", L"0");
    EXPECT_EQ(window().document().frameRange(), (curvy::FrameRange{0, 48}));
    EXPECT_NE(window().workspace().hintKeys().find("last frame"), std::string::npos);
    EXPECT_EQ(setting("timelineEnd").text(), L"48");
    type("timelineFps", L"fast");
    EXPECT_EQ(setting("timelineFps").text(), L"24");
    type("timelineWorkStart", L"200");
    EXPECT_FALSE(window().document().workRange());
    EXPECT_EQ(window().workspace().hintKeys(), "The work range must lie inside the animation's frames");
    type("timelineWorkStart", L"30");
    type("timelineWorkEnd", L"10");
    EXPECT_EQ(window().document().workRange(), (curvy::FrameRange{30, 48}));
}

TEST_F(TimelineTest, leavingAPanelFieldUntouchedChangesNothing) {
    const std::size_t depth = window().document().undoStack().depth();
    newui::TextField& field = setting("timelineEnd");
    field.onLostFocus(field);
    EXPECT_EQ(window().document().undoStack().depth(), depth);
    field.setText(L"50");
    field.onLostFocus(field);
    EXPECT_EQ(window().document().frameRange(), (curvy::FrameRange{0, 50}));
}

TEST_F(TimelineTest, theSidePanelsShowAnimatedValuesAtTheNewTime) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef node = document.addGraphNode("transform");
    timeline().setFrame(0);
    document.setGraphKey(node, "tx", 0.0f);
    timeline().setFrame(10);
    document.setGraphKey(node, "tx", 20.0f);
    window().graph().selectionModel().set(node);
    curvy::NodePanel& panel = window().nodePanel();
    std::size_t row = 0;
    while (row < panel.paramCount() && panel.paramCaption(row) != "tx") {
        ++row;
    }
    ASSERT_LT(row, panel.paramCount());
    timeline().setFrame(7);
    EXPECT_EQ(panel.paramValue(row), "14");
    timeline().setFrame(3);
    EXPECT_EQ(panel.paramValue(row), "6");
}

TEST_F(TimelineTest, aFieldShowsAnExpressionInItsOwnColourAndAKeyedValueInTheAccent) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef node = document.addGraphNode("transform");
    window().graph().selectionModel().set(node);
    curvy::NodePanel& panel = window().nodePanel();
    const auto rowOf = [&panel](const char* name) {
        std::size_t row = 0;
        while (row < panel.paramCount() && panel.paramCaption(row) != name) {
            ++row;
        }
        return row;
    };
    const std::size_t tx = rowOf("tx"), ty = rowOf("ty"), sx = rowOf("sx");
    ASSERT_LT(sx, panel.paramCount());
    const auto colourOf = [&panel](std::size_t row) { return panel.paramFieldColour(row); };
    const curvy::Theme& theme = curvy::Theme::current();

    panel.setParam(ty, "frame * 2");
    EXPECT_EQ(document.node(node).expression("ty"), "frame * 2") << "text that is not a number is an expression";
    EXPECT_EQ(panel.paramValue(ty), "frame * 2") << "the field shows the expression, as in the jitnodes editor";
    EXPECT_EQ(colourOf(ty), newui::Color(theme.expression, false));
    timeline().setFrame(7);
    EXPECT_EQ(panel.paramValue(ty), "frame * 2") << "not its value at the playhead";
    EXPECT_FLOAT_EQ(document.network().paramValue(node.id, "ty"), 14.0f);

    panel.paramKey(tx).onClicked(panel.paramKey(tx));
    EXPECT_EQ(colourOf(tx), newui::Color(theme.accent, false));
    EXPECT_NE(colourOf(sx), colourOf(tx)) << "a plain number is neither";
    EXPECT_NE(colourOf(sx), colourOf(ty));

    panel.setParam(ty, "");
    EXPECT_TRUE(document.node(node).expression("ty").empty()) << "empty text drops the expression";
    EXPECT_EQ(panel.paramValue(ty), "14") << "and keeps the value it gave";
    panel.setParam(ty, "=3");
    EXPECT_EQ(document.node(node).expression("ty"), "3") << "a leading = makes even a number an expression";
    panel.setParam(ty, "5");
    EXPECT_TRUE(document.node(node).expression("ty").empty()) << "a number replaces the expression";
    EXPECT_FLOAT_EQ(document.node(node).getFloat("ty"), 5.0f);
    panel.setParam(ty, "sin(");
    EXPECT_NE(window().workspace().hintKeys().find("not a number or an expression"), std::string::npos);
    EXPECT_FLOAT_EQ(document.node(node).getFloat("ty"), 5.0f);
}

TEST_F(TimelineTest, theTopBarButtonShowsAndHidesTheTimeline) {
    auto* button = dynamic_cast<newui::Button*>(frame_.rootView().findView("timelineToggle"));
    ASSERT_NE(nullptr, button);
    button->onClick(*button);
    EXPECT_TRUE(timeline().isShown());
    button->onClick(*button);
    EXPECT_FALSE(timeline().isShown());
}

TEST_F(TimelineTest, theTransportCommandsMoveThePlayhead) {
    window().runCommand("timeline.nextFrame");
    window().runCommand("timeline.nextFrame");
    EXPECT_EQ(timeline().frame(), 2);
    window().runCommand("timeline.previousFrame");
    EXPECT_EQ(timeline().frame(), 1);
    window().runCommand("timeline.lastFrame");
    EXPECT_EQ(timeline().frame(), 48);
    window().runCommand("timeline.firstFrame");
    EXPECT_EQ(timeline().frame(), 0);
}

TEST_F(TimelineTest, theButtonsTheFieldAndTheScrubberMoveThePlayhead) {
    window().runCommand("view.timeline");
    click("timelineNext");
    EXPECT_EQ(timeline().frame(), 1);
    click("timelineLast");
    EXPECT_EQ(timeline().frame(), 48);
    click("timelinePrev");
    EXPECT_EQ(timeline().frame(), 47);
    click("timelineFirst");
    EXPECT_EQ(timeline().frame(), 0);

    newui::TextField& field = part<newui::TextField>("timelineFrame");
    field.setText(L"10");
    field.onReturnPressed(field);
    EXPECT_EQ(timeline().frame(), 10);
    field.setText(L"soon");
    field.onReturnPressed(field);
    EXPECT_EQ(timeline().frame(), 10);
    EXPECT_EQ(field.text(), L"10");

    part<newui::Slider>("timelineScrub").setValue(36.0f);
    EXPECT_EQ(timeline().frame(), 36);
    EXPECT_EQ(field.text(), L"36");
}

TEST_F(TimelineTest, theStripFollowsATimeSetElsewhere) {
    window().runCommand("view.timeline");
    window().document().setTime(0.5);
    EXPECT_EQ(part<newui::TextField>("timelineFrame").text(), L"12");
    EXPECT_FLOAT_EQ(part<newui::Slider>("timelineScrub").value(), 12.0f);
}

TEST_F(TimelineTest, leavingTheFieldDoesNotMoveAPlayheadBetweenTwoFrames) {
    window().runCommand("view.timeline");
    window().document().setTime(0.51);
    newui::TextField& field = part<newui::TextField>("timelineFrame");
    field.onLostFocus(field);
    EXPECT_DOUBLE_EQ(time(), 0.51);
}

TEST_F(TimelineTest, aNewDocumentStartsAtFrameZero) {
    window().runCommand("view.timeline");
    timeline().setFrame(30);
    window().document().markUnmodified();
    window().newDocument("Another", 612.0f, 792.0f);
    EXPECT_DOUBLE_EQ(time(), 0.0);
    EXPECT_EQ(part<newui::TextField>("timelineFrame").text(), L"0");
}

TEST_F(TimelineTest, playingPastTheLastFrameWrapsToTheStart) {
    timeline().setFrame(47);
    EXPECT_TRUE(timeline().advance(0.1));
    EXPECT_GE(timeline().frame(), 0);
    EXPECT_LE(timeline().frame(), 3);
    EXPECT_FALSE(timeline().isPlaying());
}

TEST_F(TimelineTest, playRunsByTheClockUntilStopped) {
    bool played = false;
    inRunLoop(
        [this]() {
            window().runCommand("timeline.play");
            EXPECT_TRUE(timeline().isShown()) << "the play command shows what is playing";
            EXPECT_TRUE(timeline().isPlaying());
            EXPECT_EQ(part<newui::Button>("timelinePlay").text(), "Stop");
        },
        std::chrono::milliseconds(300),
        [this, &played]() {
            played = timeline().frame() > 0;
            window().runCommand("timeline.play");
            EXPECT_FALSE(timeline().isPlaying());
            EXPECT_EQ(part<newui::Button>("timelinePlay").text(), "Play");
        });
    EXPECT_TRUE(played);
}

TEST_F(TimelineTest, hidingTheStripStopsPlayback) {
    inRunLoop(
        [this]() {
            window().runCommand("timeline.play");
            window().runCommand("view.timeline");
            EXPECT_FALSE(timeline().isPlaying());
        },
        std::chrono::milliseconds(20), []() {});
}

TEST_F(TimelineTest, hidingTheBottomDockAnyOtherWayStopsPlayback) {
    inRunLoop(
        [this]() {
            window().runCommand("timeline.play");
            EXPECT_TRUE(timeline().isPlaying());
            window().docks().toggle(curvy::DockSide::Bottom);   // what a double-click on its splitter does
        },
        std::chrono::milliseconds(150), [this]() { EXPECT_FALSE(timeline().isPlaying()); });
}

TEST_F(TimelineTest, thePlayheadStaysWhileTheTimeCannotMove) {
    timeline().setFrame(5);
    timeline().canMoveTime.set(window(), []() { return false; });
    timeline().setFrame(20);
    EXPECT_FALSE(timeline().advance(1.0));
    EXPECT_EQ(timeline().frame(), 5);
}

TEST_F(TimelineTest, theTransportCommandsNeedADocument) {
    window().workspace().setDocument(false, std::string());
    EXPECT_FALSE(window().commands().enabled("timeline.play"));
    EXPECT_TRUE(window().commands().enabled("view.timeline"));
    timeline().setFrame(10);
    EXPECT_EQ(timeline().frame(), 0);
}

TEST_F(TimelineTest, aTimeChangeRedrawsTheViewsWhenSomethingDependsOnTheTime) {
    auto* counter = new RepaintCounter();
    frame_.rootView().addChild(counter);
    window().document().addView(counter);
    const curvy::NodeRef node = window().document().addGraphNode("transform");

    int before = counter->count;
    window().document().setTime(1.0);
    EXPECT_EQ(counter->count, before) << "nothing depends on the time";

    ASSERT_EQ(window().document().setGraphExpression(node, "tx", "time * 10"), "");
    before = counter->count;
    window().document().setTime(2.0);
    EXPECT_GT(counter->count, before);
    window().document().removeView(counter);   // the document outlives the view
}

TEST_F(TimelineTest, keyAndUnkeyAreKAndShiftKOnTheCanvas) {
    const std::pair<const char*, std::uint32_t> keys[] = {{"timeline.key", 0u}, {"timeline.unkey", newui::kmShift}};
    for (const auto& [id, mask] : keys) {
        const curvy::CommandRegistry::Entry* entry = window().commands().find(id);
        ASSERT_NE(entry, nullptr) << id;
        ASSERT_EQ(entry->bindings.size(), 1u) << id;
        EXPECT_EQ(entry->bindings[0].context, "canvas") << id;
        EXPECT_EQ(entry->bindings[0].key, std::uint32_t(newui::vkLetterK)) << id;
        EXPECT_EQ(entry->bindings[0].mask, mask) << id;
    }
    EXPECT_TRUE(window().commandWired("timeline.autoKey"));
}

TEST_F(TimelineTest, keyKeysTheSelectedLayersTransformAtThePlayheadAsOneStep) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    document.setObjectTransform(layer, {{"tx", 10.0f}});
    const curvy::NodeRef xform = xformOf(layer);
    window().graph().selectionModel().set(layer);
    timeline().setFrame(12);
    const std::size_t depth = document.undoStack().depth();

    window().runCommand("timeline.key");
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    EXPECT_EQ(window().workspace().hintKeys(), "Keyed 1 transform at frame 12");
    for (const std::string& name : curvy::SketchDocument::keyedTransformParams()) {
        EXPECT_TRUE(document.hasKeyAtTime(xform, name)) << name;
    }
    EXPECT_FALSE(document.node(xform).isAnimated("px")) << "the pivot is not keyed";
    EXPECT_FLOAT_EQ(document.node(xform).keyframes("tx").front().value, 10.0f);

    window().runCommand("timeline.key");
    EXPECT_EQ(document.undoStack().depth(), depth + 1) << "keyed at this frame already: no step";

    timeline().setFrame(24);
    document.setObjectTransform(layer, {{"tx", 30.0f}});
    EXPECT_EQ(document.node(xform).keyframes("tx").size(), 2u) << "an edit of a keyed parameter is a key, from a script too";
    timeline().setFrame(18);
    EXPECT_FLOAT_EQ(document.networkOf(xform.scope).paramValue(xform.id, "tx"), 20.0f);

    window().undo();
    window().undo();
    EXPECT_FALSE(document.node(xform).isAnimated("tx"));
    EXPECT_FLOAT_EQ(document.node(xform).getFloat("tx"), 10.0f);
}

TEST_F(TimelineTest, keyingAShapeGivesItALocalTransformInTheSameStep) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    const curvy::NodeRef fill = document.addCircle(layer, 50.0f, 50.0f, 20.0f, newui::Color(1.0f, 0.0f, 0.0f, 1.0f));
    ASSERT_FALSE(document.localTransformOf(fill).valid());
    const std::size_t depth = document.undoStack().depth();

    EXPECT_EQ(document.keyTransforms({fill, fill}), 1u);
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    const curvy::NodeRef local = document.localTransformOf(fill);
    ASSERT_TRUE(local.valid());
    EXPECT_TRUE(document.hasKeyAtTime(local, "tx"));
    window().undo();
    EXPECT_FALSE(document.localTransformOf(fill).valid());

    EXPECT_EQ(document.keyTransforms({curvy::NodeRef()}), 0u);
    EXPECT_EQ(document.undoStack().depth(), depth) << "nothing to key: no step";
}

TEST_F(TimelineTest, unkeyRemovesTheKeysAtThePlayheadAndTheLastLeavesTheValue) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef layer = document.addLayer();
    const curvy::NodeRef xform = xformOf(layer);
    window().graph().selectionModel().set(layer);
    timeline().setFrame(0);
    window().runCommand("timeline.key");
    timeline().setFrame(10);
    document.setObjectTransform(layer, {{"ty", 40.0f}});
    const std::size_t depth = document.undoStack().depth();

    window().runCommand("timeline.unkey");
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    EXPECT_EQ(window().workspace().hintKeys(), "Removed the key of 1 transform");
    EXPECT_EQ(document.node(xform).keyframes("ty").size(), 1u);
    window().runCommand("timeline.unkey");
    EXPECT_EQ(window().workspace().hintKeys(), "No key at frame 10");
    EXPECT_EQ(document.undoStack().depth(), depth + 1);

    timeline().setFrame(0);
    document.setObjectTransform(layer, {{"ty", 5.0f}});
    window().runCommand("timeline.unkey");
    EXPECT_FALSE(document.node(xform).isAnimated("ty"));
    EXPECT_FLOAT_EQ(document.node(xform).getFloat("ty"), 5.0f);
}

TEST_F(TimelineTest, theNodePanelsKeyDiamondShowsAndTogglesTheKeyOfANumber) {
    using State = curvy::KeyDiamond::State;
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef node = document.addGraphNode("transform");
    ASSERT_EQ(document.setGraphExpression(node, "ty", "frame"), "");
    window().graph().selectionModel().set(node);
    curvy::NodePanel& panel = window().nodePanel();
    const auto rowOf = [&panel](const char* name) {
        std::size_t row = 0;
        while (row < panel.paramCount() && panel.paramCaption(row) != name) {
            ++row;
        }
        return row;
    };
    const std::size_t tx = rowOf("tx");
    ASSERT_LT(tx, panel.paramCount());
    curvy::KeyDiamond& diamond = panel.paramKey(tx);
    EXPECT_TRUE(diamond.isVisible());
    EXPECT_EQ(diamond.state(), State::NotKeyed);
    EXPECT_FALSE(panel.paramKey(rowOf("ty")).isVisible()) << "driven by an expression";

    timeline().setFrame(3);
    const std::size_t depth = document.undoStack().depth();
    diamond.onClicked(diamond);
    EXPECT_EQ(document.undoStack().depth(), depth + 1);
    EXPECT_EQ(panel.paramKey(tx).state(), State::OnKey);
    EXPECT_TRUE(document.hasKeyAtTime(node, "tx"));
    timeline().setFrame(5);
    EXPECT_EQ(panel.paramKey(tx).state(), State::Between);
    timeline().setFrame(3);
    panel.paramKey(tx).onClicked(panel.paramKey(tx));
    EXPECT_FALSE(document.node(node).isAnimated("tx"));
    EXPECT_EQ(panel.paramKey(tx).state(), State::NotKeyed);
}

TEST_F(TimelineTest, keyWithNothingSelectedSaysWhatToDo) {
    window().graph().selectionModel().clear();
    window().runCommand("timeline.key");
    EXPECT_EQ(window().workspace().hintKeys(), "Select a shape, layer or group to key it");
}

TEST_F(TimelineTest, autoKeyMakesAnEditAKeyAndANumberReplacesAnExpression) {
    curvy::SketchDocument& document = window().document();
    const curvy::NodeRef node = document.addGraphNode("transform");
    ASSERT_EQ(document.setGraphExpression(node, "ty", "frame"), "");
    timeline().setFrame(6);

    auto* toggle = &timeline().panel().autoKeyToggle();
    toggle->setChecked(true);
    EXPECT_TRUE(document.autoKey());
    document.setGraphParam(node, "tx", 3.0f);
    ASSERT_EQ(document.node(node).keyframes("tx").size(), 1u);
    EXPECT_DOUBLE_EQ(document.node(node).keyframes("tx").front().time, 0.25);
    document.setGraphParam(node, "ty", 4.0f);
    EXPECT_TRUE(document.node(node).expression("ty").empty()) << "a number replaces the expression (as in the jitnodes editor)";
    EXPECT_EQ(document.node(node).keyframes("ty").size(), 1u) << "and, with auto-key, is a key";

    window().runCommand("timeline.autoKey");
    EXPECT_FALSE(document.autoKey());
    EXPECT_FALSE(toggle->isChecked()) << "the panel follows the document";
    EXPECT_EQ(window().workspace().hintKeys(), "Auto-key off");
    document.setGraphParam(node, "sx", 2.0f);
    EXPECT_FALSE(document.node(node).isAnimated("sx"));
}
