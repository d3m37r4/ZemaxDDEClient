#include "gui/settings_manager.h"

#include <format>

#include "app/config_path.h"
#include "i18n/locale_pack.h"
#include "i18n/translator.h"
#include "lib/implot/implot.h"
#include "logger/logger.h"

#include "dde/dde_connection_manager.h"
#include "dde/utils.h"
#include "gui/graphics_backend.h"
#include "gui/popups/update_checker.h"
#include "gui/surface_irregularity_map_service.h"
#include "gui/theme_manager.h"

namespace gui {

    // The settings model cannot include the DDE manager (layering), so the two
    // bounds are kept in sync here at compile time.
    static_assert(app::kMaxConnections == DDEConnectionManager::MAX_CONNECTIONS,
                  "app::kMaxConnections must match DDEConnectionManager::MAX_CONNECTIONS");

    bool SettingsManager::detectSystemDarkMode() {
        HKEY hKey = nullptr;
        LONG regResult = RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey);
        if (regResult != ERROR_SUCCESS) return false;

        DWORD lightTheme = 1;
        DWORD dataSize = sizeof(DWORD);
        LONG queryResult = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
            (LPBYTE)&lightTheme, &dataSize);
        RegCloseKey(hKey);

        if (queryResult != ERROR_SUCCESS) return false;
        return lightTheme == 0;
    }

    void SettingsManager::bind(ThemeManager* themeManager, DDEConnectionManager* ddeConnectionManager) {
        m_themeManager = themeManager;
        m_ddeConnectionManager = ddeConnectionManager;
    }

    void SettingsManager::apply(const app::AppSettings& settings) {
        applyTheme(settings.appearance);
        applyLanguage(settings.appearance);
        applyDDE(settings.dde);
        applyPlot(settings.plot);
        applyMap(settings.map);
        applyUpdates(settings.updates);
        applyLogging(settings.logging);

        m_current = settings;
    }

    void SettingsManager::applyTheme(const app::AppearanceSettings& appearance) {
        // Font scale applies independently of the theme name so it also takes
        // effect when the resolved theme is unchanged (startup, Cancel).
        if (m_graphicsBackend) {
            m_graphicsBackend->setFontScale(appearance.fontScale);
            m_graphicsBackend->setFontPath(appearance.fontPath);
        }
        if (!m_themeManager) return;

        bool isDark = detectSystemDarkMode();
        std::string_view targetName = (appearance.themeMode == app::ThemeMode::Dark ||
            (appearance.themeMode == app::ThemeMode::System && isDark))
            ? kThemeNameDark : kThemeNameLight;

        if (m_themeManager->currentThemeName() == targetName) return;

        m_themeManager->applyByMode(appearance.themeMode, isDark);

        // Sync native Win11 title bar with the applied theme.
        if (m_graphicsBackend) {
            m_graphicsBackend->updateTitleBarDarkMode(!m_themeManager->isLight());
        }

        if (m_logger) {
            m_logger->addLog(std::format("[SETTINGS] Theme changed → {} (mode: {})",
                m_themeManager->currentThemeName(), themeModeToString(appearance.themeMode)));
        }
    }

    void SettingsManager::applyLanguage(const app::AppearanceSettings& appearance) {
        wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
        const int len = GetUserDefaultLocaleName(localeName, LOCALE_NAME_MAX_LENGTH);
        const std::string systemLocale =
            (len > 0) ? ZemaxDDE::wstring_to_utf8(localeName) : std::string{};

        const app::Language resolved = app::resolveLanguage(appearance.language, systemLocale);
        const std::string_view code = (resolved == app::Language::Russian) ? "ru" : "en";

        // loadUser/loadBuiltin keep the previous catalog when the JSON is
        // empty or broken, so switching languages must pass a valid catalog
        // explicitly: an empty one ("{}") clears the previous language.
        auto& tr = i18n::translator();
        tr.setLanguage(code);
        std::string userJson = i18n::readUserCatalog(app::getLocalesPath(), code);
        if (userJson.empty()) userJson = "{}";
        tr.loadUser(userJson);

        std::string builtinJson = i18n::readLocaleResource(code);
        if (builtinJson.empty()) builtinJson = "{}";
        tr.loadBuiltin(builtinJson);

        if (m_logger) {
            m_logger->addLog(std::format("[SETTINGS] Language changed → {} (mode: {})",
                code, app::languageToString(appearance.language)));
        }
    }

    void SettingsManager::applyDDE(const app::DDESettings& dde) {
        if (!m_ddeConnectionManager) return;
        m_ddeConnectionManager->setDefaultTimeoutMs(static_cast<DWORD>(dde.connectionTimeoutMs));
        m_ddeConnectionManager->setDefaultRetries(dde.maxRetryCount);
        m_ddeConnectionManager->setMaxConnections(dde.maxConnections);

        m_ddeConnectionManager->setGetNameTimeoutMs(static_cast<DWORD>(dde.getNameTimeoutMs));
        m_ddeConnectionManager->setGetFileTimeoutMs(static_cast<DWORD>(dde.getFileTimeoutMs));
        m_ddeConnectionManager->setGetSystemTimeoutMs(static_cast<DWORD>(dde.getSystemTimeoutMs));
        m_ddeConnectionManager->setGetFieldTimeoutMs(static_cast<DWORD>(dde.getFieldTimeoutMs));
        m_ddeConnectionManager->setGetWaveTimeoutMs(static_cast<DWORD>(dde.getWaveTimeoutMs));
        m_ddeConnectionManager->setGetSurfaceDataProfileTimeoutMs(static_cast<DWORD>(dde.getSurfaceDataProfileTimeoutMs));
        m_ddeConnectionManager->setGetSagProfileTimeoutMs(static_cast<DWORD>(dde.getSagProfileTimeoutMs));
        m_ddeConnectionManager->setGetSurfaceDataMapTimeoutMs(static_cast<DWORD>(dde.getSurfaceDataMapTimeoutMs));
        m_ddeConnectionManager->setGetSagMapTimeoutMs(static_cast<DWORD>(dde.getSagMapTimeoutMs));
        m_ddeConnectionManager->setGetRefreshTimeoutMs(static_cast<DWORD>(dde.getRefreshTimeoutMs));
    }

    void SettingsManager::applyPlot(const app::PlotSettings& plot) {
        // Cache the values: the plot services read them through
        // showGridByDefault()/plotLineWeight()/plotMarkerSize(), so storing them
        // makes the Preferences live preview take effect on the next frame.
        // (ImPlot 1.x keeps LineWeight/MarkerSize per item, hence no global style.)
        m_current.plot = plot;
    }

    void SettingsManager::applyMap(const app::MapSettings& map) {
        m_current.map = map;
        if (!m_mapService) return;
        // Push into the live window state: palettes and the worst-section
        // highlight used to be copied once at startup and required a restart.
        auto& state = m_mapService->m_windowState;
        state.selectedColormapSurface = map.defaultColormapSurface;
        state.selectedColormapDeviation = map.defaultColormapDeviation;
        state.highlightWorstSurface = map.highlightWorstSurface;
        state.highlightWorstDeviation = map.highlightWorstDeviation;
        for (int i = 0; i < 3; ++i) {
            state.worstColorSurface[i] = map.worstColorSurface[i];
            state.worstColorDeviation[i] = map.worstColorDeviation[i];
        }
    }

    void SettingsManager::applyUpdates(const app::UpdateSettings& updates) {
        if (!m_updateChecker) return;
        m_updateChecker->setChannel(updates.channel);
        m_updateChecker->setAutoCheckOnStartup(updates.autoCheckOnStartup);
    }

    void SettingsManager::applyLogging(const app::LoggingSettings& settings) {
        if (!m_logger) return;
        m_logger->setEnabled(settings.enableFileLogging);
        m_logger->setMaxFileSize(static_cast<size_t>(settings.logFileSizeMB) * 1024 * 1024);

        // The parameter must not be called "logging": it would hide the
        // logging:: namespace that carries the record-category bits.
        std::uint8_t mask = 0;
        if (settings.recordApp)             mask |= logging::RECORD_APP;
        if (settings.recordDdeConnection)   mask |= logging::RECORD_DDE_CONNECTION;
        if (settings.recordDdeTraffic)      mask |= logging::RECORD_DDE_TRAFFIC;
        if (settings.recordGui)             mask |= logging::RECORD_GUI;
        if (settings.recordServices)        mask |= logging::RECORD_SERVICES;
        if (settings.recordSettingsUpdates) mask |= logging::RECORD_SETTINGS_UPDATES;
        m_logger->setRecordFilters(mask);
    }

    bool SettingsManager::loadFromFile() {
        const char* path = app::getSettingsJsonPath();
        if (!path || !*path) return false;

        app::AppSettings loaded;
        std::string err;
        auto result = loaded.loadFromFileWithReason(path, err);
        if (result != app::AppSettings::LoadResult::Success) {
            if (m_logger && result != app::AppSettings::LoadResult::FileMissing) {
                std::string_view kind = "unknown";
                switch (result) {
                    case app::AppSettings::LoadResult::ParseError:     kind = "JSON parse error"; break;
                    case app::AppSettings::LoadResult::NotAnObject:    kind = "not a JSON object"; break;
                    case app::AppSettings::LoadResult::UnknownVersion: kind = "unknown version"; break;
                    default: break;
                }
                m_logger->addLog(std::format("[SETTINGS] Failed to load {} ({}): {}",
                                             path, kind, err));
            }
            m_current = loaded;
            apply(m_current);
            return false;
        }

        m_current = loaded;
        apply(m_current);
        return true;
    }

    bool SettingsManager::loadFromDisk() {
        const char* path = app::getSettingsJsonPath();
        if (!path || !*path) return false;

        app::AppSettings loaded;
        std::string err;
        auto result = loaded.loadFromFileWithReason(path, err);
        m_current = loaded;
        return result == app::AppSettings::LoadResult::Success;
    }

    void SettingsManager::checkAndApplySystemTheme() {
        if (m_current.appearance.themeMode != app::ThemeMode::System) return;
        if (!m_themeManager) return;

        bool isDark = detectSystemDarkMode();

        if (!m_systemThemeCached) {
            m_lastSystemDarkMode = isDark;
            m_systemThemeCached = true;
            return;
        }

        if (isDark == m_lastSystemDarkMode) return;

        m_lastSystemDarkMode = isDark;

        m_themeManager->applyByMode(app::ThemeMode::System, isDark);
        if (m_graphicsBackend) {
            m_graphicsBackend->updateTitleBarDarkMode(!m_themeManager->isLight());
        }

        if (m_logger) {
            m_logger->addLog(std::format("[SETTINGS] System theme changed → {} (applied: {})",
                isDark ? "Dark" : "Light", m_themeManager->currentThemeName()));
        }
    }

    bool SettingsManager::saveToFile() const {
        const char* path = app::getSettingsJsonPath();
        if (!path || !*path) return false;
        return m_current.saveToFile(path);
    }

} // namespace gui
