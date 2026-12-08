#pragma once

#include "curvy/services/messagelog.h"
#include "curvy/ui/workspace/panel.h"
#include "curvy/services/taskcenter.h"

#include <newui/controls.h>
#include <newui/items.h>
#include <newui/models.h>
#include <newui/segmentedcontrol.h>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace curvy {

    // The Activity panel's task rows: a snapshot of TaskCenter::tasks().
    // @reflect ignore=true
    class ActivityTaskModel : public newui::ListModel {
    public:
        void setRows(std::vector<TaskInfo> rows);
        const TaskInfo* row(std::size_t index) const { return index < rows_.size() ? &rows_[index] : nullptr; }

        void clear() override;
        bool empty() const override { return rows_.empty(); }
        std::size_t size() const override { return rows_.size(); }
        std::any value(const std::any& key = std::any()) override;

    private:
        std::vector<TaskInfo> rows_;
    };

    // The Activity panel's message rows: the log's entries that pass the filter.
    // @reflect ignore=true
    class ActivityMessageModel : public newui::ListModel {
    public:
        void setRows(std::vector<LogMessage> rows);
        const LogMessage* row(std::size_t index) const { return index < rows_.size() ? &rows_[index] : nullptr; }

        void clear() override;
        bool empty() const override { return rows_.empty(); }
        std::size_t size() const override { return rows_.size(); }
        std::any value(const std::any& key = std::any()) override;

    private:
        std::vector<LogMessage> rows_;
    };

    // A task row: the label, and at the right its state or percentage; a thin bar along the bottom while it runs. Reflected, so the list's
    // controller can make it by name.
    class ActivityTaskItem : public newui::ListItem {
    public:
        ActivityTaskItem() = default;
        void paint(BLContext& ctx, const newui::Rect& rect, std::size_t index, newui::ListController& controller) override;
    };

    // A message row: the time, a dot in the severity's colour, the source and the text. Reflected, as ActivityTaskItem.
    class ActivityMessageItem : public newui::ListItem {
    public:
        ActivityMessageItem() = default;
        void paint(BLContext& ctx, const newui::Rect& rect, std::size_t index, newui::ListController& controller) override;
    };

    // The Activity panel of the right dock (Resources/activityPanel.newui, docs/task-center.md): the background tasks on top (Cancel stops
    // the selected one, or the running one when none is selected; Cancel all; Clear finished), the message log below with a severity filter
    // and Clear. It follows the TaskCenter and the MessageLog by itself; both must outlive it (the ActivityController's do).
    // @reflect ignore=true
    class ActivityPanel : public Panel {
    public:
        enum class Filter { All, Problems, Errors };

        ActivityPanel(TaskCenter& tasks, MessageLog& log);

        void refreshTasks();
        void refreshMessages();

        Filter filter() const { return filter_; }
        void setFilter(Filter filter);

        // Cancels the selected task, or the running one when none is selected; false when there is nothing to cancel.
        bool cancelSelected();

        // The rows as they are now, for tests.
        std::size_t taskRowCount() const { return tasksModel_->size(); }
        const TaskInfo* taskRow(std::size_t index) const { return tasksModel_->row(index); }
        std::size_t messageRowCount() const { return messagesModel_->size(); }
        const LogMessage* messageRow(std::size_t index) const { return messagesModel_->row(index); }
        newui::ListView& taskList() { return *taskList_; }

        // "running 42%", "queued", "done", "failed", "cancelled"
        static std::string stateText(const TaskInfo& task);
        // "14:03:27", local time
        static std::string clockText(std::chrono::system_clock::time_point time);
        static bool passes(Filter filter, Severity severity);

    private:
        void layoutAll();
        newui::ListView* makeList(newui::SubView& box, const char* name, const char* itemClass, newui::ListModel* model);

        TaskCenter& tasks_;
        MessageLog& log_;
        newui::SubView* root_ = nullptr;
        newui::SubView* tasksBox_ = nullptr;
        newui::SubView* logBox_ = nullptr;
        newui::SegmentedControl* filterTabs_ = nullptr;
        newui::ListView* taskList_ = nullptr;
        newui::ListView* logList_ = nullptr;
        ActivityTaskModel* tasksModel_ = nullptr;
        ActivityMessageModel* messagesModel_ = nullptr;
        Filter filter_ = Filter::All;
        bool updating_ = false;
    };

}
