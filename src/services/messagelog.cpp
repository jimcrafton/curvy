#include "curvy/services/messagelog.h"

namespace curvy {

    const char* severityName(Severity severity) {
        switch (severity) {
            case Severity::warning:
                return "warning";
            case Severity::error:
                return "error";
            default:
                return "info";
        }
    }

    bool parseSeverity(const std::string& name, Severity& severity) {
        if (name == "info") {
            severity = Severity::info;
        } else if (name == "warning") {
            severity = Severity::warning;
        } else if (name == "error") {
            severity = Severity::error;
        } else {
            return false;
        }
        return true;
    }

    MessageLog::MessageLog(std::size_t capacity) : capacity_(capacity == 0 ? 1 : capacity) {
    }

    const LogMessage& MessageLog::add(Severity severity, const std::string& source, const std::string& text) {
        while (messages_.size() >= capacity_) {
            messages_.pop_front();
        }
        LogMessage message;
        message.serial = nextSerial_++;
        message.time = std::chrono::system_clock::now();
        message.severity = severity;
        message.source = source;
        message.text = text;
        messages_.push_back(std::move(message));
        if (severity != Severity::info) {
            ++unseen_;
        }
        const LogMessage& added = messages_.back();
        onAdded(*this, added);
        return messages_.back();
    }

    void MessageLog::clear() {
        messages_.clear();
        unseen_ = 0;
        onChanged(*this);
    }

    void MessageLog::markSeen() {
        if (unseen_ != 0) {
            unseen_ = 0;
            onChanged(*this);
        }
    }

}
