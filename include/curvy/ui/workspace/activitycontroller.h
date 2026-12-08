#pragma once

#include "curvy/services/messagelog.h"
#include "curvy/services/taskcenter.h"

#include <newui/controllers.h>
#include <newui/delegate.h>
#include <newui/runloop.h>

#include <cstddef>
#include <memory>
#include <string>

namespace newui {
    class Label;
    class Progress;
    class View;
}

namespace curvy {

    // The workspace's background tasks and message log (docs/task-center.md), and the hint bar's task pane and log badge that show them.
    // Owned by the root view and made before the feature controllers that queue tasks or log, so it is freed after them; freeing it
    // cancels the tasks and waits for the running one.
    // @reflect ignore=true
    class ActivityController : public newui::Controller {
    public:
        explicit ActivityController(newui::RunLoop& loop);

        MessageLog& log() { return log_; }
        TaskCenter& tasks() { return *tasks_; }

        // Shows the tasks and the unseen problems in these views of `root`: taskPane (taskLabel, taskProgress, taskPercent, taskCancel)
        // while a task runs or waits, logBadge while the log has unseen warnings or errors. Missing views are left out.
        void bindStatus(newui::View& root);

        // "Rendering 24 frames (+1 queued)"
        static std::string taskPaneLabel(const TaskInfo& running, std::size_t queued);
        // "42%", or "" while the fraction is unknown.
        static std::string taskPanePercent(float fraction);
        // "1 problem", "3 problems"
        static std::string badgeText(std::size_t unseen);

        // The badge was clicked: the unseen count is already back to 0; whoever shows the log shows it.
        newui::Delegate<ActivityController> onShowLog;

    protected:
        void beforeDestruction() override;

    private:
        void refreshStatus();

        MessageLog log_;
        std::unique_ptr<TaskCenter> tasks_;
        newui::View* taskPane_ = nullptr;
        newui::Label* taskLabel_ = nullptr;
        newui::Progress* taskProgress_ = nullptr;
        newui::Label* taskPercent_ = nullptr;
        newui::Label* taskCancel_ = nullptr;
        newui::Label* logBadge_ = nullptr;
    };

}
