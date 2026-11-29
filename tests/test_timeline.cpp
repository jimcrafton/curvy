#include "testsupport.h"

#include "curvy/nodepanel.h"
#include "curvy/sketchdocument.h"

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
    const curvy::NodeRef node = window().document().addGraphNode("transform");
    ASSERT_EQ(window().document().setGraphExpression(node, "tx", "frame * 2"), "");
    window().graph().selectionModel().set(node);
    curvy::NodePanel& panel = window().nodePanel();
    std::size_t row = 0;
    while (row < panel.paramCount() && panel.paramCaption(row) != "tx") {
        ++row;
    }
    ASSERT_LT(row, panel.paramCount());
    timeline().setFrame(7);
    EXPECT_EQ(panel.paramValue(row), "14");
    timeline().setFrame(12);
    EXPECT_EQ(panel.paramValue(row), "24");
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
