#include "curvy/ui/workspace/activitycontroller.h"

#include <newui/controls.h>
#include <newui/view.h>

#include <cmath>

namespace curvy {

    namespace {

        template <typename T>
        T* findIn(newui::View& root, const char* name) {
            return dynamic_cast<T*>(root.findView(name));
        }

        // Flex does not measure text: a label that changes its text is sized to it here.
        void setFitted(newui::Label* label, const std::string& text) {
            if (label == nullptr || label->text() == text) {
                return;
            }
            label->setText(text);
            if (auto* style = dynamic_cast<newui::LabelStyle*>(&label->style())) {
                label->setDesiredSize(newui::Size(std::ceil(style->resolvedFont().measureText(text).width) + 4.0f, label->bounds().size().height));
            }
        }

        void setShown(newui::View* view, bool shown) {
            if (view != nullptr && view->isVisible() != shown) {
                view->setVisible(shown);
            }
        }

    }

    ActivityController::ActivityController(newui::RunLoop& loop) : tasks_(std::make_unique<TaskCenter>(loop)) {
    }

    void ActivityController::beforeDestruction() {
        tasks_.reset();   // cancels and waits while the run loop and everything the tasks were given still exist
    }

    std::string ActivityController::taskPaneLabel(const TaskInfo& running, std::size_t queued) {
        return queued == 0 ? running.label : running.label + " (+" + std::to_string(queued) + " queued)";
    }

    std::string ActivityController::taskPanePercent(float fraction) {
        return fraction < 0.0f ? std::string() : std::to_string(int(fraction * 100.0f)) + "%";
    }

    std::string ActivityController::badgeText(std::size_t unseen) {
        return std::to_string(unseen) + (unseen == 1 ? " problem" : " problems");
    }

    void ActivityController::bindStatus(newui::View& root) {
        taskPane_ = root.findView("taskPane");
        taskLabel_ = findIn<newui::Label>(root, "taskLabel");
        taskProgress_ = findIn<newui::Progress>(root, "taskProgress");
        taskPercent_ = findIn<newui::Label>(root, "taskPercent");
        taskCancel_ = findIn<newui::Label>(root, "taskCancel");
        logBadge_ = findIn<newui::Label>(root, "logBadge");
        connect(tasks_->onChanged, [this](TaskCenter&) {
            refreshStatus();
            return newui::SyncReturn::Handled;
        });
        connect(log_.onAdded, [this](MessageLog&, const LogMessage&) {
            refreshStatus();
            return newui::SyncReturn::Handled;
        });
        connect(log_.onChanged, [this](MessageLog&) {
            refreshStatus();
            return newui::SyncReturn::Handled;
        });
        if (taskCancel_ != nullptr) {
            connect(taskCancel_->onClick, [this](newui::Control&) {
                if (const std::optional<TaskInfo> running = tasks_->current()) {
                    tasks_->cancel(running->id);
                }
                return newui::SyncReturn::Handled;
            });
        }
        if (logBadge_ != nullptr) {
            connect(logBadge_->onClick, [this](newui::Control&) {
                log_.markSeen();
                onShowLog(*this);
                return newui::SyncReturn::Handled;
            });
        }
        refreshStatus();
    }

    void ActivityController::refreshStatus() {
        const std::optional<TaskInfo> running = tasks_->current();
        if (running) {
            setFitted(taskLabel_, taskPaneLabel(*running, tasks_->pending() - 1));
            setFitted(taskPercent_, taskPanePercent(running->fraction));
            if (taskProgress_ != nullptr) {
                taskProgress_->setValue(running->fraction < 0.0f ? 0.0f : running->fraction);
            }
        }
        setShown(taskPane_, running.has_value());
        if (log_.unseen() > 0) {
            setFitted(logBadge_, badgeText(log_.unseen()));
        }
        setShown(logBadge_, log_.unseen() > 0);
        if (taskPane_ != nullptr && taskPane_->parent() != nullptr) {
            float width = 0.0f;
            int shownChildren = 0;
            for (newui::View* child : {static_cast<newui::View*>(taskLabel_), static_cast<newui::View*>(taskProgress_),
                                       static_cast<newui::View*>(taskPercent_), static_cast<newui::View*>(taskCancel_)}) {
                if (child != nullptr) {
                    width += child->desiredSize().width > 0.0f ? child->desiredSize().width : child->bounds().size().width;
                    ++shownChildren;
                }
            }
            width += 8.0f * float(shownChildren > 0 ? shownChildren - 1 : 0);
            taskPane_->setDesiredSize(newui::Size(width, taskPane_->bounds().size().height));
            taskPane_->updateLayout();
            taskPane_->parent()->updateLayout();
        }
    }

}
