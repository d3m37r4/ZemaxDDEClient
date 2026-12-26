#include "gui/update_version_util.h"

#include <cctype>
#include <string>

namespace gui::updates {
    namespace {
        struct ParsedVersion {
            int major = 0;
            int minor = 0;
            int patch = 0;
            /// Everything after the patch number with leading dashes removed, so
            /// that "0.9.0-b" and "0.9.0b" parse identically. Empty = final release.
            std::string suffix;
        };

        ParsedVersion parse(std::string_view s) {
            // Drop the build stamp: the running app reports "v0.9.0-b (build ...)".
            if (const auto space = s.find(' '); space != std::string_view::npos) {
                s = s.substr(0, space);
            }
            if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) {
                s.remove_prefix(1);
            }

            ParsedVersion out;
            const char* p = s.data();
            const char* const end = p + s.size();
            const auto readNumber = [&p, end](int& dst) {
                if (p >= end || !std::isdigit(static_cast<unsigned char>(*p))) return;
                dst = 0;
                while (p < end && std::isdigit(static_cast<unsigned char>(*p))) {
                    dst = dst * 10 + (*p - '0');
                    ++p;
                }
            };

            readNumber(out.major);
            if (p < end && *p == '.') { ++p; readNumber(out.minor); }
            if (p < end && *p == '.') { ++p; readNumber(out.patch); }

            std::string_view rest(p, static_cast<size_t>(end - p));
            while (!rest.empty() && rest.front() == '-') {
                rest.remove_prefix(1);
            }
            out.suffix.assign(rest);
            return out;
        }
    } // namespace

    int compareVersions(std::string_view a, std::string_view b) {
        const ParsedVersion pa = parse(a);
        const ParsedVersion pb = parse(b);
        if (pa.major != pb.major) return pa.major < pb.major ? -1 : 1;
        if (pa.minor != pb.minor) return pa.minor < pb.minor ? -1 : 1;
        if (pa.patch != pb.patch) return pa.patch < pb.patch ? -1 : 1;
        // Same numbers: a final release outranks any prerelease of that version.
        if (pa.suffix.empty() != pb.suffix.empty()) return pa.suffix.empty() ? 1 : -1;
        if (pa.suffix.empty()) return 0;
        return pa.suffix.compare(pb.suffix);
    }
} // namespace gui::updates
