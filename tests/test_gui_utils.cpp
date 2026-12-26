#include <gtest/gtest.h>

#include "gui/utils.h"

namespace gui {
namespace {

TEST(FormatCount, SmallNumbersStayPlain) {
    EXPECT_EQ(formatCount(0), "0");
    EXPECT_EQ(formatCount(7), "7");
    EXPECT_EQ(formatCount(999), "999");
}

TEST(FormatCount, GroupsThousands) {
    EXPECT_EQ(formatCount(1000), "1 000");
    EXPECT_EQ(formatCount(12060), "12 060");
    EXPECT_EQ(formatCount(12060000), "12 060 000");
}

TEST(FormatCount, KeepsTheSignOutside) {
    EXPECT_EQ(formatCount(-12060), "-12 060");
}

TEST(MenuBarFit, EverythingFitsWithoutOverflow) {
    EXPECT_EQ(visibleMenuBarItems({50.0f, 60.0f}, 130.0f, 30.0f, 10.0f), 2u);
    EXPECT_EQ(visibleMenuBarItems({50.0f, 60.0f}, 120.0f, 30.0f, 10.0f), 2u);
}

TEST(MenuBarFit, TrailingItemsMoveIntoOverflow) {
    // Total 50+10+60+10+70 = 200 > 190; overflow slot 30 leaves room for the
    // first two items (30+10+50 = 90, +10+60 = 160), but not the third.
    EXPECT_EQ(visibleMenuBarItems({50.0f, 60.0f, 70.0f}, 190.0f, 30.0f, 10.0f), 2u);
}

TEST(MenuBarFit, SpacingIsCountedBetweenItems) {
    // Without spacing both 40px items would fit into 85px; with 10px gaps the
    // total is 90 > 85, so the second item goes to overflow (20+10+40 = 70).
    EXPECT_EQ(visibleMenuBarItems({40.0f, 40.0f}, 85.0f, 20.0f, 10.0f), 1u);
}

TEST(MenuBarFit, NarrowBarKeepsOnlyOverflow) {
    EXPECT_EQ(visibleMenuBarItems({50.0f, 60.0f}, 20.0f, 30.0f, 10.0f), 0u);
}

TEST(MenuBarFit, EmptyMenuNeedsNoItems) {
    EXPECT_EQ(visibleMenuBarItems({}, 100.0f, 30.0f, 10.0f), 0u);
}

} // namespace
} // namespace gui
