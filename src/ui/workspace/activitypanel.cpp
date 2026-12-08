#include "curvy/ui/workspace/activitypanel.h"

#include "curvy/ui/workspace/theme.h"
#include "curvy/ui/workspace/uifont.h"

#include <newui/bundle.h>
#include <newui/fontmanager.h>
#include <newui/uicolormanager.h>

#include <algorithm>
#include <any>
#include <cstdio>
#include <ctime>
#include <functional>
#include <stdexcept>

namespace curvy {

    using namespace newui;

    namespace {
        constexpr float kPad = 10.0f;
        constexpr float kGap = 6.0f;
        constexpr float kTitleHeight = 14.0f;
        constexpr float kTasksHeight = 84.0f;
        constexpr float kMinLog = 48.0f;
        constexpr float kClearWidth = 64.0f;
        constexpr float kPreferredHeight = 300.0f;
        constexpr std::uint32_t kWarningColour = 0xFFB454;
        constexpr std::uint32_t kErrorColour = 0xE5484D;

        double textWidth(const BLFont& font, const std::string& text) {
            BLGlyphBuffer glyphs;
            glyphs.set_utf8_text(text.c_str(), text.size());
            font.shape(glyphs);
            BLTextMetrics metrics;
            font.get_text_metrics(glyphs, metrics);
            return metrics.advance.x;
        }

        double baselineFor(const BLFont& font, double centerY) {
            const BLFontMetrics& metrics = font.metrics();
            return centerY - (metrics.ascent + metrics.descent) * 0.5 + metrics.ascent;
        }

        BLRgba32 roleColour(UIColorRole role) {
            return UIColorManager::colorFor(role).toBLRgba32();
        }

        BLRgba32 rgbColour(std::uint32_t rgb) {
            return BLRgba32(Theme::argb(rgb));
        }
    }

    // ---- Models ----

    void ActivityTaskModel::setRows(std::vector<TaskInfo> rows) {
        rows_ = std::move(rows);
        onChanged(*this);
    }

    void ActivityTaskModel::clear() {
        rows_.clear();
        ListModel::clear();
    }

    std::any ActivityTaskModel::value(const std::any& key) {
        const std::size_t* index = std::any_cast<std::size_t>(&key);
        if (index == nullptr || *index >= rows_.size()) {
            return std::any();
        }
        return rows_[*index].label;
    }

    void ActivityMessageModel::setRows(std::vector<LogMessage> rows) {
        rows_ = std::move(rows);
        onChanged(*this);
    }

    void ActivityMessageModel::clear() {
        rows_.clear();
        ListModel::clear();
    }

    std::any ActivityMessageModel::value(const std::any& key) {
        const std::size_t* index = std::any_cast<std::size_t>(&key);
        if (index == nullptr || *index >= rows_.size()) {
            return std::any();
        }
        return rows_[*index].text;
    }

    // ---- Items ----

    void ActivityTaskItem::paint(BLContext& ctx, const Rect& rect, std::size_t index, ListController& controller) {
        Item::paint(ctx, rect);
        auto* model = dynamic_cast<ActivityTaskModel*>(controller.model());
        const TaskInfo* task = model != nullptr ? model->row(index) : nullptr;
        const Font font = uiFont(12.0f, controlSizeOf(controller));
        BLFont* base = font.blFont();
        if (task == nullptr || base == nullptr || !base->is_valid()) {
            return;
        }
        const Rect& bounds = clientBounds();
        const double centerY = bounds.top() + bounds.size().height * 0.5;
        const double left = bounds.left() + 6.0;
        const BLRgba32 textColour = roleColour(isSelected() ? UIColorRole::HighlightText : UIColorRole::ControlText);
        const std::string state = ActivityPanel::stateText(*task);
        const double stateLeft = bounds.left() + bounds.size().width - 8.0 - textWidth(*base, state);
        ctx.save();
        BLRgba32 stateColour = roleColour(UIColorRole::MutedText);
        if (task->state == TaskState::failed) {
            stateColour = rgbColour(kErrorColour);
        } else if (task->state == TaskState::cancelled) {
            stateColour = rgbColour(kWarningColour);
        }
        ctx.set_fill_style(isSelected() ? textColour : stateColour);
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(stateLeft, baselineFor(*base, centerY))), *base, state.c_str(), state.size());
        if (task->state == TaskState::running && task->fraction >= 0.0f) {
            const double width = bounds.size().width - 12.0;
            ctx.set_fill_style(rgbColour(Theme::current().accent));
            ctx.fill_rect(BLRect(left, bounds.top() + bounds.size().height - 3.0, width * double(task->fraction), 2.0));
        }
        ctx.clip_to_rect(BLRect(left, bounds.top(), (std::max)(stateLeft - 6.0 - left, 0.0), bounds.size().height));
        ctx.set_fill_style(textColour);
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(left, baselineFor(*base, centerY))), *base, task->label.c_str(), task->label.size());
        ctx.restore();
    }

    void ActivityMessageItem::paint(BLContext& ctx, const Rect& rect, std::size_t index, ListController& controller) {
        Item::paint(ctx, rect);
        auto* model = dynamic_cast<ActivityMessageModel*>(controller.model());
        const LogMessage* message = model != nullptr ? model->row(index) : nullptr;
        const Font font = uiFont(12.0f, controlSizeOf(controller));
        BLFont* base = font.blFont();
        if (message == nullptr || base == nullptr || !base->is_valid()) {
            return;
        }
        const Rect& bounds = clientBounds();
        const double centerY = bounds.top() + bounds.size().height * 0.5;
        double x = bounds.left() + 6.0;
        const BLRgba32 muted = isSelected() ? roleColour(UIColorRole::HighlightText) : roleColour(UIColorRole::MutedText);
        ctx.save();
        const std::string clock = ActivityPanel::clockText(message->time);
        ctx.set_fill_style(muted);
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baselineFor(*base, centerY))), *base, clock.c_str(), clock.size());
        x += textWidth(*base, clock) + 8.0;
        BLRgba32 dot = roleColour(UIColorRole::MutedText);
        if (message->severity == Severity::warning) {
            dot = rgbColour(kWarningColour);
        } else if (message->severity == Severity::error) {
            dot = rgbColour(kErrorColour);
        }
        ctx.set_fill_style(dot);
        ctx.fill_circle(BLCircle(x + 3.5, centerY, 3.5));
        x += 13.0;
        const std::string source = message->source + "  ";
        ctx.set_fill_style(muted);
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baselineFor(*base, centerY))), *base, source.c_str(), source.size());
        x += textWidth(*base, source);
        ctx.clip_to_rect(BLRect(x, bounds.top(), (std::max)(bounds.left() + bounds.size().width - 4.0 - x, 0.0), bounds.size().height));
        ctx.set_fill_style(roleColour(isSelected() ? UIColorRole::HighlightText : UIColorRole::ControlText));
        ctx.fill_utf8_text(newui::pixelSnappedText(ctx, BLPoint(x, baselineFor(*base, centerY))), *base, message->text.c_str(), message->text.size());
        ctx.restore();
    }

    // ---- Panel ----

    std::string ActivityPanel::stateText(const TaskInfo& task) {
        if (task.state == TaskState::running) {
            return task.fraction < 0.0f ? std::string("running") : "running " + std::to_string(int(task.fraction * 100.0f)) + "%";
        }
        return taskStateName(task.state);
    }

    std::string ActivityPanel::clockText(std::chrono::system_clock::time_point time) {
        const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
        std::tm local{};
        localtime_s(&local, &seconds);
        char text[16];
        std::snprintf(text, sizeof(text), "%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec);
        return text;
    }

    bool ActivityPanel::passes(Filter filter, Severity severity) {
        switch (filter) {
            case Filter::Problems:
                return severity != Severity::info;
            case Filter::Errors:
                return severity == Severity::error;
            default:
                return true;
        }
    }

    ActivityPanel::ActivityPanel(TaskCenter& tasks, MessageLog& log) : Panel("activity", "Activity"), tasks_(tasks), log_(log) {
        View* loaded = Bundle::instance().loadView("activityPanel");
        root_ = dynamic_cast<SubView*>(loaded);
        if (root_ == nullptr) {
            if (loaded != nullptr) {
                loaded->free();
            }
            throw std::runtime_error("ActivityPanel: Resources/activityPanel.newui did not load");
        }
        body().addChild(root_);
        root_->setLayout(nullptr);
        tasksBox_ = dynamic_cast<SubView*>(root_->findView("activityTasksBox"));
        logBox_ = dynamic_cast<SubView*>(root_->findView("activityLogBox"));
        filterTabs_ = dynamic_cast<SegmentedControl*>(root_->findView("activityFilter"));
        const char* required[] = {"activityTasksHeader", "activityTaskButtons", "activityLogHeader", "activityFilterRow", "activityLogButtons"};
        bool complete = tasksBox_ != nullptr && logBox_ != nullptr && filterTabs_ != nullptr;
        for (const char* name : required) {
            auto* row = dynamic_cast<SubView*>(root_->findView(name));
            if (row == nullptr) {
                complete = false;
            } else {
                row->setLayout(nullptr);
            }
        }
        if (!complete) {
            throw std::runtime_error("ActivityPanel: Resources/activityPanel.newui lacks a view the panel needs");
        }
        tasksBox_->setLayout(nullptr);
        logBox_->setLayout(nullptr);

        tasksModel_ = new ActivityTaskModel();
        messagesModel_ = new ActivityMessageModel();
        taskList_ = makeList(*tasksBox_, "activityTasks", "ActivityTaskItem", tasksModel_);
        logList_ = makeList(*logBox_, "activityLog", "ActivityMessageItem", messagesModel_);

        updating_ = true;
        filterTabs_->setSegments({"All", "Problems", "Errors"});
        updating_ = false;
        filterTabs_->onSelectionChanged += [this](SegmentedControl& changed) {
            if (!updating_) {
                setFilter(changed.selectedIndex() == 2 ? Filter::Errors : changed.selectedIndex() == 1 ? Filter::Problems : Filter::All);
            }
            return SyncReturn::Handled;
        };

        const auto click = [this](const char* name, std::function<void()> action) {
            if (auto* button = dynamic_cast<Button*>(root_->findView(name))) {
                button->onClick += [action](Control&) {
                    action();
                    return SyncReturn::Handled;
                };
            }
        };
        click("activityCancel", [this]() { cancelSelected(); });
        click("activityCancelAll", [this]() { tasks_.cancelAll(); });
        click("activityClearTasks", [this]() { tasks_.clearFinished(); });
        click("activityClearLog", [this]() { log_.clear(); });

        connect(tasks_.onChanged, [this](TaskCenter&) {
            refreshTasks();
            return SyncReturn::Handled;
        });
        connect(log_.onAdded, [this](MessageLog&, const LogMessage&) {
            refreshMessages();
            return SyncReturn::Handled;
        });
        connect(log_.onChanged, [this](MessageLog&) {
            refreshMessages();
            return SyncReturn::Handled;
        });
        body().onSizeChanged += [this](View&, const Size&) {
            layoutAll();
            return SyncReturn::Ignored;
        };
        setPreferredBodyHeight(kPreferredHeight);
        refreshTasks();
        refreshMessages();
    }

    ListView* ActivityPanel::makeList(SubView& box, const char* name, const char* itemClass, ListModel* model) {
        for (SubView* child : std::vector<SubView*>(box.childViews())) {   // the mockup's placeholder list
            child->free();
        }
        auto* scroll = new ScrollView();
        box.addChild(scroll);
        auto* list = new ListView();
        list->setName(name);
        scroll->addChild(list);
        auto* controller = new ListController();
        list->setController(controller);   // the list owns it
        controller->setDefaultItemClassName(itemClass);
        list->setModel(model);
        return list;
    }

    void ActivityPanel::layoutAll() {
        const Rect own = body().bounds();
        const float width = own.width();
        const float row = controlRowHeight(root_->effectiveControlSize());
        const float fixedPart = 8.0f + 2.0f * (kTitleHeight + kGap) + kTasksHeight + kGap + row + kGap + 4.0f + row + kGap + kPad;
        const float height = (std::max)(own.height(), fixedPart + kMinLog);
        const float inner = width - 2.0f * kPad;
        root_->setBounds(Rect(0.0f, 0.0f, width, height));
        body().setContentSize(Size(width, height));

        const auto place = [this](const char* name, const Rect& bounds) {
            if (View* view = root_->findView(name)) {
                view->setBounds(bounds);
            }
        };
        const auto placeButtons = [&place, inner, row](std::initializer_list<const char*> names) {
            const float cell = (inner - float(names.size() - 1) * 5.0f) / float(names.size());
            float x = 0.0f;
            for (const char* name : names) {
                place(name, Rect(x, 0.0f, cell, row));
                x += cell + 5.0f;
            }
        };
        const auto placeList = [](SubView& box, float w, float h) {
            if (!box.childViews().empty()) {
                box.childViews().front()->setBounds(Rect(1.0f, 1.0f, w - 2.0f, h - 2.0f));
            }
        };

        float y = 8.0f;
        place("activityTasksHeader", Rect(kPad, y, inner, kTitleHeight));
        place("activityTasksTitle", Rect(0.0f, 0.0f, inner, kTitleHeight));
        y += kTitleHeight + kGap;
        tasksBox_->setBounds(Rect(kPad, y, inner, kTasksHeight));
        placeList(*tasksBox_, inner, kTasksHeight);
        y += kTasksHeight + kGap;
        place("activityTaskButtons", Rect(kPad, y, inner, row));
        placeButtons({"activityCancel", "activityCancelAll", "activityClearTasks"});
        y += row + kGap + 4.0f;
        place("activityLogHeader", Rect(kPad, y, inner, kTitleHeight));
        place("activityLogTitle", Rect(0.0f, 0.0f, inner, kTitleHeight));
        y += kTitleHeight + kGap;
        const float filterWidth = (std::max)(0.0f, inner - kClearWidth - 5.0f);
        place("activityFilterRow", Rect(kPad, y, filterWidth, row));
        filterTabs_->setBounds(Rect(0.0f, 0.0f, filterWidth, row));
        place("activityLogButtons", Rect(kPad + inner - kClearWidth, y, kClearWidth, row));
        place("activityClearLog", Rect(0.0f, 0.0f, kClearWidth, row));
        y += row + kGap;
        const float logHeight = (std::max)(height - y - kPad, kMinLog);
        logBox_->setBounds(Rect(kPad, y, inner, logHeight));
        placeList(*logBox_, inner, logHeight);
    }

    void ActivityPanel::refreshTasks() {
        std::optional<int> selectedId;
        if (const std::optional<std::size_t> index = taskList_->selectedIndex()) {
            if (const TaskInfo* task = tasksModel_->row(*index)) {
                selectedId = task->id;
            }
        }
        std::vector<TaskInfo> rows = tasks_.tasks();
        updating_ = true;
        tasksModel_->setRows(rows);
        std::optional<std::size_t> keep;
        for (std::size_t i = 0; selectedId && i < rows.size(); ++i) {
            if (rows[i].id == *selectedId) {
                keep = i;
            }
        }
        taskList_->setSelectedIndex(keep);
        updating_ = false;
    }

    void ActivityPanel::refreshMessages() {
        std::vector<LogMessage> rows;
        for (const LogMessage& message : log_.messages()) {
            if (passes(filter_, message.severity)) {
                rows.push_back(message);
            }
        }
        messagesModel_->setRows(std::move(rows));
        if (auto* scroll = dynamic_cast<ScrollView*>(logList_->parent())) {
            if (ScrollBar* bar = scroll->vBar()) {
                bar->setValue(bar->maxValue());   // the newest at the bottom stays in view
            }
        }
    }

    void ActivityPanel::setFilter(Filter filter) {
        if (filter == filter_) {
            return;
        }
        filter_ = filter;
        updating_ = true;
        filterTabs_->setSelectedIndex(filter == Filter::Errors ? 2 : filter == Filter::Problems ? 1 : 0);
        updating_ = false;
        refreshMessages();
    }

    bool ActivityPanel::cancelSelected() {
        if (const std::optional<std::size_t> index = taskList_->selectedIndex()) {
            const TaskInfo* task = tasksModel_->row(*index);
            return task != nullptr && tasks_.cancel(task->id);   // a finished one: nothing to cancel
        }
        if (const std::optional<TaskInfo> running = tasks_.current()) {
            return tasks_.cancel(running->id);
        }
        return false;
    }

}
