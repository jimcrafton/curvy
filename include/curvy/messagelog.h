#pragma once

#include <newui/delegate.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>

namespace curvy {

    enum class Severity { info, warning, error };

    const char* severityName(Severity severity);
    // "info", "warning" or "error"; false for anything else.
    bool parseSeverity(const std::string& name, Severity& severity);

    // @reflect ignore=true
    struct LogMessage {
        std::uint64_t serial = 0;   // counts up from 1 for the life of the log, also across clear()
        std::chrono::system_clock::time_point time;
        Severity severity = Severity::info;
        std::string source;   // "render", "file", "script", ...
        std::string text;
    };

    // What the editor keeps to be read later (docs/task-center.md). Passing hints go to WorkspaceModel::say and are not kept here. The
    // oldest messages go once there are more than the capacity. Main thread only.
    // @reflect ignore=true
    class MessageLog {
    public:
        explicit MessageLog(std::size_t capacity = 1000);

        const LogMessage& add(Severity severity, const std::string& source, const std::string& text);
        const LogMessage& info(const std::string& source, const std::string& text) { return add(Severity::info, source, text); }
        const LogMessage& warning(const std::string& source, const std::string& text) { return add(Severity::warning, source, text); }
        const LogMessage& error(const std::string& source, const std::string& text) { return add(Severity::error, source, text); }

        const std::deque<LogMessage>& messages() const { return messages_; }
        std::size_t capacity() const { return capacity_; }
        void clear();

        // Warnings and errors added since markSeen() (the status bar's badge).
        std::size_t unseen() const { return unseen_; }
        void markSeen();

        newui::Delegate<MessageLog, const LogMessage&> onAdded;
        // Cleared, or the unseen count went back to 0.
        newui::Delegate<MessageLog> onChanged;

    private:
        std::deque<LogMessage> messages_;
        std::size_t capacity_;
        std::uint64_t nextSerial_ = 1;
        std::size_t unseen_ = 0;
    };

}
