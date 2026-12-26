#pragma once

#include <cstdint>
#include <string_view>

// Recording filters for Logger::addLog — what Preferences -> Logging lets the
// user turn off. Kept free of ImGui/WinAPI so the rules are unit-testable.
namespace logging {

    // One bit per recordable category; the bits form the mask handed to
    // Logger::setRecordFilters and follow the "[TAG] " prefix of a raw message.
    enum RecordCategory : std::uint8_t {
        RECORD_APP              = 1u << 0,  // [APP], [TEST]
        RECORD_DDE_CONNECTION   = 1u << 1,  // [DDE] connection lifecycle, retries, errors
        RECORD_DDE_TRAFFIC      = 1u << 2,  // [DDE] per-request submit/send/receive lines
        RECORD_GUI              = 1u << 3,  // [GUI]
        RECORD_SERVICES         = 1u << 4,  // [InitLoadService], [SurfaceProfileService], ...
        RECORD_SETTINGS_UPDATES = 1u << 5,  // [SETTINGS], [UPDATE]
        RECORD_ALL              = 0x3F,
    };

    // True when a raw (untimestamped) message passes the recording filters.
    // A disabled category still records its problem lines, and a message whose
    // tag is missing or unrecognised is never dropped: a filter must not be
    // able to hide a diagnosis.
    [[nodiscard]] bool recordFilterAllows(std::string_view message,
                                          std::uint8_t enabledCategories);

    // True for lines that report a problem: the error/failed/timeout word list
    // plus the "timed out" phrase. Words match as standalone tokens, so a
    // parameter such as "timeout=2000ms" is not read as a failure.
    [[nodiscard]] bool looksLikeProblemLine(std::string_view line);

    // Case-insensitive substring test; an empty needle matches everything.
    [[nodiscard]] bool containsNoCase(std::string_view haystack, std::string_view needle);

    // Case-insensitive whole-word test, also rejecting a key=value parameter
    // ("timeout=2000ms" does not contain the word "timeout").
    [[nodiscard]] bool containsWordNoCase(std::string_view haystack, std::string_view word);

}
