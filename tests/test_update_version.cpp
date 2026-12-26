#include <gtest/gtest.h>

#include "gui/update_version_util.h"

using gui::updates::compareVersions;

TEST(UpdateVersion, EqualIgnoringPrefixAndBuildStamp) {
    EXPECT_EQ(compareVersions("v0.9.0-b (build 46605503)", "v0.9.0b"), 0);
    EXPECT_EQ(compareVersions("0.9.0", "v0.9.0"), 0);
}

TEST(UpdateVersion, PrereleaseSuffixSpellingDoesNotMatter) {
    EXPECT_EQ(compareVersions("0.9.0-b", "0.9.0b"), 0);
    EXPECT_EQ(compareVersions("0.9.0-rc1", "0.9.0rc1"), 0);
}

TEST(UpdateVersion, NumericOrdering) {
    EXPECT_LT(compareVersions("0.9.0", "0.9.1"), 0);
    EXPECT_LT(compareVersions("0.9.0", "0.10.0"), 0);
    EXPECT_LT(compareVersions("0.9.0", "1.0.0"), 0);
    EXPECT_GT(compareVersions("1.0.0", "0.9.9"), 0);
}

TEST(UpdateVersion, ReleaseOutranksPrereleaseOfSameNumbers) {
    // The beta build 0.9.0-b must see the final v0.9.0 as an update, and the
    // final build must never be offered a prerelease of the same numbers.
    EXPECT_LT(compareVersions("0.9.0-b", "0.9.0"), 0);
    EXPECT_GT(compareVersions("0.9.0", "0.9.0-b"), 0);
}

TEST(UpdateVersion, EqualSuffixesCompareLexicographically) {
    EXPECT_LT(compareVersions("0.9.0-rc1", "0.9.0-rc2"), 0);
    EXPECT_LT(compareVersions("0.9.0-alpha", "0.9.0-beta"), 0);
}
