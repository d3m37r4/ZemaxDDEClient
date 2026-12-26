#include "logger/log_record_filter.h"

#include <cctype>
#include <cstddef>
#include <iterator>

namespace logging {
    namespace {

        char toLower(char c) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }

        bool isWordChar(char c) {
            return std::isalnum(static_cast<unsigned char>(c)) != 0;
        }

        bool containsNoCaseImpl(std::string_view haystack, std::string_view needle) {
            if (needle.empty()) {
                return true;
            }
            if (needle.size() > haystack.size()) {
                return false;
            }
            for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
                size_t j = 0;
                while (j < needle.size() && toLower(haystack[i + j]) == toLower(needle[j])) {
                    ++j;
                }
                if (j == needle.size()) {
                    return true;
                }
            }
            return false;
        }

        /// Matches a word only as a standalone token: no alphanumeric neighbours
        /// and not a key=value parameter ("timeout=2000ms" is a parameter, not
        /// a failure).
        bool containsWordNoCaseImpl(std::string_view haystack, std::string_view word) {
            if (word.empty() || word.size() > haystack.size()) {
                return false;
            }
            for (size_t i = 0; i + word.size() <= haystack.size(); ++i) {
                bool match = true;
                for (size_t j = 0; j < word.size(); ++j) {
                    if (toLower(haystack[i + j]) != toLower(word[j])) {
                        match = false;
                        break;
                    }
                }
                if (!match) {
                    continue;
                }
                const bool beforeOk = i == 0 || !isWordChar(haystack[i - 1]);
                const size_t end = i + word.size();
                const bool afterOk = end == haystack.size() ||
                                     (!isWordChar(haystack[end]) && haystack[end] != '=');
                if (beforeOk && afterOk) {
                    return true;
                }
            }
            return false;
        }

        bool containsAnyWord(std::string_view line, const std::string_view* words, size_t count) {
            for (size_t i = 0; i < count; ++i) {
                if (containsWordNoCaseImpl(line, words[i])) {
                    return true;
                }
            }
            return false;
        }

        // The per-request lines a bulk calculation writes for every single
        // request: a map run issues 12k+ requests, so these drown everything
        // else. The remaining [DDE] lines describe the connection and stay.
        // "GetRefresh:" carries a colon on purpose: it is the marker written
        // right before submitRequest("GetRefresh"), while "GetRefresh returned"
        // and "GetRefresh failed" are the outcome and stay with the connection.
        constexpr std::string_view kTrafficMarkers[] = {
            "Submitted request",
            "Sent request",
            "Received message",
            "Received data for",
            "GetRefresh:",
        };

        /// Tag of a raw "[TAG] message" line; empty when there is none.
        std::string_view tagOf(std::string_view message) {
            if (message.empty() || message.front() != '[') {
                return {};
            }
            const size_t close = message.find(']');
            if (close == std::string_view::npos || close == 1) {
                return {};
            }
            return message.substr(1, close - 1);
        }

        /// Text right after "[TAG]", where the traffic markers live.
        std::string_view bodyOf(std::string_view message) {
            const size_t close = message.find(']');
            if (close == std::string_view::npos) {
                return {};
            }
            std::string_view rest = message.substr(close + 1);
            if (!rest.empty() && rest.front() == ' ') {
                rest.remove_prefix(1);
            }
            return rest;
        }

        bool isDdeTraffic(std::string_view body) {
            for (const std::string_view marker : kTrafficMarkers) {
                if (body.starts_with(marker)) {
                    return true;
                }
            }
            return false;
        }

        /// Bit of the category a raw message belongs to; 0 when unrecognised.
        std::uint8_t categoryBit(std::string_view message) {
            const std::string_view tag = tagOf(message);
            if (tag == "APP" || tag == "TEST") {
                return RECORD_APP;
            }
            if (tag == "DDE") {
                return isDdeTraffic(bodyOf(message)) ? RECORD_DDE_TRAFFIC
                                                     : RECORD_DDE_CONNECTION;
            }
            if (tag == "GUI") {
                return RECORD_GUI;
            }
            if (tag == "SETTINGS" || tag == "UPDATE") {
                return RECORD_SETTINGS_UPDATES;
            }
            // Every service module is named "...Service", so a new one joins
            // this category without a code change.
            if (tag.ends_with("Service")) {
                return RECORD_SERVICES;
            }
            return 0;
        }
    }

    bool containsNoCase(std::string_view haystack, std::string_view needle) {
        return containsNoCaseImpl(haystack, needle);
    }

    bool containsWordNoCase(std::string_view haystack, std::string_view word) {
        return containsWordNoCaseImpl(haystack, word);
    }

    bool looksLikeProblemLine(std::string_view line) {
        static constexpr std::string_view kWords[] = {
            "error", "failed", "failure", "timeout", "exception", "cancelled", "canceled",
            "critical", "warning",
        };
        if (containsAnyWord(line, kWords, std::size(kWords))) {
            return true;
        }
        // "Point 42 timed out, skipping" — "timed out" never matches the
        // single word "timeout", so the phrase needs its own test.
        return containsNoCaseImpl(line, "timed out");
    }

    bool recordFilterAllows(std::string_view message, std::uint8_t enabledCategories) {
        const std::uint8_t bit = categoryBit(message);
        if (bit == 0) {
            return true;
        }
        if ((enabledCategories & bit) != 0) {
            return true;
        }
        return looksLikeProblemLine(message);
    }

}
