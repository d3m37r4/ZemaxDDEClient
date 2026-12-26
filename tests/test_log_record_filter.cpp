#include <gtest/gtest.h>

#include "logger/log_record_filter.h"

namespace {

using logging::RECORD_ALL;
using logging::RECORD_APP;
using logging::RECORD_DDE_CONNECTION;
using logging::RECORD_DDE_TRAFFIC;
using logging::RECORD_GUI;
using logging::RECORD_SERVICES;
using logging::RECORD_SETTINGS_UPDATES;
using logging::recordFilterAllows;

/// Mask with a single category switched off.
constexpr std::uint8_t without(std::uint8_t bit) {
    return static_cast<std::uint8_t>(RECORD_ALL & ~bit);
}

}

TEST(LogRecordFilter, EverythingIsRecordedByDefault) {
    const std::uint8_t all = RECORD_ALL;
    EXPECT_TRUE(recordFilterAllows("[APP] Application started", all));
    EXPECT_TRUE(recordFilterAllows("[TEST] Test run finished", all));
    EXPECT_TRUE(recordFilterAllows("[DDE] Connection established successfully", all));
    EXPECT_TRUE(recordFilterAllows("[DDE] Sent request #7: 'GetFieldData'", all));
    EXPECT_TRUE(recordFilterAllows("[GUI] GUI initialized (theme: Dark)", all));
    EXPECT_TRUE(recordFilterAllows("[InitLoadService] lensName = 'LENS'", all));
    EXPECT_TRUE(recordFilterAllows("[SETTINGS] Theme changed -> Dark", all));
    EXPECT_TRUE(recordFilterAllows("[UPDATE] Check finished", all));
}

TEST(LogRecordFilter, EachCategoryIsGatedByItsOwnBit) {
    EXPECT_FALSE(recordFilterAllows("[APP] Main loop started", without(RECORD_APP)));
    EXPECT_FALSE(recordFilterAllows("[TEST] Test run finished", without(RECORD_APP)));
    EXPECT_FALSE(recordFilterAllows("[GUI] GUI initialized", without(RECORD_GUI)));
    EXPECT_FALSE(recordFilterAllows("[InitLoadService] Fields=3", without(RECORD_SERVICES)));
    EXPECT_FALSE(recordFilterAllows("[SurfaceProfileService] Export done", without(RECORD_SERVICES)));
    EXPECT_FALSE(recordFilterAllows("[IrregularityMapService] Map done", without(RECORD_SERVICES)));
    EXPECT_FALSE(recordFilterAllows("[SETTINGS] Theme changed -> Dark",
                                    without(RECORD_SETTINGS_UPDATES)));
    EXPECT_FALSE(recordFilterAllows("[UPDATE] Check finished",
                                    without(RECORD_SETTINGS_UPDATES)));

    // Switching one category off leaves the others recording.
    EXPECT_TRUE(recordFilterAllows("[GUI] GUI initialized", without(RECORD_APP)));
    EXPECT_TRUE(recordFilterAllows("[APP] Main loop started", without(RECORD_GUI)));
}

TEST(LogRecordFilter, DdeTrafficIsGatedSeparatelyFromConnection) {
    const std::uint8_t trafficOff = without(RECORD_DDE_TRAFFIC);
    EXPECT_FALSE(recordFilterAllows(
        "[DDE] Submitted request #12: 'GetFieldData' (svc=Map, timeout=2000ms, retries=1)",
        trafficOff));
    EXPECT_FALSE(recordFilterAllows("[DDE] Sent request #12: 'GetFieldData'", trafficOff));
    EXPECT_FALSE(recordFilterAllows("[DDE] Received message: 4104", trafficOff));
    EXPECT_FALSE(recordFilterAllows("[DDE] Received data for #12: 'GetFieldData'", trafficOff));
    // The marker written right before submitRequest("GetRefresh") is traffic too.
    EXPECT_FALSE(recordFilterAllows("[DDE] GetRefresh: copying the LDE into the server lens",
                                    trafficOff));

    // The connection lifecycle is a different bit and stays readable.
    EXPECT_TRUE(recordFilterAllows("[DDE] Connection established successfully", trafficOff));
    EXPECT_TRUE(recordFilterAllows("[DDE] State: Idle -> Connected", trafficOff));
    EXPECT_TRUE(recordFilterAllows("[DDE] Retry #1 for request #12", trafficOff));
    // The refresh outcome is not the request itself: losing it would hide that
    // the lens could not be updated.
    EXPECT_TRUE(recordFilterAllows("[DDE] GetRefresh returned \"-1\": the lens cannot be updated",
                                   trafficOff));
    EXPECT_TRUE(recordFilterAllows("[DDE] GetRefresh failed: request timed out", trafficOff));

    const std::uint8_t connectionOff = without(RECORD_DDE_CONNECTION);
    EXPECT_FALSE(recordFilterAllows("[DDE] Connection terminated", connectionOff));
    EXPECT_FALSE(recordFilterAllows("[DDE] Retry #1 for request #12", connectionOff));
    EXPECT_TRUE(recordFilterAllows("[DDE] Sent request #12: 'GetFieldData'", connectionOff));
    // Proof of the classification: with the connection bit off the outcome line
    // disappears, so it belongs to connection and not to traffic (where it
    // would survive, traffic still being on).
    EXPECT_FALSE(recordFilterAllows("[DDE] GetRefresh returned \"-1\": the lens cannot be updated",
                                    connectionOff));
}

TEST(LogRecordFilter, ProblemLinesSurviveADisabledCategory) {
    const std::uint8_t none = 0;
    EXPECT_TRUE(recordFilterAllows("[DDE] ERROR: Connection lost - no response", none));
    EXPECT_TRUE(recordFilterAllows("[DDE] CRITICAL: Exception in onError", none));
    EXPECT_TRUE(recordFilterAllows("[DDE] WARNING: Data mismatch or no handler for atom 5", none));
    EXPECT_TRUE(recordFilterAllows("[DDE] ERROR: Request #3 timed out (max retries exceeded)", none));
    EXPECT_TRUE(recordFilterAllows("[SurfaceProfileService] Point 42 timed out, skipping", none));
    EXPECT_TRUE(recordFilterAllows("[APP] Application failed to initialize", none));
    EXPECT_TRUE(recordFilterAllows("[GUI] Save dialog failed: cancelled", none));
}

TEST(LogRecordFilter, OrdinaryLinesDoNotBypassTheFilter) {
    const std::uint8_t none = 0;
    // timeout=2000ms is a request parameter, not a failure.
    EXPECT_FALSE(recordFilterAllows(
        "[DDE] Submitted request #6: 'GetWave,0' "
        "(svc=InitialDataLoad, timeout=2000ms, retries=1)",
        none));
    EXPECT_FALSE(recordFilterAllows("[DDE] Sent request #7: 'GetFieldData'", none));
    EXPECT_FALSE(recordFilterAllows("[APP] errorCode=0", none));
    EXPECT_FALSE(recordFilterAllows("[APP] Main loop started", none));
}

TEST(LogRecordFilter, UntaggedAndUnknownLinesAlwaysRecord) {
    const std::uint8_t none = 0;
    EXPECT_TRUE(recordFilterAllows("plain text without a tag", none));
    EXPECT_TRUE(recordFilterAllows("", none));
    EXPECT_TRUE(recordFilterAllows("[WEIRD] a line from a future module", none));
    EXPECT_TRUE(recordFilterAllows("[] empty tag", none));
}
