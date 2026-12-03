#include "gui/log_filter_util.h"

#include <cstddef>

#include "logger/log_record_filter.h"

namespace gui::logs {

    LogLevel levelOf(std::string_view line) {
        const size_t timestampEnd = line.find(']');
        if (timestampEnd == std::string_view::npos) {
            return LogLevel::Unknown;
        }
        size_t pos = timestampEnd + 1;
        while (pos < line.size() && line[pos] == ' ') {
            ++pos;
        }
        if (pos >= line.size() || line[pos] != '[') {
            return LogLevel::Unknown;
        }
        const size_t tagEnd = line.find(']', pos + 1);
        if (tagEnd == std::string_view::npos || tagEnd == pos + 1) {
            return LogLevel::Unknown;
        }
        const std::string_view tag = line.substr(pos + 1, tagEnd - pos - 1);
        if (tag == "APP") {
            return LogLevel::App;
        }
        if (tag == "DDE") {
            return LogLevel::Dde;
        }
        if (tag == "GUI") {
            return LogLevel::Gui;
        }
        return LogLevel::Service;
    }

    // The matching rules live in logger/ so the recording filter and this
    // display filter cannot drift apart: a line the logger keeps must be a
    // line the panel can recognise as a problem.
    bool containsNoCase(std::string_view haystack, std::string_view needle) {
        return logging::containsNoCase(haystack, needle);
    }

    bool looksLikeProblem(std::string_view line) {
        return logging::looksLikeProblemLine(line);
    }

    bool looksLikeSuccess(std::string_view line) {
        static constexpr std::string_view kWords[] = {
            "success", "successful", "completed", "connected", "ready", "saved",
            "applied", "loaded", "initialized", "exported", "copied", "cleaned",
            "started", "opened",
        };
        for (const std::string_view word : kWords) {
            if (logging::containsWordNoCase(line, word)) {
                return true;
            }
        }
        return false;
    }

}
