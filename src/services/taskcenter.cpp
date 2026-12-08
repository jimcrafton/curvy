#include "curvy/services/taskcenter.h"

#include <exception>
#include <utility>

namespace curvy {

    const char* taskStateName(TaskState state) {
        switch (state) {
            case TaskState::running:
                return "running";
            case TaskState::done:
                return "done";
            case TaskState::failed:
                return "failed";
            case TaskState::cancelled:
                return "cancelled";
            default:
                return "queued";
        }
    }

    TaskCenter::TaskCenter(newui::RunLoop& loop, std::size_t keepFinished) : loop_(loop), keepFinished_(keepFinished) {
    }

    TaskCenter::~TaskCenter() {
        closing_ = true;
        queue_.clear();
        worker_.cancel();
        while (!worker_.waitFor(std::chrono::seconds(30))) {
        }
        if (timer_ != newui::RunLoop::kInvalidTimerHandle) {
            loop_.cancelDelayed(timer_);
        }
        loop_.cancelPosts(this);
    }

    int TaskCenter::enqueue(const std::string& kind, const std::string& label, Work work, Finished finished, const void* owner) {
        Entry entry;
        entry.info.id = nextId_++;
        entry.info.kind = kind;
        entry.info.label = label;
        entry.work = std::move(work);
        entry.finished = std::move(finished);
        entry.owner = owner;
        const int id = entry.info.id;
        queue_.push_back(std::move(entry));
        if (!current_) {
            startNext();
        }
        onChanged(*this);
        return id;
    }

    void TaskCenter::startNext() {
        if (current_ || queue_.empty() || closing_) {
            return;
        }
        if (timer_ == newui::RunLoop::kInvalidTimerHandle) {
            timer_ = loop_.postDelayed(this, std::chrono::milliseconds(33), [this]() { return tick(); });   // throws before run(): nothing started
        }
        current_ = std::move(queue_.front());
        queue_.pop_front();
        current_->info.state = TaskState::running;
        current_->result = std::make_shared<TaskResult>();
        percent_ = -1;
        std::shared_ptr<TaskResult> result = current_->result;
        Work work = std::move(current_->work);
        const bool started = worker_.start([work = std::move(work), result](TaskProgress& progress) {
            try {
                *result = work(progress);
            } catch (const TaskCancelled&) {
                result->state = TaskState::cancelled;
            } catch (const std::exception& problem) {
                result->state = TaskState::failed;
                result->message = problem.what();
            } catch (...) {
                result->state = TaskState::failed;
                result->message = "unknown error";
            }
        });
        if (!started) {
            current_->result->state = TaskState::failed;
            current_->result->message = "the worker is still busy";
        }
    }

    bool TaskCenter::tick() {
        if (!current_) {
            timer_ = newui::RunLoop::kInvalidTimerHandle;
            return true;
        }
        if (worker_.running()) {
            const float fraction = worker_.progress().fraction();
            const int percent = fraction < 0.0f ? -1 : int(fraction * 100.0f);
            if (percent != percent_) {
                percent_ = percent;
                current_->info.fraction = fraction;
                onChanged(*this);
            }
            return false;
        }
        finishCurrent();
        if (current_) {
            return false;   // the next one started
        }
        timer_ = newui::RunLoop::kInvalidTimerHandle;
        return true;
    }

    void TaskCenter::finishCurrent() {
        worker_.waitFor(std::chrono::seconds(10));   // not running any more: this only waits for the thread's last steps
        Entry entry = std::move(*current_);
        current_.reset();
        const TaskResult result = *entry.result;
        entry.info.state = result.state;
        entry.info.message = result.message;
        if (result.state == TaskState::done) {
            entry.info.fraction = 1.0f;
        }
        startNext();
        retire(std::move(entry));
    }

    void TaskCenter::retire(Entry entry) {
        finished_.push_back(entry.info);
        while (finished_.size() > keepFinished_) {
            finished_.pop_front();
        }
        const TaskInfo info = entry.info;
        if (entry.finished) {
            entry.finished(info);
        }
        onFinished(*this, info);
        onChanged(*this);
    }

    bool TaskCenter::cancel(int id) {
        if (current_ && current_->info.id == id) {
            worker_.cancel();
            return true;
        }
        for (auto it = queue_.begin(); it != queue_.end(); ++it) {
            if (it->info.id == id) {
                Entry entry = std::move(*it);
                queue_.erase(it);
                entry.info.state = TaskState::cancelled;
                retire(std::move(entry));
                return true;
            }
        }
        return false;
    }

    void TaskCenter::cancelAll() {
        std::vector<int> ids;
        for (const Entry& entry : queue_) {
            ids.push_back(entry.info.id);
        }
        for (auto it = ids.rbegin(); it != ids.rend(); ++it) {
            cancel(*it);   // the last first, so the running task does not start the next one meanwhile
        }
        if (current_) {
            cancel(current_->info.id);
        }
    }

    void TaskCenter::forget(const void* owner) {
        if (owner == nullptr) {
            return;
        }
        if (current_ && current_->owner == owner) {
            current_->finished = nullptr;
        }
        for (Entry& entry : queue_) {
            if (entry.owner == owner) {
                entry.finished = nullptr;
            }
        }
    }

    std::vector<TaskInfo> TaskCenter::tasks() const {
        std::vector<TaskInfo> list(finished_.begin(), finished_.end());
        if (current_) {
            list.push_back(current_->info);
        }
        for (const Entry& entry : queue_) {
            list.push_back(entry.info);
        }
        return list;
    }

    std::optional<TaskInfo> TaskCenter::find(int id) const {
        for (const TaskInfo& info : tasks()) {
            if (info.id == id) {
                return info;
            }
        }
        return std::nullopt;
    }

    std::optional<TaskInfo> TaskCenter::current() const {
        if (!current_) {
            return std::nullopt;
        }
        return current_->info;
    }

    std::size_t TaskCenter::pending() const {
        return queue_.size() + (current_ ? 1 : 0);
    }

    void TaskCenter::clearFinished() {
        if (!finished_.empty()) {
            finished_.clear();
            onChanged(*this);
        }
    }

}
