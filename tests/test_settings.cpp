#include <gtest/gtest.h>
#include <fstream>
#include <cstdio>
#include <string>

#include "app/settings.h"

namespace app {
namespace {

// Helpers
static std::string tmpPath(const char* name) {
    return std::string(std::tmpnam(nullptr)) + name;
}

static void writeFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::trunc);
    out << content;
}

// AppSettings::defaults() / reset()
TEST(SettingsDefaults, AllFieldsMatchExpected) {
    auto s = AppSettings::defaults();

    EXPECT_EQ(s.version, AppSettings::kCurrentVersion);
    EXPECT_TRUE(s.general.restoreWindowLayout);
    EXPECT_FALSE(s.general.applyDefaultLayoutOnStartup);
    EXPECT_TRUE(s.general.showWelcomeOnStartup);
    EXPECT_TRUE(s.logging.showLogsOnStartup);
    EXPECT_EQ(s.appearance.themeMode, ThemeMode::System);
    EXPECT_EQ(s.appearance.language, Language::Auto);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.0f);
    EXPECT_EQ(s.dde.connectionTimeoutMs, 5000);
    EXPECT_EQ(s.dde.maxRetryCount, 3);
    EXPECT_EQ(s.dde.maxConnections, 2);
    EXPECT_EQ(s.dde.getNameTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getFileTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getSystemTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getFieldTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getWaveTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getRefreshTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getSurfaceDataProfileTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getSagProfileTimeoutMs, 1000);
    EXPECT_EQ(s.dde.getSurfaceDataMapTimeoutMs, 2000);
    EXPECT_EQ(s.dde.getSagMapTimeoutMs, 1000);
    EXPECT_TRUE(s.plot.showGridByDefault);
    EXPECT_FLOAT_EQ(s.plot.lineWeight, 1.0f);
    EXPECT_FLOAT_EQ(s.plot.markerSize, 5.0f);
    EXPECT_FALSE(s.updates.autoCheckOnStartup);
    EXPECT_EQ(s.updates.channel, UpdateChannel::Stable);
}

TEST(SettingsReset, RestoresDefaults) {
    AppSettings s;
    s.dde.connectionTimeoutMs = 9999;
    s.appearance.themeMode = ThemeMode::Light;
    s.appearance.language = Language::Russian;
    s.appearance.fontScale = 1.5f;
    s.plot.lineWeight = 2.5f;

    s.reset();

    EXPECT_EQ(s.dde.connectionTimeoutMs, 5000);
    EXPECT_EQ(s.appearance.themeMode, ThemeMode::System);
    EXPECT_EQ(s.appearance.language, Language::Auto);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.0f);
    EXPECT_FLOAT_EQ(s.plot.lineWeight, 1.0f);
}

// Enum roundtrip
TEST(ThemeModeRoundtrip, LightDarkSystem) {
    EXPECT_EQ(themeModeFromString(themeModeToString(ThemeMode::Light)),  ThemeMode::Light);
    EXPECT_EQ(themeModeFromString(themeModeToString(ThemeMode::Dark)),   ThemeMode::Dark);
    EXPECT_EQ(themeModeFromString(themeModeToString(ThemeMode::System)), ThemeMode::System);
}

TEST(ThemeModeFromString, InvalidReturnsSystem) {
    EXPECT_EQ(themeModeFromString("invalid"), ThemeMode::System);
    EXPECT_EQ(themeModeFromString(""), ThemeMode::System);
}

TEST(LanguageRoundtrip, AutoEnglishRussian) {
    EXPECT_EQ(languageFromString(languageToString(Language::Auto)),    Language::Auto);
    EXPECT_EQ(languageFromString(languageToString(Language::English)), Language::English);
    EXPECT_EQ(languageFromString(languageToString(Language::Russian)), Language::Russian);
}

TEST(LanguageFromString, InvalidReturnsAuto) {
    EXPECT_EQ(languageFromString("invalid"), Language::Auto);
    EXPECT_EQ(languageFromString(""), Language::Auto);
    EXPECT_EQ(languageFromString("EN"), Language::Auto);
}

// Auto follows the OS locale: only ru* locales select Russian, everything
// else (including an unknown locale) falls back to English; an explicit
// choice always wins over the locale.
TEST(ResolveLanguage, AutoMapsLocale) {
    EXPECT_EQ(resolveLanguage(Language::Auto, "ru-RU"), Language::Russian);
    EXPECT_EQ(resolveLanguage(Language::Auto, "ru"),    Language::Russian);
    EXPECT_EQ(resolveLanguage(Language::Auto, "en-US"), Language::English);
    EXPECT_EQ(resolveLanguage(Language::Auto, "de-DE"), Language::English);
    EXPECT_EQ(resolveLanguage(Language::Auto, ""),      Language::English);
}

TEST(ResolveLanguage, ExplicitChoiceWins) {
    EXPECT_EQ(resolveLanguage(Language::English, "ru-RU"), Language::English);
    EXPECT_EQ(resolveLanguage(Language::Russian, "en-US"), Language::Russian);
}

TEST(UpdateChannelRoundtrip, StableBeta) {
    EXPECT_EQ(updateChannelFromString(updateChannelToString(UpdateChannel::Stable)), UpdateChannel::Stable);
    EXPECT_EQ(updateChannelFromString(updateChannelToString(UpdateChannel::Beta)),   UpdateChannel::Beta);
}

TEST(UpdateChannelFromString, InvalidReturnsStable) {
    EXPECT_EQ(updateChannelFromString("invalid"), UpdateChannel::Stable);
    EXPECT_EQ(updateChannelFromString(""), UpdateChannel::Stable);
}

// Load / save roundtrip
TEST(SettingsLoadSave, RoundtripPreservesValues) {
    std::string path = tmpPath("_settings_roundtrip.json");

    AppSettings s;
    s.dde.connectionTimeoutMs = 7777;
    s.dde.getRefreshTimeoutMs = 2222;
    s.appearance.themeMode = ThemeMode::Dark;
    s.appearance.language = Language::Russian;
    s.appearance.fontScale = 1.25f;
    s.plot.lineWeight = 2.0f;
    s.updates.channel = UpdateChannel::Beta;
    s.general.applyDefaultLayoutOnStartup = true;
    s.general.showWelcomeOnStartup = false;
    ASSERT_TRUE(s.saveToFile(path));

    AppSettings loaded;
    std::string err;
    EXPECT_EQ(loaded.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(loaded.dde.connectionTimeoutMs, 7777);
    EXPECT_EQ(loaded.dde.getRefreshTimeoutMs, 2222);
    EXPECT_EQ(loaded.appearance.themeMode, ThemeMode::Dark);
    EXPECT_EQ(loaded.appearance.language, Language::Russian);
    EXPECT_FLOAT_EQ(loaded.appearance.fontScale, 1.25f);
    EXPECT_FLOAT_EQ(loaded.plot.lineWeight, 2.0f);
    EXPECT_EQ(loaded.updates.channel, UpdateChannel::Beta);
    EXPECT_TRUE(loaded.general.applyDefaultLayoutOnStartup);
    EXPECT_FALSE(loaded.general.showWelcomeOnStartup);

    std::remove(path.c_str());
}

// Load error cases
TEST(SettingsLoad, FileMissingReturnsFileMissing) {
    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason("nonexistent_file_abc123.json", err), AppSettings::LoadResult::FileMissing);
}

TEST(SettingsLoad, ParseErrorReturnsParseError) {
    std::string path = tmpPath("_settings_parse_err.json");
    writeFile(path, "{invalid json!!!}");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::ParseError);
    EXPECT_FALSE(err.empty());

    std::remove(path.c_str());
}

TEST(SettingsLoad, NotAnObjectReturnsNotAnObject) {
    std::string path = tmpPath("_settings_notobj.json");
    writeFile(path, "[1, 2, 3]");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::NotAnObject);

    std::remove(path.c_str());
}

TEST(SettingsLoad, UnknownVersionResetsAndReturns) {
    std::string path = tmpPath("_settings_ver.json");
    writeFile(path, R"({"version": 999})");

    AppSettings s;
    s.dde.connectionTimeoutMs = 7777;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::UnknownVersion);
    EXPECT_FALSE(err.empty());

    std::remove(path.c_str());
}

// DDE clamp
TEST(SettingsClamp, ConnectionTimeoutBelowMin) {
    std::string path = tmpPath("_settings_clamp_min.json");
    writeFile(path, R"({"version": 1, "dde": {"connectionTimeoutMs": 100}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.connectionTimeoutMs, 5000);

    std::remove(path.c_str());
}

TEST(SettingsClamp, ConnectionTimeoutAboveMax) {
    std::string path = tmpPath("_settings_clamp_max.json");
    writeFile(path, R"({"version": 1, "dde": {"connectionTimeoutMs": 99999}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.connectionTimeoutMs, 5000);

    std::remove(path.c_str());
}

TEST(SettingsClamp, RefreshTimeoutValid) {
    std::string path = tmpPath("_settings_clamp_refresh.json");
    writeFile(path, R"({"version": 1, "dde": {"getRefreshTimeoutMs": 2500}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.getRefreshTimeoutMs, 2500);

    std::remove(path.c_str());
}

TEST(SettingsClamp, RefreshTimeoutBelowMinFallsBack) {
    std::string path = tmpPath("_settings_clamp_refresh_min.json");
    writeFile(path, R"({"version": 1, "dde": {"getRefreshTimeoutMs": 1}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.getRefreshTimeoutMs, 2000);

    std::remove(path.c_str());
}

TEST(SettingsClamp, ConnectionTimeoutValid) {
    std::string path = tmpPath("_settings_clamp_valid.json");
    writeFile(path, R"({"version": 1, "dde": {"connectionTimeoutMs": 3000}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.connectionTimeoutMs, 3000);

    std::remove(path.c_str());
}

TEST(SettingsClamp, LineWeightBelowMin) {
    std::string path = tmpPath("_settings_lw.json");
    writeFile(path, R"({"version": 1, "plot": {"lineWeight": 0.1}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.plot.lineWeight, 1.0f);

    std::remove(path.c_str());
}

TEST(SettingsClamp, MarkerSizeAboveMax) {
    std::string path = tmpPath("_settings_ms.json");
    writeFile(path, R"({"version": 1, "plot": {"markerSize": 50.0}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.plot.markerSize, 5.0f);

    std::remove(path.c_str());
}

// Corrupt-but-well-formed JSON must degrade gracefully (never std::terminate):
// loadFromFileWithReason is noexcept, so no exception may escape it.
TEST(SettingsLoad, ColorWithNonNumericElementDoesNotCrash) {
    std::string path = tmpPath("_settings_color_corrupt.json");
    // Third element is a string — a valid JSON array, but not a valid number.
    writeFile(path, R"({"version": 1, "map": {"worstColorSurface": [1.0, 0.0, "red"]}})");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    // Invalid element must be ignored, keeping the default channel value.
    EXPECT_FLOAT_EQ(s.map.worstColorSurface[2], 0.0f);

    std::remove(path.c_str());
}

TEST(SettingsLoad, WrongScalarTypeIsTolerated) {
    std::string path = tmpPath("_settings_wrongtype.json");
    // A string where an integer is expected must be ignored, not throw.
    writeFile(path, R"({"version": 1, "dde": {"maxRetryCount": "many"}})");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.dde.maxRetryCount, 3);

    std::remove(path.c_str());
}

TEST(SettingsClamp, FontScaleBelowMinFallsBack) {
    std::string path = tmpPath("_settings_fs_min.json");
    writeFile(path, R"({"version": 1, "appearance": {"fontScale": 0.1}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.0f);

    std::remove(path.c_str());
}

TEST(SettingsClamp, FontScaleAboveMaxFallsBack) {
    std::string path = tmpPath("_settings_fs_max.json");
    writeFile(path, R"({"version": 1, "appearance": {"fontScale": 5.0}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.0f);

    std::remove(path.c_str());
}

TEST(SettingsClamp, FontScaleValidPreserved) {
    std::string path = tmpPath("_settings_fs_valid.json");
    writeFile(path, R"({"version": 1, "appearance": {"fontScale": 1.5}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.5f);

    std::remove(path.c_str());
}

TEST(SettingsClamp, FontScaleMaxPresetPreserved) {
    std::string path = tmpPath("_settings_fs_maxpreset.json");
    writeFile(path, R"({"version": 1, "appearance": {"fontScale": 3.0}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 3.0f);

    std::remove(path.c_str());
}

TEST(SettingsLoad, FontScaleWrongTypeIsTolerated) {
    std::string path = tmpPath("_settings_fs_wrongtype.json");
    writeFile(path, R"({"version": 1, "appearance": {"fontScale": "large"}})");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_FLOAT_EQ(s.appearance.fontScale, 1.0f);

    std::remove(path.c_str());
}

TEST(SettingsLoad, LanguageFromStringValueLoaded) {
    std::string path = tmpPath("_settings_lang_ru.json");
    writeFile(path, R"({"version": 1, "appearance": {"language": "ru"}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.appearance.language, Language::Russian);

    std::remove(path.c_str());
}

TEST(SettingsLoad, LanguageInvalidValueFallsBackToAuto) {
    std::string path = tmpPath("_settings_lang_bad.json");
    writeFile(path, R"({"version": 1, "appearance": {"language": "french"}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.appearance.language, Language::Auto);

    std::remove(path.c_str());
}

TEST(SettingsLoad, LanguageMissingKeepsAuto) {
    // A file written before the field existed: language stays Auto.
    std::string path = tmpPath("_settings_lang_missing.json");
    writeFile(path, R"({"version": 1, "appearance": {"themeMode": "dark"}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.appearance.language, Language::Auto);

    std::remove(path.c_str());
}

TEST(SettingsLoad, LanguageWrongTypeIsTolerated) {
    std::string path = tmpPath("_settings_lang_wrongtype.json");
    writeFile(path, R"({"version": 1, "appearance": {"language": 42}})");

    AppSettings s;
    std::string err;
    EXPECT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_EQ(s.appearance.language, Language::Auto);

    std::remove(path.c_str());
}

// Logging: what to record (Preferences -> Logging)
TEST(SettingsDefaults, AllRecordCategoriesAreOn) {
    auto s = AppSettings::defaults();

    EXPECT_TRUE(s.logging.recordApp);
    EXPECT_TRUE(s.logging.recordDdeConnection);
    EXPECT_TRUE(s.logging.recordDdeTraffic);
    EXPECT_TRUE(s.logging.recordGui);
    EXPECT_TRUE(s.logging.recordServices);
    EXPECT_TRUE(s.logging.recordSettingsUpdates);
}

TEST(SettingsLoadSave, RecordFlagsRoundtrip) {
    std::string path = tmpPath("_settings_record_flags.json");

    AppSettings s;
    s.logging.recordDdeTraffic = false;
    s.logging.recordGui = false;
    ASSERT_TRUE(s.saveToFile(path));

    AppSettings loaded;
    std::string err;
    EXPECT_EQ(loaded.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_TRUE(loaded.logging.recordApp);
    EXPECT_TRUE(loaded.logging.recordDdeConnection);
    EXPECT_FALSE(loaded.logging.recordDdeTraffic);
    EXPECT_FALSE(loaded.logging.recordGui);
    EXPECT_TRUE(loaded.logging.recordServices);
    EXPECT_TRUE(loaded.logging.recordSettingsUpdates);

    std::remove(path.c_str());
}

TEST(SettingsLoad, MissingRecordFlagsKeepDefaults) {
    std::string path = tmpPath("_settings_record_flags_missing.json");
    // A file written before the flags existed: everything stays recorded.
    writeFile(path, R"({"version": 1, "logging": {"enableFileLogging": true}})");

    AppSettings s;
    std::string err;
    ASSERT_EQ(s.loadFromFileWithReason(path, err), AppSettings::LoadResult::Success);
    EXPECT_TRUE(s.logging.recordApp);
    EXPECT_TRUE(s.logging.recordDdeConnection);
    EXPECT_TRUE(s.logging.recordDdeTraffic);
    EXPECT_TRUE(s.logging.recordGui);
    EXPECT_TRUE(s.logging.recordServices);
    EXPECT_TRUE(s.logging.recordSettingsUpdates);
    EXPECT_TRUE(s.logging.enableFileLogging);

    std::remove(path.c_str());
}

} // namespace
} // namespace app
