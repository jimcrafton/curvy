#include "testsupport.h"

#include "curvy/services/messagelog.h"
#include "curvy/services/taskcenter.h"

#include <gtest/gtest.h>
#include <newui/runloop.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

    using curvy::TaskCenter;
    using curvy::TaskInfo;
    using curvy::TaskProgress;
    using curvy::TaskResult;
    using curvy::TaskState;

    // Runs `start` on the loop, then keeps the loop going until `done` says so (or 10 s passed).
    void runLoopUntil(const std::function<void()>& start, const std::function<bool()>& done) {
        curvytest::settleRunLoop();
        newui::RunLoop& loop = newui::RunLoop::current();
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        loop.post([&]() {
            start();
            loop.postDelayed(std::chrono::milliseconds(10), [&]() {
                if (!done() && std::chrono::steady_clock::now() < limit) {
                    return false;
                }
                loop.quit();
                return true;
            });
        });
        loop.run();
    }

    TaskResult doneWith(const std::string& message) {
        TaskResult result;
        result.message = message;
        return result;
    }

    // Waits on the worker until the task is cancelled.
    TaskResult untilCancelled(TaskProgress& progress) {
        while (!progress.cancelled()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        progress.check();
        return TaskResult();
    }

}

TEST(TaskCenter, runsTheQueuedTasksOneAtATimeInOrder) {
    TaskCenter center(newui::RunLoop::current());
    std::mutex mutex;
    std::vector<int> order;
    std::atomic<int> active{0};
    std::atomic<int> mostActive{0};
    auto work = [&](int n) {
        return [&, n](TaskProgress&) {
            const int now = ++active;
            if (now > mostActive) {
                mostActive = now;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            {
                std::lock_guard<std::mutex> lock(mutex);
                order.push_back(n);
            }
            --active;
            return doneWith("task " + std::to_string(n));
        };
    };
    std::vector<std::string> finished;
    runLoopUntil([&]() {
        for (int n = 1; n <= 3; ++n) {
            center.enqueue("test", "Task " + std::to_string(n), work(n), [&finished](const TaskInfo& info) { finished.push_back(info.message); });
        }
        EXPECT_EQ(center.pending(), 3u);
        ASSERT_TRUE(center.current().has_value());
        EXPECT_EQ(center.current()->label, "Task 1");
        EXPECT_EQ(center.current()->state, TaskState::running);
    }, [&]() { return center.pending() == 0; });
    EXPECT_EQ(order, std::vector<int>({1, 2, 3}));
    EXPECT_EQ(mostActive.load(), 1);
    EXPECT_EQ(finished, std::vector<std::string>({"task 1", "task 2", "task 3"}));
    const std::vector<TaskInfo> list = center.tasks();
    ASSERT_EQ(list.size(), 3u);
    for (const TaskInfo& info : list) {
        EXPECT_EQ(info.state, TaskState::done);
        EXPECT_FLOAT_EQ(info.fraction, 1.0f);
    }
}

TEST(TaskCenter, anExceptionFailsTheTaskWithItsMessage) {
    TaskCenter center(newui::RunLoop::current());
    std::vector<TaskInfo> finished;
    center.onFinished += [&finished](TaskCenter&, const TaskInfo& info) {
        finished.push_back(info);
        return newui::SyncReturn::Handled;
    };
    runLoopUntil([&]() {
        center.enqueue("test", "Broken", [](TaskProgress&) -> TaskResult { throw std::runtime_error("disk full"); });
    }, [&]() { return center.pending() == 0; });
    ASSERT_EQ(finished.size(), 1u);
    EXPECT_EQ(finished[0].state, TaskState::failed);
    EXPECT_EQ(finished[0].message, "disk full");
}

TEST(TaskCenter, cancellingAQueuedTaskDropsItAtOnceAndARunningOneStopsIt) {
    TaskCenter center(newui::RunLoop::current());
    std::atomic<bool> secondRan{false};
    std::vector<TaskInfo> finished;
    int first = 0;
    int second = 0;
    runLoopUntil([&]() {
        first = center.enqueue("test", "Long", untilCancelled, [&finished](const TaskInfo& info) { finished.push_back(info); });
        second = center.enqueue("test", "Never", [&secondRan](TaskProgress&) {
            secondRan = true;
            return TaskResult();
        }, [&finished](const TaskInfo& info) { finished.push_back(info); });
        EXPECT_TRUE(center.cancel(second));
        ASSERT_EQ(finished.size(), 1u);
        EXPECT_EQ(finished[0].state, TaskState::cancelled);
        EXPECT_EQ(center.pending(), 1u);
        EXPECT_FALSE(center.cancel(second));
        EXPECT_TRUE(center.cancel(first));
    }, [&]() { return center.pending() == 0; });
    EXPECT_FALSE(secondRan.load());
    ASSERT_EQ(finished.size(), 2u);
    EXPECT_EQ(finished[1].id, first);
    EXPECT_EQ(finished[1].state, TaskState::cancelled);
    EXPECT_FALSE(center.cancel(first));
    EXPECT_FALSE(center.cancel(12345));
}

TEST(TaskCenter, cancelAllStopsEveryTask) {
    TaskCenter center(newui::RunLoop::current());
    std::vector<TaskState> states;
    runLoopUntil([&]() {
        for (int n = 0; n < 3; ++n) {
            center.enqueue("test", "Long", untilCancelled, [&states](const TaskInfo& info) { states.push_back(info.state); });
        }
        center.cancelAll();
    }, [&]() { return center.pending() == 0; });
    EXPECT_EQ(states, std::vector<TaskState>(3, TaskState::cancelled));
}

TEST(TaskCenter, theRunningTasksProgressIsReportedInWholePercents) {
    TaskCenter center(newui::RunLoop::current());
    std::atomic<bool> seen{false};
    std::vector<float> fractions;
    center.onChanged += [&fractions, &seen](TaskCenter& c) {
        if (c.current() && c.current()->fraction >= 0.0f) {
            fractions.push_back(c.current()->fraction);
            if (c.current()->fraction >= 0.5f) {
                seen = true;
            }
        }
        return newui::SyncReturn::Handled;
    };
    runLoopUntil([&]() {
        center.enqueue("test", "Half", [&seen](TaskProgress& progress) {
            progress.set(0.5f);
            while (!seen) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            return TaskResult();
        });
    }, [&]() { return center.pending() == 0; });
    ASSERT_FALSE(fractions.empty());
    EXPECT_FLOAT_EQ(fractions.back(), 0.5f);
}

TEST(TaskCenter, keepsOnlyTheNewestFinishedTasksAndClearsThem) {
    TaskCenter center(newui::RunLoop::current(), 2);
    runLoopUntil([&]() {
        for (int n = 1; n <= 3; ++n) {
            center.enqueue("test", "Task " + std::to_string(n), [](TaskProgress&) { return TaskResult(); });
        }
    }, [&]() { return center.pending() == 0; });
    const std::vector<TaskInfo> list = center.tasks();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].label, "Task 2");
    EXPECT_EQ(list[1].label, "Task 3");
    ASSERT_TRUE(center.find(list[1].id).has_value());
    EXPECT_FALSE(center.find(list[1].id - 2).has_value());
    center.clearFinished();
    EXPECT_TRUE(center.tasks().empty());
}

TEST(TaskCenter, aForgottenOwnerIsNotCalledButTheTaskStillRuns) {
    TaskCenter center(newui::RunLoop::current());
    int owner = 0;
    bool called = false;
    std::atomic<bool> ran{false};
    runLoopUntil([&]() {
        center.enqueue("test", "Owned", [&ran](TaskProgress&) {
            ran = true;
            return TaskResult();
        }, [&called](const TaskInfo&) { called = true; }, &owner);
        center.forget(&owner);
    }, [&]() { return center.pending() == 0; });
    EXPECT_TRUE(ran.load());
    EXPECT_FALSE(called);
}

TEST(TaskCenter, freeingItCancelsTheRunningTaskAndCallsNothing) {
    bool called = false;
    std::atomic<bool> stopped{false};
    bool freed = false;
    runLoopUntil([&]() {
        auto center = std::make_unique<TaskCenter>(newui::RunLoop::current());
        center->enqueue("test", "Long", [&stopped](TaskProgress& progress) {
            const TaskResult result = untilCancelled(progress);
            stopped = true;
            return result;
        }, [&called](const TaskInfo&) { called = true; });
        center->enqueue("test", "Queued", [](TaskProgress&) { return TaskResult(); }, [&called](const TaskInfo&) { called = true; });
        center.reset();
        freed = true;
    }, [&]() { return freed; });
    EXPECT_TRUE(freed);
    EXPECT_FALSE(called);
    EXPECT_FALSE(stopped.load());   // it left through TaskCancelled
}

TEST(MessageLog, keepsTheNewestUpToItsCapacityAndCountsUnseenProblems) {
    curvy::MessageLog log(3);
    std::vector<std::string> added;
    log.onAdded += [&added](curvy::MessageLog&, const curvy::LogMessage& message) {
        added.push_back(message.text);
        return newui::SyncReturn::Handled;
    };
    log.info("render", "one");
    log.warning("render", "two");
    log.error("file", "three");
    log.info("script", "four");
    ASSERT_EQ(log.messages().size(), 3u);
    EXPECT_EQ(log.messages().front().text, "two");
    EXPECT_EQ(log.messages().back().serial, 4u);
    EXPECT_EQ(log.messages().back().source, "script");
    EXPECT_EQ(added, std::vector<std::string>({"one", "two", "three", "four"}));
    EXPECT_EQ(log.unseen(), 2u);

    int changed = 0;
    log.onChanged += [&changed](curvy::MessageLog&) {
        ++changed;
        return newui::SyncReturn::Handled;
    };
    log.markSeen();
    EXPECT_EQ(log.unseen(), 0u);
    log.markSeen();
    EXPECT_EQ(changed, 1);
    log.clear();
    EXPECT_TRUE(log.messages().empty());
    EXPECT_EQ(changed, 2);
    EXPECT_EQ(log.info("x", "after").serial, 5u);
}

TEST(MessageLog, severityNamesGoBothWays) {
    for (curvy::Severity severity : {curvy::Severity::info, curvy::Severity::warning, curvy::Severity::error}) {
        curvy::Severity parsed = curvy::Severity::info;
        ASSERT_TRUE(curvy::parseSeverity(curvy::severityName(severity), parsed));
        EXPECT_EQ(parsed, severity);
    }
    curvy::Severity parsed = curvy::Severity::warning;
    EXPECT_FALSE(curvy::parseSeverity("fatal", parsed));
    EXPECT_EQ(parsed, curvy::Severity::warning);
}
