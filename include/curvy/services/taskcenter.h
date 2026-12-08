#pragma once

#include "curvy/base/backgroundtask.h"

#include <newui/delegate.h>
#include <newui/runloop.h>

#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    enum class TaskState { queued, running, done, failed, cancelled };

    const char* taskStateName(TaskState state);

    // One task as the UI and scripts see it: a snapshot.
    // @reflect ignore=true
    struct TaskInfo {
        int id = 0;
        std::string kind;    // "render", ...
        std::string label;   // "Rendering 24 frames"
        TaskState state = TaskState::queued;
        float fraction = -1.0f;   // 0..1, negative while unknown
        std::string message;      // the outcome, once finished
    };

    // What a task's work returns: done, failed or cancelled, and a sentence about it.
    // @reflect ignore=true
    struct TaskResult {
        TaskState state = TaskState::done;
        std::string message;
    };

    // Long work that runs beside the editor without holding the document (docs/task-center.md): a queue of tasks, one running at a time
    // on a worker thread. A task's work must touch nothing the main thread uses; it gets a copy of what it needs before it is queued.
    // The API is main thread only; the finished callback and the delegates run there too. Freeing the center cancels the tasks, waits for
    // the running one and calls no callback.
    // @reflect ignore=true
    class TaskCenter {
    public:
        // Runs on the worker. An exception it lets out fails the task with its message; TaskCancelled cancels it.
        typedef std::function<TaskResult(TaskProgress&)> Work;
        typedef std::function<void(const TaskInfo&)> Finished;

        explicit TaskCenter(newui::RunLoop& loop, std::size_t keepFinished = 50);
        ~TaskCenter();
        TaskCenter(const TaskCenter&) = delete;
        TaskCenter& operator=(const TaskCenter&) = delete;

        // Queues the work (it starts at once when nothing runs) and returns the task's id. `finished` is called once with the final
        // state, unless forget(owner) was called for the owner it was queued with.
        int enqueue(const std::string& kind, const std::string& label, Work work, Finished finished = {}, const void* owner = nullptr);
        // A queued task is dropped at once; a running one is asked to stop and finishes when its work notices. False for an unknown or
        // finished task.
        bool cancel(int id);
        void cancelAll();
        // The finished callbacks of the tasks queued with this owner are not called any more (the owner is going); the tasks go on.
        void forget(const void* owner);

        // The finished tasks still kept (oldest first), then the running one, then the queued ones.
        std::vector<TaskInfo> tasks() const;
        std::optional<TaskInfo> find(int id) const;
        std::optional<TaskInfo> current() const;
        // Running and queued.
        std::size_t pending() const;
        void clearFinished();

        // Called on a change of the list, of a task's state or of the running task's progress (in whole percents).
        newui::Delegate<TaskCenter> onChanged;
        newui::Delegate<TaskCenter, const TaskInfo&> onFinished;

    private:
        struct Entry {
            TaskInfo info;
            Work work;
            Finished finished;
            const void* owner = nullptr;
            std::shared_ptr<TaskResult> result;   // written by the worker, read once it ended
        };

        void startNext();
        bool tick();
        void finishCurrent();
        void retire(Entry entry);

        newui::RunLoop& loop_;
        std::size_t keepFinished_;
        BackgroundTask worker_;
        std::optional<Entry> current_;
        std::deque<Entry> queue_;
        std::deque<TaskInfo> finished_;
        newui::RunLoop::TimerHandle timer_ = newui::RunLoop::kInvalidTimerHandle;
        int nextId_ = 1;
        int percent_ = -1;
        bool closing_ = false;
    };

}
