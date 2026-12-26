#pragma once

// Version comparison for the update checker. Releases are tagged "v0.9.0b"
// while the running build reports "v0.9.0-b (build 46605503)", so the parser
// accepts an optional "v" prefix, drops everything after the first space (the
// build stamp) and treats "0.9.0b" / "0.9.0-b" as the same prerelease.

#include <string_view>

namespace gui::updates {
    /// -1 / 0 / +1: a is older than b / equal / a is newer than b.
    /// Numeric major.minor.patch first; on a tie a bare version outranks a
    /// prerelease ("0.9.0" > "0.9.0-b"), equal suffixes compare
    /// lexicographically ("0.9.0-rc1" < "0.9.0-rc2").
    [[nodiscard]] int compareVersions(std::string_view a, std::string_view b);
} // namespace gui::updates
