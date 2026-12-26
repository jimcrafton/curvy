#include "pythonconsole.h"
#include "testowner.h"
#include "testsupport.h"

#include "curvy/ui/scripting/pyconsolepanel.h"
#include "curvy/document/sketchdocument.h"

#include <newui/keyboard_constants.h>

#include <chrono>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace {

    class PyConsolePanelTest : public curvytest::WorkspaceTest {
    protected:
        void SetUp() override {
            WorkspaceTest::SetUp();
            document_.newBlank("Panel", 612.0f, 792.0f);
            panel_ = new curvy::PyConsolePanel(curvytest::sharedConsole(), &document_);
            frame_.rootView().addChild(panel_);   // the view tree owns it from here
        }

        TestOwner owner_;
        curvy::SketchDocument& document_ = *owner_.make<curvy::SketchDocument>();
        curvy::PyConsolePanel* panel_ = nullptr;
    };

}

TEST_F(PyConsolePanelTest, executeEchoesTheLineAndShowsItsOutput) {
    panel_->execute("print('hi')");
    EXPECT_EQ(panel_->transcript(), u">>> print('hi')\nhi\n");
}

TEST_F(PyConsolePanelTest, anErrorShowsTheTraceback) {
    panel_->execute("1/0");
    EXPECT_NE(panel_->transcript().find(u"ZeroDivisionError"), std::u16string::npos);
}

TEST_F(PyConsolePanelTest, blankInputDoesNothing) {
    panel_->execute("  \n");
    EXPECT_TRUE(panel_->transcript().empty());
}

TEST_F(PyConsolePanelTest, scriptsEditTheDocumentAndTheOwnerIsTold) {
    int executed = 0;
    panel_->onExecuted += [&executed](curvy::PyConsolePanel&) {
        ++executed;
        return newui::SyncReturn::Handled;
    };
    panel_->execute("doc.set_page_size(50, 60)");
    EXPECT_FLOAT_EQ(document_.pageWidth(), 50.0f);
    EXPECT_EQ(executed, 1);
}

TEST_F(PyConsolePanelTest, theTranscriptSaysTheScriptIsRunningUntilItReturns) {
    std::u16string seen;
    panel_->onBeforeRun += [this, &seen](curvy::PyConsolePanel&) {
        seen = panel_->transcript();
        return newui::SyncReturn::Handled;
    };
    panel_->execute("x = 1");
    EXPECT_EQ(seen, u">>> x = 1\nrunning... (Esc cancels)\n");
    EXPECT_EQ(panel_->transcript(), u">>> x = 1\n");
}

TEST_F(PyConsolePanelTest, aBackgroundScriptShowsRunningThenItsResultAndTellsTheOwner) {
    std::mutex mutex;
    std::deque<std::function<void()>> queue;
    curvytest::sharedConsole().setMainThreadPoster([&](std::function<void()> task) {
        std::lock_guard<std::mutex> lock(mutex);
        queue.push_back(std::move(task));
    });
    std::vector<bool> changes;
    int executed = 0;
    panel_->onRunningChanged += [&changes](curvy::PyConsolePanel&, bool running) {
        changes.push_back(running);
        return newui::SyncReturn::Handled;
    };
    panel_->onExecuted += [&executed](curvy::PyConsolePanel&) {
        ++executed;
        return newui::SyncReturn::Handled;
    };

    panel_->execute("print('later')");
    EXPECT_TRUE(panel_->running());
    EXPECT_NE(panel_->transcript().find(u"running..."), std::u16string::npos);

    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (panel_->running() && std::chrono::steady_clock::now() < end) {
        std::function<void()> task;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!queue.empty()) {
                task = std::move(queue.front());
                queue.pop_front();
            }
        }
        if (task) {
            task();
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    EXPECT_FALSE(panel_->running());
    EXPECT_EQ(panel_->transcript(), u">>> print('later')\nlater\n");
    EXPECT_EQ(changes, (std::vector<bool>{true, false}));
    EXPECT_EQ(executed, 1);
    curvytest::sharedConsole().setMainThreadPoster(nullptr);
}

TEST_F(PyConsolePanelTest, upAndDownWalkTheHistory) {
    panel_->execute("a = 1");
    panel_->execute("b = 2");
    panel_->recall(-1);
    EXPECT_EQ(panel_->input(), "b = 2");
    panel_->recall(-1);
    EXPECT_EQ(panel_->input(), "a = 1");
    panel_->recall(1);
    EXPECT_EQ(panel_->input(), "b = 2");
    panel_->recall(1);
    EXPECT_EQ(panel_->input(), "");
}

TEST_F(PyConsolePanelTest, theUpAndDownKeysOfTheInputRecallTheHistory) {
    auto* input = panel_->findView<newui::TextField>("pyConsoleInput");
    ASSERT_NE(input, nullptr);
    panel_->execute("a = 1");
    panel_->execute("b = 2");
    newui::TextController& keys = input->controller();
    EXPECT_EQ(keys.handleKeyDown(0, 0, 1, newui::vkUpArrow), newui::SyncReturn::Handled);
    EXPECT_EQ(panel_->input(), "b = 2");
    EXPECT_EQ(keys.handleKeyDown(0, 0, 1, newui::vkUpArrow), newui::SyncReturn::Handled);
    EXPECT_EQ(panel_->input(), "a = 1");
    EXPECT_EQ(keys.handleKeyDown(0, 0, 1, newui::vkDownArrow), newui::SyncReturn::Handled);
    EXPECT_EQ(panel_->input(), "b = 2");
    keys.handleKeyDown(newui::kmShift, 0, 1, newui::vkUpArrow);
    EXPECT_EQ(panel_->input(), "b = 2") << "Shift+Up selects; it does not recall";
}

TEST_F(PyConsolePanelTest, theTranscriptStaysScrolledToItsLastLine) {
    auto* output = panel_->findView<newui::TextControl>("pyConsoleOutput");
    ASSERT_NE(output, nullptr);
    for (int i = 0; i < 30; ++i) {
        panel_->execute("print('line')");
    }
    panel_->execute("doc.color_mode = 'lab'");
    output->controller().ensureLayoutUpToDate();
    const float visible = output->bounds().height();
    const float expected = output->controller().contentHeight() - visible;
    ASSERT_GT(expected, 0.0f) << "the transcript should overflow the output view";
    EXPECT_NEAR(output->controller().scrollOffsetY(), expected, 1.0f);
    EXPECT_NE(panel_->transcript().find(u"color_mode is"), std::u16string::npos);

    auto* scroll = panel_->findView<newui::ScrollView>("pyConsoleScroll");
    ASSERT_NE(scroll, nullptr);
    EXPECT_TRUE(scroll->vBar()->isVisible()) << "a transcript taller than the view gets a vertical scroll bar";
    EXPECT_NEAR(scroll->vBar()->value(), scroll->vBar()->maxValue() - scroll->vBar()->pageSize(), 1.0f);
}

TEST_F(PyConsolePanelTest, aShortTranscriptHasNoScrollBar) {
    panel_->execute("print('one line')");
    auto* scroll = panel_->findView<newui::ScrollView>("pyConsoleScroll");
    ASSERT_NE(scroll, nullptr);
    EXPECT_FALSE(scroll->vBar()->isVisible());
}

TEST_F(PyConsolePanelTest, scrollingBackThenRunningSomethingJumpsToTheEnd) {
    auto* scroll = panel_->findView<newui::ScrollView>("pyConsoleScroll");
    ASSERT_NE(scroll, nullptr);
    for (int i = 0; i < 30; ++i) {
        panel_->execute("print('line')");
    }
    scroll->vBar()->setValue(0.0f);
    EXPECT_FLOAT_EQ(scroll->vBar()->value(), 0.0f);
    panel_->execute("print('newest')");
    EXPECT_NEAR(scroll->vBar()->value(), scroll->vBar()->maxValue() - scroll->vBar()->pageSize(), 1.0f);
}

TEST_F(PyConsolePanelTest, clearEmptiesTheTranscript) {
    panel_->execute("print(1)");
    panel_->clear();
    EXPECT_TRUE(panel_->transcript().empty());
}
