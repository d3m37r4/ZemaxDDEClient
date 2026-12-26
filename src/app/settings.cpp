#include "app/settings.h"

#include <fstream>

#include <nlohmann/json.hpp>

namespace app {

    namespace {
        template <typename T>
        T clampValue(T value, T min, T max, T fallback) {
            if (value < min || value > max) return fallback;
            return value;
        }
    }

    std::string_view themeModeToString(ThemeMode mode) noexcept {
        switch (mode) {
            case ThemeMode::Light:  return "light";
            case ThemeMode::Dark:   return "dark";
            case ThemeMode::System: return "system";
        }
        return "system";
    }

    ThemeMode themeModeFromString(std::string_view str) noexcept {
        if (str == "light") return ThemeMode::Light;
        if (str == "dark")  return ThemeMode::Dark;
        return ThemeMode::System;
    }

    std::string_view languageToString(Language language) noexcept {
        switch (language) {
            case Language::Auto:    return "auto";
            case Language::English: return "en";
            case Language::Russian: return "ru";
        }
        return "auto";
    }

    Language languageFromString(std::string_view str) noexcept {
        if (str == "en") return Language::English;
        if (str == "ru") return Language::Russian;
        return Language::Auto;
    }

    Language resolveLanguage(Language mode, std::string_view systemLocale) noexcept {
        if (mode != Language::Auto) return mode;
        // BCP-47 puts the lowercase language subtag first ("ru-RU").
        if (systemLocale == "ru" || systemLocale.starts_with("ru-")) return Language::Russian;
        return Language::English;
    }

    std::string_view updateChannelToString(UpdateChannel channel) noexcept {
        switch (channel) {
            case UpdateChannel::Stable: return "stable";
            case UpdateChannel::Beta:   return "beta";
        }
        return "stable";
    }

    UpdateChannel updateChannelFromString(std::string_view str) noexcept {
        if (str == "beta") return UpdateChannel::Beta;
        return UpdateChannel::Stable;
    }

    AppSettings AppSettings::defaults() {
        AppSettings s;
        s.reset();
        return s;
    }

    void AppSettings::reset() {
        version = kCurrentVersion;

        general.restoreWindowLayout = true;
        general.applyDefaultLayoutOnStartup = false;
        general.showWelcomeOnStartup = true;

        appearance.themeMode = ThemeMode::System;
        appearance.language = Language::Auto;
        appearance.fontScale = kDefaultFontScale;
        appearance.fontPath.clear();

        dde.connectionTimeoutMs = 5000;
        dde.maxRetryCount = 3;
        dde.maxConnections = 2;

        dde.getNameTimeoutMs = 2000;
        dde.getFileTimeoutMs = 2000;
        dde.getSystemTimeoutMs = 2000;
        dde.getFieldTimeoutMs = 2000;
        dde.getWaveTimeoutMs = 2000;
        dde.getSurfaceDataProfileTimeoutMs = 2000;
        dde.getSagProfileTimeoutMs = 1000;
        dde.getSurfaceDataMapTimeoutMs = 2000;
        dde.getSagMapTimeoutMs = 1000;

        plot.showGridByDefault = true;
        plot.lineWeight = 1.0f;
        plot.markerSize = 5.0f;

        map.defaultColormapSurface = 0;
        map.defaultColormapDeviation = 0;
        map.highlightWorstSurface = true;
        map.highlightWorstDeviation = true;
        map.worstColorSurface[0] = 1.0f; map.worstColorSurface[1] = 0.0f; map.worstColorSurface[2] = 0.0f;
        map.worstColorDeviation[0] = 1.0f; map.worstColorDeviation[1] = 0.0f; map.worstColorDeviation[2] = 0.0f;

        updates.autoCheckOnStartup = false;
        updates.channel = UpdateChannel::Stable;

        logging.showLogsOnStartup = true;
        logging.enableFileLogging = false;
        logging.logFileSizeMB = 5;
        logging.logFolderSizeThresholdMB = 50;

        logging.recordApp = true;
        logging.recordDdeConnection = true;
        logging.recordDdeTraffic = true;
        logging.recordGui = true;
        logging.recordServices = true;
        logging.recordSettingsUpdates = true;
    }

    bool AppSettings::loadFromFile(const std::string& path) {
        std::string dummy;
        return loadFromFileWithReason(path, dummy) == LoadResult::Success;
    }

    AppSettings::LoadResult AppSettings::loadFromFileWithReason(const std::string& path, std::string& errorOut) noexcept {
        errorOut.clear();

        std::ifstream in(path);
        if (!in.is_open()) return LoadResult::FileMissing;

        nlohmann::json j;
        try {
            in >> j;
        } catch (const nlohmann::json::parse_error& e) {
            errorOut = e.what();
            return LoadResult::ParseError;
        }
        if (!j.is_object()) {
            errorOut = "root JSON value is not an object";
            return LoadResult::NotAnObject;
        }

        // Unknown version → fall back to defaults (forward-incompatible).
        if (j.contains("version") && j["version"].is_number_integer()) {
            int v = j["version"].get<int>();
            if (v != kCurrentVersion) {
                errorOut = std::format("file version {} != supported version {}", v, kCurrentVersion);
                reset();
                return LoadResult::UnknownVersion;
            }
        }

        // The remainder of the JSON processing may throw type_error / out_of_range for
        // malformed but well-formed-JSON files (e.g. a string where a number is expected,
        // an array element of the wrong type). loadFromFileWithReason is noexcept, so an
        // uncaught exception here would call std::terminate. Guard against it so a corrupt
        // configuration degrades to defaults instead of crashing the process.
        try {
        // General
        if (j.contains("general") && j["general"].is_object()) {
            const auto& g = j["general"];
            if (g.contains("restoreWindowLayout") && g["restoreWindowLayout"].is_boolean())
                general.restoreWindowLayout = g["restoreWindowLayout"].get<bool>();
            if (g.contains("applyDefaultLayoutOnStartup") && g["applyDefaultLayoutOnStartup"].is_boolean())
                general.applyDefaultLayoutOnStartup = g["applyDefaultLayoutOnStartup"].get<bool>();
            if (g.contains("showWelcomeOnStartup") && g["showWelcomeOnStartup"].is_boolean())
                general.showWelcomeOnStartup = g["showWelcomeOnStartup"].get<bool>();
        }

        // Appearance
        if (j.contains("appearance") && j["appearance"].is_object()) {
            const auto& a = j["appearance"];
            if (a.contains("themeMode") && a["themeMode"].is_string())
                appearance.themeMode = themeModeFromString(a["themeMode"].get<std::string_view>());
            if (a.contains("language") && a["language"].is_string())
                appearance.language = languageFromString(a["language"].get<std::string_view>());
            if (a.contains("fontScale") && a["fontScale"].is_number())
                appearance.fontScale = clampValue(
                    a["fontScale"].get<float>(), kMinFontScale, kMaxFontScale, kDefaultFontScale);
            if (a.contains("fontPath") && a["fontPath"].is_string())
                appearance.fontPath = a["fontPath"].get<std::string>();
        }

        // DDE
        if (j.contains("dde") && j["dde"].is_object()) {
            const auto& d = j["dde"];
            if (d.contains("connectionTimeoutMs") && d["connectionTimeoutMs"].is_number_integer()) {
                dde.connectionTimeoutMs = clampValue(
                    d["connectionTimeoutMs"].get<int>(), kMinTimeoutMs, kMaxTimeoutMs, 5000);
            }
            if (d.contains("maxRetryCount") && d["maxRetryCount"].is_number_integer()) {
                dde.maxRetryCount = clampValue(
                    d["maxRetryCount"].get<int>(), kMinRetries, kMaxRetries, 3);
            }
            if (d.contains("maxConnections") && d["maxConnections"].is_number_integer()) {
                dde.maxConnections = clampValue(
                    d["maxConnections"].get<int>(), kMinConnections, kMaxConnections, 2);
            }
            if (d.contains("getNameTimeoutMs") && d["getNameTimeoutMs"].is_number_integer()) {
                dde.getNameTimeoutMs = clampValue(
                    d["getNameTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
            }
            if (d.contains("getFileTimeoutMs") && d["getFileTimeoutMs"].is_number_integer()) {
                dde.getFileTimeoutMs = clampValue(
                    d["getFileTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
            }
            if (d.contains("getSystemTimeoutMs") && d["getSystemTimeoutMs"].is_number_integer()) {
                dde.getSystemTimeoutMs = clampValue(
                    d["getSystemTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
            }
            if (d.contains("getFieldTimeoutMs") && d["getFieldTimeoutMs"].is_number_integer()) {
                dde.getFieldTimeoutMs = clampValue(
                    d["getFieldTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
            }
            if (d.contains("getWaveTimeoutMs") && d["getWaveTimeoutMs"].is_number_integer()) {
                dde.getWaveTimeoutMs = clampValue(
                    d["getWaveTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
            }
            // Per-window GetSurfaceData/GetSag with backward compat.
            // Legacy: single getSurfaceDataTimeoutMs / getSagTimeoutMs shared by all windows.
            auto loadPerWindow = [&](const char* newKey, int& target, int fallback) {
                if (d.contains(newKey) && d[newKey].is_number_integer()) {
                    target = clampValue(d[newKey].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, fallback);
                }
            };
            loadPerWindow("getSurfaceDataProfileTimeoutMs", dde.getSurfaceDataProfileTimeoutMs, 2000);
            loadPerWindow("getSagProfileTimeoutMs",        dde.getSagProfileTimeoutMs,        1000);
            loadPerWindow("getSurfaceDataMapTimeoutMs",     dde.getSurfaceDataMapTimeoutMs,     2000);
            loadPerWindow("getSagMapTimeoutMs",             dde.getSagMapTimeoutMs,             1000);
            loadPerWindow("getRefreshTimeoutMs",            dde.getRefreshTimeoutMs,            2000);

            // Backward compat: if legacy fields exist but new ones don't, use legacy values.
            if (d.contains("getSurfaceDataTimeoutMs") && d["getSurfaceDataTimeoutMs"].is_number_integer()) {
                int legacy = clampValue(d["getSurfaceDataTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 2000);
                if (!d.contains("getSurfaceDataProfileTimeoutMs"))
                    dde.getSurfaceDataProfileTimeoutMs = legacy;
                if (!d.contains("getSurfaceDataMapTimeoutMs"))
                    dde.getSurfaceDataMapTimeoutMs = legacy;
            }
            if (d.contains("getSagTimeoutMs") && d["getSagTimeoutMs"].is_number_integer()) {
                int legacy = clampValue(d["getSagTimeoutMs"].get<int>(), kMinRequestTimeoutMs, kMaxRequestTimeoutMs, 1000);
                if (!d.contains("getSagProfileTimeoutMs"))
                    dde.getSagProfileTimeoutMs = legacy;
                if (!d.contains("getSagMapTimeoutMs"))
                    dde.getSagMapTimeoutMs = legacy;
            }
        }

        // Plot
        if (j.contains("plot") && j["plot"].is_object()) {
            const auto& p = j["plot"];
            if (p.contains("showGridByDefault") && p["showGridByDefault"].is_boolean())
                plot.showGridByDefault = p["showGridByDefault"].get<bool>();
            if (p.contains("lineWeight") && p["lineWeight"].is_number()) {
                plot.lineWeight = clampValue(
                    p["lineWeight"].get<float>(), kMinLineWeight, kMaxLineWeight, 1.0f);
            }
            if (p.contains("markerSize") && p["markerSize"].is_number()) {
                plot.markerSize = clampValue(
                    p["markerSize"].get<float>(), kMinMarkerSize, kMaxMarkerSize, 5.0f);
            }
        }

        // Map
        if (j.contains("map") && j["map"].is_object()) {
            const auto& m = j["map"];
            constexpr int kMinCmap = 0;
            constexpr int kMaxCmap = 3;
            if (m.contains("defaultColormapSurface") && m["defaultColormapSurface"].is_number_integer()) {
                map.defaultColormapSurface = clampValue(
                    m["defaultColormapSurface"].get<int>(), kMinCmap, kMaxCmap, 0);
            }
            if (m.contains("defaultColormapDeviation") && m["defaultColormapDeviation"].is_number_integer()) {
                map.defaultColormapDeviation = clampValue(
                    m["defaultColormapDeviation"].get<int>(), kMinCmap, kMaxCmap, 0);
            }
            if (m.contains("highlightWorstSurface") && m["highlightWorstSurface"].is_boolean()) {
                map.highlightWorstSurface = m["highlightWorstSurface"].get<bool>();
            }
            if (m.contains("highlightWorstDeviation") && m["highlightWorstDeviation"].is_boolean()) {
                map.highlightWorstDeviation = m["highlightWorstDeviation"].get<bool>();
            }
            auto loadColor = [&](const char* key, float out[3]) {
                if (m.contains(key) && m[key].is_array() && m[key].size() == 3) {
                    for (int i = 0; i < 3; ++i) {
                        if (!m[key][i].is_number()) continue;
                        out[i] = clampValue(m[key][i].get<float>(), 0.0f, 1.0f, (i == 0) ? 1.0f : 0.0f);
                    }
                }
            };
            loadColor("worstColorSurface", map.worstColorSurface);
            loadColor("worstColorDeviation", map.worstColorDeviation);
        }

        // Updates
        if (j.contains("updates") && j["updates"].is_object()) {
            const auto& u = j["updates"];
            if (u.contains("autoCheckOnStartup") && u["autoCheckOnStartup"].is_boolean())
                updates.autoCheckOnStartup = u["autoCheckOnStartup"].get<bool>();
            if (u.contains("channel") && u["channel"].is_string())
                updates.channel = updateChannelFromString(u["channel"].get<std::string_view>());
        }

        // Logging
        if (j.contains("logging") && j["logging"].is_object()) {
            const auto& l = j["logging"];
            if (l.contains("showLogsOnStartup") && l["showLogsOnStartup"].is_boolean())
                logging.showLogsOnStartup = l["showLogsOnStartup"].get<bool>();
            if (l.contains("enableFileLogging") && l["enableFileLogging"].is_boolean())
                logging.enableFileLogging = l["enableFileLogging"].get<bool>();
            if (l.contains("logFileSizeMB") && l["logFileSizeMB"].is_number_integer())
                logging.logFileSizeMB = clampValue(l["logFileSizeMB"].get<int>(), kMinFileSizeMB, kMaxFileSizeMB, 5);
            if (l.contains("logFolderSizeThresholdMB") && l["logFolderSizeThresholdMB"].is_number_integer())
                logging.logFolderSizeThresholdMB = clampValue(l["logFolderSizeThresholdMB"].get<int>(), kMinFolderThresholdMB, kMaxFolderThresholdMB, 50);
            // Additive fields: a file written before they existed keeps the
            // defaults (everything recorded), so no version bump is needed.
            if (l.contains("recordApp") && l["recordApp"].is_boolean())
                logging.recordApp = l["recordApp"].get<bool>();
            if (l.contains("recordDdeConnection") && l["recordDdeConnection"].is_boolean())
                logging.recordDdeConnection = l["recordDdeConnection"].get<bool>();
            if (l.contains("recordDdeTraffic") && l["recordDdeTraffic"].is_boolean())
                logging.recordDdeTraffic = l["recordDdeTraffic"].get<bool>();
            if (l.contains("recordGui") && l["recordGui"].is_boolean())
                logging.recordGui = l["recordGui"].get<bool>();
            if (l.contains("recordServices") && l["recordServices"].is_boolean())
                logging.recordServices = l["recordServices"].get<bool>();
            if (l.contains("recordSettingsUpdates") && l["recordSettingsUpdates"].is_boolean())
                logging.recordSettingsUpdates = l["recordSettingsUpdates"].get<bool>();
        }

        return LoadResult::Success;
        } catch (const std::exception& e) {
            errorOut = e.what();
            return LoadResult::ParseError;
        }
    }

    bool AppSettings::saveToFile(const std::string& path) const {
        nlohmann::json j;
        j["version"] = version;

        j["general"]["restoreWindowLayout"]   = general.restoreWindowLayout;
        j["general"]["applyDefaultLayoutOnStartup"] = general.applyDefaultLayoutOnStartup;
        j["general"]["showWelcomeOnStartup"]  = general.showWelcomeOnStartup;

        j["appearance"]["themeMode"]      = std::string{themeModeToString(appearance.themeMode)};
        j["appearance"]["language"]       = std::string{languageToString(appearance.language)};
        j["appearance"]["fontScale"]      = appearance.fontScale;
        j["appearance"]["fontPath"]       = appearance.fontPath;

        j["dde"]["connectionTimeoutMs"] = dde.connectionTimeoutMs;
        j["dde"]["maxRetryCount"]       = dde.maxRetryCount;
        j["dde"]["maxConnections"]      = dde.maxConnections;

        j["dde"]["getNameTimeoutMs"]              = dde.getNameTimeoutMs;
        j["dde"]["getFileTimeoutMs"]              = dde.getFileTimeoutMs;
        j["dde"]["getSystemTimeoutMs"]            = dde.getSystemTimeoutMs;
        j["dde"]["getFieldTimeoutMs"]             = dde.getFieldTimeoutMs;
        j["dde"]["getWaveTimeoutMs"]              = dde.getWaveTimeoutMs;
        j["dde"]["getSurfaceDataProfileTimeoutMs"] = dde.getSurfaceDataProfileTimeoutMs;
        j["dde"]["getSagProfileTimeoutMs"]         = dde.getSagProfileTimeoutMs;
        j["dde"]["getSurfaceDataMapTimeoutMs"]     = dde.getSurfaceDataMapTimeoutMs;
        j["dde"]["getSagMapTimeoutMs"]             = dde.getSagMapTimeoutMs;
        j["dde"]["getRefreshTimeoutMs"]            = dde.getRefreshTimeoutMs;

        j["plot"]["showGridByDefault"] = plot.showGridByDefault;
        j["plot"]["lineWeight"]        = plot.lineWeight;
        j["plot"]["markerSize"]        = plot.markerSize;

        j["map"]["defaultColormapSurface"]   = map.defaultColormapSurface;
        j["map"]["defaultColormapDeviation"] = map.defaultColormapDeviation;
        j["map"]["highlightWorstSurface"]    = map.highlightWorstSurface;
        j["map"]["highlightWorstDeviation"]  = map.highlightWorstDeviation;
        j["map"]["worstColorSurface"]        = {map.worstColorSurface[0], map.worstColorSurface[1], map.worstColorSurface[2]};
        j["map"]["worstColorDeviation"]      = {map.worstColorDeviation[0], map.worstColorDeviation[1], map.worstColorDeviation[2]};

        j["updates"]["autoCheckOnStartup"] = updates.autoCheckOnStartup;
        j["updates"]["channel"]            = std::string{updateChannelToString(updates.channel)};

        j["logging"]["showLogsOnStartup"] = logging.showLogsOnStartup;
        j["logging"]["enableFileLogging"] = logging.enableFileLogging;
        j["logging"]["logFileSizeMB"] = logging.logFileSizeMB;
        j["logging"]["logFolderSizeThresholdMB"] = logging.logFolderSizeThresholdMB;

        j["logging"]["recordApp"]             = logging.recordApp;
        j["logging"]["recordDdeConnection"]   = logging.recordDdeConnection;
        j["logging"]["recordDdeTraffic"]      = logging.recordDdeTraffic;
        j["logging"]["recordGui"]             = logging.recordGui;
        j["logging"]["recordServices"]        = logging.recordServices;
        j["logging"]["recordSettingsUpdates"] = logging.recordSettingsUpdates;

        std::ofstream out(path, std::ios::trunc);
        if (!out.is_open()) return false;
        out << j.dump(2);
        return out.good();
    }

} // namespace app
