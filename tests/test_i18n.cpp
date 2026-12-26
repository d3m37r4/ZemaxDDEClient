#include <gtest/gtest.h>

#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "i18n/translator.h"
#include "gui/shortcuts.h"
// For the popup-name constants: the catalog must key off the very string
// the code passes to tr(), not a copy that can drift (the EN dash did).
#include "gui/constants.h"

using i18n::Translator;
using i18n::formatFields;

// --- formatFields -----------------------------------------------------------

TEST(FormatFields, EmptyStringHasNoFields) {
    const auto fields = formatFields("");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, PlainTextHasNoFields) {
    const auto fields = formatFields("Preferences");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, ExtractsBodiesInOrder) {
    const auto fields = formatFields("Released: {} of {} files");
    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 2u);
    EXPECT_EQ((*fields)[0], "");
    EXPECT_EQ((*fields)[1], "");
}

TEST(FormatFields, ExtractsFormatSpecs) {
    // Field content per std::format grammar: [arg-id] ':' format-spec.
    const auto fields = formatFields("{:.2f} mm");
    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 1u);
    EXPECT_EQ((*fields)[0], ":.2f");
}

TEST(FormatFields, EscapedBracesAreNotFields) {
    const auto fields = formatFields("use {{ }} for literals");
    ASSERT_TRUE(fields.has_value());
    EXPECT_TRUE(fields->empty());
}

TEST(FormatFields, UnbalancedBraceIsRejected) {
    EXPECT_FALSE(formatFields("broken { key").has_value());
    EXPECT_FALSE(formatFields("stray } key").has_value());
}

// --- parse + lookup ---------------------------------------------------------

TEST(Translator, HitReturnsTranslation) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Preferences": "Настройки"})"));
    EXPECT_STREQ(t.tr("Preferences"), "Настройки");
}

TEST(Translator, MissReturnsKey) {
    Translator t;
    ASSERT_TRUE(t.loadUser("{}"));
    EXPECT_STREQ(t.tr("Missing"), "Missing");
}

TEST(Translator, BrokenJsonKeepsPreviousCatalog) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Preferences": "Настройки"})"));
    EXPECT_FALSE(t.loadUser("{ not json"));
    EXPECT_STREQ(t.tr("Preferences"), "Настройки");   // fallback, not crash
}

TEST(Translator, NonObjectJsonIsRejected) {
    Translator t;
    EXPECT_FALSE(t.loadUser(R"(["a", "b"])"));
    EXPECT_FALSE(t.loadUser(R"("just a string")"));
    EXPECT_FALSE(t.loadUser(""));
}

TEST(Translator, BuiltinCoversKeysUserMisses) {
    Translator t;
    ASSERT_TRUE(t.loadBuiltin(R"({"Preferences": "Preferences", "About": "About"})"));
    ASSERT_TRUE(t.loadUser(R"({"About": "О приложении"})"));
    EXPECT_STREQ(t.tr("Preferences"), "Preferences");   // builtin layer
    EXPECT_STREQ(t.tr("About"), "О приложении");        // user layer wins
}

TEST(Translator, UserFileNeverWritesBack) {
    // loadUser only reads: nothing in the API returns the catalog for saving,
    // and a reload replaces it wholesale - a user edit survives app restarts
    // because extraction never overwrites (locale_pack, T2).
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"A": "edited by user"})"));
    ASSERT_TRUE(t.loadUser(R"({"A": "second load"})"));
    EXPECT_STREQ(t.tr("A"), "second load");
}

// --- format validation ------------------------------------------------------

TEST(Translator, TranslationWithMatchingFieldsIsKept) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Released: {} files": "Выпущено: {} файлов"})"));
    EXPECT_STREQ(t.tr("Released: {} files"), "Выпущено: {} файлов");
}

TEST(Translator, TranslationLosingAFieldIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Released: {} files": "Выпущено файлов"})"));
    EXPECT_STREQ(t.tr("Released: {} files"), "Released: {} files");   // falls back
}

TEST(Translator, TranslationAddingAFieldIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Done": "Готово: {}"})"));
    EXPECT_STREQ(t.tr("Done"), "Done");
}

TEST(Translator, TranslationWithDifferentSpecIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Size: {}": "Размер: {:.2f}"})"));
    EXPECT_STREQ(t.tr("Size: {}"), "Size: {}");
}

TEST(Translator, TranslationWithUnbalancedBraceIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Done": "Готово {"})"));
    EXPECT_STREQ(t.tr("Done"), "Done");
}

TEST(Translator, NonStringValueIsDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"Count": 42, "Ok": "Хорошо"})"));
    EXPECT_STREQ(t.tr("Count"), "Count");
    EXPECT_STREQ(t.tr("Ok"), "Хорошо");
}

// --- shipped catalog --------------------------------------------------------

// ru.json is embedded into the executable (RCDATA, locale_pack) and becomes
// the user's editable copy on first run, so the source file must ship valid:
// broken JSON would extract fine and only surface as silent English fallback.
namespace {
    nlohmann::json loadShippedRuCatalog() {
        std::ifstream in{std::string{TEST_SOURCE_DIR} + "/src/locales/ru.json"};
        if (!in.is_open()) return nullptr;
        return nlohmann::json::parse(in, nullptr, false);   // discarded on error
    }
}

TEST(ShippedCatalog, RuJsonIsValidStringOrPluralMap) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object()) << "src/locales/ru.json is missing or not a JSON object";

    for (auto it = j.begin(); it != j.end(); ++it) {
        EXPECT_TRUE(it.value().is_string() || it.value().is_object())
            << "non-string/non-object value for key: " << it.key();
    }
}

TEST(ShippedCatalog, TranslationsKeepKeyPlaceholders) {
    // A translation that gains or loses a {...} field would throw inside
    // std::format at the call site; the loader drops such entries, so an
    // inconsistency here would silently disable the translation.
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    for (auto it = j.begin(); it != j.end(); ++it) {
        const auto keyFields = formatFields(it.key());
        ASSERT_TRUE(keyFields.has_value()) << "unbalanced braces in key: " << it.key();
        if (it.value().is_string()) {
            const auto valueFields = formatFields(it.value().get<std::string>());
            ASSERT_TRUE(valueFields.has_value()) << "unbalanced braces in value: " << it.key();
            EXPECT_EQ(*keyFields, *valueFields) << "placeholder mismatch for key: " << it.key();
            continue;
        }
        ASSERT_TRUE(it.value().is_object()) << "unexpected value type for key: " << it.key();
        for (auto form = it.value().begin(); form != it.value().end(); ++form) {
            ASSERT_TRUE(form.value().is_string())
                << "plural form " << form.key() << " is not a string for key: " << it.key();
            const auto formFields = formatFields(form.value().get<std::string>());
            ASSERT_TRUE(formFields.has_value())
                << "unbalanced braces in plural form " << form.key() << " for key: " << it.key();
            EXPECT_EQ(*keyFields, *formFields)
                << "placeholder mismatch in plural form " << form.key() << " for key: " << it.key();
        }
    }
}

TEST(ShippedCatalog, PluralEntriesHaveFullRussianForms) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kPluralKeys[] = {
        "Nominal profile ready: {} points",
        "Toleranced profile ready: {} points",
        "Surface map ready: {} sections",
        "Copied {} log lines",
        "Log folder cleaned: {} files deleted",
        "{} / {} entries",
        "Toleranced Surface Profile ({}°, {} pts){}",
        "Nominal Surface Profile ({}°, {} pts){}",
        "Worst Section ({}°, {} pts)",
        "The surface map is ready for analysis: {} sections, {:.1f}° apart, {} points each.",
    };
    for (const char* key : kPluralKeys) {
        ASSERT_TRUE(j.contains(key)) << "missing plural translation for key: " << key;
        const auto& entry = j.at(key);
        ASSERT_TRUE(entry.is_object()) << "plural key must hold an object: " << key;
        for (const char* form : {"one", "few", "many"}) {
            EXPECT_TRUE(entry.contains(form) && entry.at(form).is_string()
                        && !entry.at(form).get<std::string>().empty())
                << "missing plural form '" << form << "' for key: " << key;
        }
    }
}

// Every string the pilot section (PreferencesDialog::renderSectionAppearance)
// passes to tr() must be present: a renamed English source string otherwise
// drops the translation without any build-time signal.
TEST(ShippedCatalog, AppearanceSectionKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kAppearanceKeys[] = {
        "Appearance",
        "Theme, language, scale and font apply immediately.",
        "Light",
        "Dark",
        "System theme",
        "Language",
        "Auto (system)",
        "English",
        "Russian",
        "Interface scale",
        "Interface font",
        "Default",
        "Default (Segoe UI)",
        "type to filter",
    };
    for (const char* key : kAppearanceKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 1 of the UI rollout (T5): the menu bar, the DDE status bar and the
// dockable window titles all pass these strings to tr(). Same contract as
// the Appearance keys above - a renamed English source must fail here
// instead of silently dropping the Russian text.
TEST(ShippedCatalog, MenuStatusAndWindowTitleKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kWave1Keys[] = {
        // menu bar (menu_bar_controller.cpp)
        "File",
        "Open *.ZMX file in Zemax",
        "Preferences",
        "Exit",
        "Connect to Zemax...",
        "Disconnect Active Slot",
        "Select Slot {}",
        "Next Slot",
        "View",
        "Help",
        "Check for Updates",
        "Keyboard Shortcuts",
        "About",
        // DDE status bar (ui_operation_monitor.cpp)
        "Connection Lost",
        "DDE: Connected [Slot {}]",
        "DDE: Disconnected",
        " [Slot {}]",
        " | time remaining ~{}",
        "Cancel this calculation",
        // dockable window titles (dockable_windows_manager.cpp)
        "Welcome — Getting Started",
        "DDE Status",
        "Optical System Information",
        "Surface Profile Inspector",
        "Irregularity Map",
        "Logs",
    };
    for (const char* key : kWave1Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 2 (T5): the welcome card and the About dialog. "Connect to Zemax..."
// and "About" are shared with the menu bar keys above - listed again so a
// rename in either place is caught here too.
TEST(ShippedCatalog, WelcomeAndAboutKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kWave2Keys[] = {
        // welcome card (gui_manager.cpp)
        "Welcome to ZemaxDDEClient",
        "Start Zemax, then connect to the DDE server.",
        "Also in the menu: DDE > Connect to Zemax... (Ctrl+Shift+C).",
        "Connect to Zemax...",
        // About dialog (about_dialog.cpp)
        "About",
        "Version: {}",
        "Built: {} {}",
        "Advanced analysis of optical systems using parameters retrieved from Zemax via DDE (Dynamic Data Exchange)",
        "GitHub Repository:",
        "License:",
        "Author:",
        "Git commit:",
        "OK",
    };
    for (const char* key : kWave2Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 3 (T5): the shortcuts help dialog renders every registry action,
// section header and mouse hint through tr(). Iterating the registry ties
// the catalog to the table itself, so a newly added shortcut must ship a
// translation. The "DDE" section is an acronym and stays English by design.
TEST(ShippedCatalog, ShortcutRegistryKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    for (int i = 0; i < gui::shortcuts::kEntryCount; ++i) {
        const auto& entry = gui::shortcuts::kEntries[i];
        EXPECT_TRUE(j.contains(entry.action)) << "missing translation for action: " << entry.action;
    }
    for (int i = 0; i < gui::shortcuts::kHintRowCount; ++i) {
        const auto& row = gui::shortcuts::kHintRows[i];
        EXPECT_TRUE(j.contains(row.action)) << "missing translation for mouse hint: " << row.action;
        EXPECT_TRUE(j.contains(row.hint)) << "missing translation for gesture: " << row.hint;
    }
    for (const char* section : {"File", "View", "Info", "Dialogs", "Logs"}) {
        EXPECT_TRUE(j.contains(section)) << "missing translation for section: " << section;
    }
}

// Wave 4 (T6, commit 1): connect DDE, update checker and reset confirm.
// The popup titles are keys too - they double as the ImGui popup IDs.
TEST(ShippedCatalog, PopupWave1KeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kPopup1Keys[] = {
        // connect_dde.cpp - taken from the constant so a reworded title
        // fails here instead of silently falling back to English
        gui::CONNECT_DDE_POPUP_NAME,
        "Connected",
        "No Zemax windows found",
        "Start Zemax to make it available here.",
        "Connect",
        "Cancel",
        "Switched to slot {}",
        "Failed to connect to \"{}\"",
        // reset_confirm_dialog.cpp
        "Reset Preferences?",
        "This will reset all preferences to their factory defaults.",
        "Unsaved changes will be lost.",
        "Reset",
        // update_checker.cpp
        "Update available: {}",
        "Update check failed: {}",
        "You are up to date",
        "Current version: {}",
        "Checking for updates...",
        "Click the button below to check for updates.",
        "Error:",
        "New version available:",
        "Released: {}",
        "Your software is up to date!",
        "Download Update",
        "Failed to connect to GitHub API",
        "GitHub API rate limit exceeded, try again later",
        "No releases found on Beta channel",
        "No stable releases published yet",
        "Malformed GitHub response",
        "Failed to parse GitHub response",
    };
    for (const char* key : kPopup1Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 5 (T6, commit 2): connection lost, refresh failed and clean logs.
// "Connection Lost", "OK" and "Cancel" are already covered by waves 1-2.
TEST(ShippedCatalog, PopupWave2KeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kPopup2Keys[] = {
        // connection_lost_dialog.cpp (the reason line is DDE diagnostics
        // and stays English by design)
        "Connection to Zemax has been lost.",
        // gui_manager.cpp toasts
        "Connection lost: {}",
        "Zemax could not update the system",
        // refresh_failed_dialog.cpp
        "Zemax Could Not Update the System",
        "Zemax returned \"-1\" for GetRefresh \xe2\x80\x94 the lens cannot be "
        "updated, so the calculation was stopped.",
        "Check the model in Zemax: glass catalogs, solves, multi-configuration "
        "and surface parameters. Then run the calculation again.",
        // clean_logs_confirm_dialog.cpp
        "Clean Logs",
        "This will delete all log files except the currently active log.",
        "Clean",
    };
    for (const char* key : kPopup2Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 6 (T7, commit 1): the DDE status panel and the optical system info
// panel. Unit strings (mm, µm, °C, atm) come from getUnitString() and stay
// English by design - they are not keys here.
TEST(ShippedCatalog, DockPanelWave1KeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kDock1Keys[] = {
        // dde_status.cpp ("Connection Lost" and "Connected" are waves 1-2)
        "Zemax DDE Status:",
        "Disconnected",
        "Active Target:",
        "Switch target: F6 (next), Alt+1 / Alt+2 (direct)",
        "Connect to another Zemax...",
        "Disconnect from Zemax",
        "Connect to Zemax",
        // optical_system_info.cpp
        "To get data, initialize a DDE connection with Zemax server.",
        "Field data",
        "X-Field",
        "Y-Field",
        "Wave data",
        "Wavelength (μm)",
        "Weight",
        "Lens Name",
        "File Name",
        "Surfaces",
        "Units",
        "Stop Surface",
        "Global Reference Surface",
        "Fields",
        "Wavelengths",
        "Primary Wave",
        "Non-Axial",
        "Ray Aiming",
        "Adjust Index",
        "Temperature",
        "Pressure",
        "File",
        "System",
        "Fields & Waves",
        "Settings",
        "Environment",
        "{} (Type {})",
        "Axial",
        "Yes",
        "No",
        "Off",
        "Paraxial",
        "Real",
        "Unknown",
    };
    for (const char* key : kDock1Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 7 (T7, commit 2): the Surface Profile Inspector and the Surface
// Irregularity Map panels together with their shared calculation form
// (calc_form_common.h). Unit suffixes (mm, µm, °C) and the degree sign stay
// inside the keys but are never translated away.
TEST(ShippedCatalog, DockPanelWave2KeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kDock2Keys[] = {
        // calc_form_common.h - shared calculation form
        "Total number of sample points across the full surface diameter (min={}, max={}).\n"
        "Automatically rounded up to the nearest odd number to ensure a center point at r=0.\n"
        "Higher values = smoother profile, slower calculation.",
        "Orientation angle in degrees relative to the local x axis.",
        "Angular step between cross-section profiles in degrees.\n"
        "Profiles span 180° (each profile gives two opposite radial lines).\n"
        "Smaller step = more sections, smoother 3D surface, slower calculation.",
        "Frozen form: values were captured from the slot where the calculation started. "
        "Switch target (F6) to edit, or Cancel the running calculation.",
        "{} — calculation in progress on slot {}: {}%",
        "Surface number:",
        "Adjusted to 0-{}",
        "Sampling:",
        "Adjusted to {}-{} (odd)",
        "Angle step:",
        "Angle:",
        "Adjusted to {}-{}",
        "Adjusted to {} - {}",
        "Not connected",
        "Optical system:",
        "Processing...",
        "Another calculation is in progress on this slot",
        // surface_profile_inspector.cpp
        "Optical system",
        "Surface",
        "Sampling",
        "Angle",
        "Type",
        "Semi-diameter",
        "Diameter",
        "Nominal surface parameters",
        "Toleranced surface parameters",
        "Surface profile analysis results",
        "Frozen on slot {}: switch target (F6) or Cancel below.",
        "Export TXT",
        "Show profile graphic",
        "Clear data",
        "Nominal Profile",
        "Toleranced Profile",
        "Get nominal surface data",
        "Copy toleranced surface settings",
        "Get toleranced surface data",
        "Copy nominal surface settings",
        "Show comparison graphic",
        "Show deviation graphic",
        "Nominal profile ready: {} points",
        "Toleranced profile ready: {} points",
        // surface_irregularity_map.cpp (shared keys listed above)
        "Angle step",
        "Sections",
        "Show 3D surface map",
        "Surface Map",
        "Calculate Surface Map",
        "Number of sections:",
        "Estimated DDE requests:",
        "Angle step raised to {:.3f}° to stay within the request budget",
        "Analysis",
        "The surface map is ready for analysis: {} sections, {:.1f}° apart, {} points each.",
        "Find MaxPV",
        "Build the surface map first to run the analysis.",
        "Find RMS",
        "Worst-section metrics (P-V, RMS, Ra)",
        "Peak (P)",
        "Valley (V)",
        "Section RMS (relative to nominal)",
        "Section RMS (relative to mean deviation)",
        "Ra (relative to nominal)",
        "Ra (relative to mean deviation)",
        "Surface RMS (relative to nominal, area-weighted)",
        "Surface RMS (relative to mean deviation, area-weighted)",
        "Surface Sa (relative to nominal, area-weighted)",
        "Surface Sa (relative to mean deviation, area-weighted)",
        "Surface metrics (RMS, Sa)",
        "Parameter",
        "Value",
        "Copy table",
        "Copy table to clipboard",
        "Copy failed",
        "Result units",
        "Decimals",
        "Units used to display P, V, P-V, RMS and Ra values of the section; calculations stay in lens units (mm).",
        "Units used to display RMS and Sa values of the surface; calculations stay in lens units (mm).",
        "RMS is the root-mean-square of the deviations d = sag - sag_nominal.\n"
        "Relative to nominal: RMS = sqrt(Σ w·d² / Σ w) — includes the constant offset (piston).\n"
        "Relative to mean deviation: the mean deviation (Σ w·d / Σ w) is subtracted from every d: "
        "RMS = sqrt(Σ w·(d - mean)² / Σ w) — removes only piston; tilt, defocus and best-fit sphere "
        "are not removed (analog of TEZI / RMS irregularity).\n"
        "Weights: w = 1 for the section profile; w = r = sqrt(x² + y²) for the surface map, so the surface values "
        "are averaged over the aperture area (the centre has zero weight).",
        "Ra is the mean absolute deviation of the section profile (mean of |d| over the section points).\n"
        "Relative to nominal: Ra = Σ|d| / N — includes the constant offset (piston).\n"
        "Relative to mean deviation: the mean deviation (Σd / N) is subtracted: "
        "Ra = Σ|d - mean| / N — removes only piston; tilt, defocus and best-fit sphere are not removed.\n"
        "Analog of ISO 4287 Ra for a profile.",
        "Sa is the mean absolute deviation of the surface (area-weighted mean of |d|).\n"
        "Relative to nominal: Sa = Σ w·|d| / Σ w — includes the constant offset (piston).\n"
        "Relative to mean deviation: the mean deviation (Σ w·d / Σ w) is subtracted: "
        "Σ w·|d - mean| / Σ w — removes only piston; tilt, defocus and best-fit sphere are not removed.\n"
        "Weights: w = r = sqrt(x² + y²), so values are averaged over the aperture area (the centre has zero weight).\n"
        "Analog of ISO 25178 Sa for a surface.",
        "Show worst profile",
        "Show 3D deviation map",
        "Clear all",
        "Nominal surface data ready",
        "Surface map ready: {} sections",
        "Surface map calculation cancelled",
    };
    for (const char* key : kDock2Keys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Wave 7 (T7, commit 3): the detached plot windows - toolbar menus, plot
// titles and export toasts. Units (mm, px), colormap names and the X/Y/Z/Sag
// axis letters stay as-is; "Find MaxPV" keeps its English product name.
TEST(ShippedCatalog, PlotWindowsWave3KeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kPlotKeys[] = {
        // imgui_utils.h - detached plot toolbar
        "Reset Zoom",
        "Copy Data",
        "Copy Image",
        "Save Image",
        "Resolution",
        "Lock aspect",
        "Reset to plot size",
        "Save image as...",
        // surface_profile_service.cpp - Settings menu
        "X axis",
        "Y axis",
        "Z axis",
        "Sag axis",
        "Show worst",
        "Shown after \"Find MaxPV\" computes the worst section",
        "Rendering",
        "Rings and spokes of the sections",
        "One filled, triangulated surface",
        "Radial profiles, coloured by radius",
        "Colormap",
        "Solid surface",
        "Wireframe",
        "Radial profiles",
        // surface_profile_service.cpp - export toasts and plot legend
        "No cross-section data to export",
        "Cross-section export failed",
        "Cross section exported to a temporary file",
        "surface profile data (CSV)",
        "profile comparison data (CSV)",
        "deviation data (CSV)",
        "Nominal",
        "Toleranced",
        "Deviation",
        // gui_manager.cpp - detached plot window titles
        "Toleranced Surface Profile ({}°, {} pts){}",
        "Nominal Surface Profile ({}°, {} pts){}",
        "Surface Profile Comparison{}",
        "Surface Profile Irregularity (PV){}",
        "Surface Map 3D{}",
        "Surface Deviation Map 3D{}",
        "Worst Section Profile{}",
        "Worst Section Deviation{}",
        "Worst Section ({}°, {} pts)",
        " [Slot {}+{}]",
    };
    for (const char* key : kPlotKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// The Preferences dialog: found untranslated during the live check after T8.
// Every section, hint, footer button, toast and the locales row added there
// passes these to tr(). Popup titles come from the constants so a reworded
// title fails here. Deliberately not keys: DDE command names (GetName, GetSag,
// ...), colormap names (Cool, Ocean, ...), unit suffixes (ms, MB, px) and the
// interface scale presets.
TEST(ShippedCatalog, PreferencesKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kPrefsKeys[] = {
        // popup titles (gui/constants.h)
        gui::PREFERENCES_POPUP_NAME,
        gui::LAYOUT_RESET_POPUP_NAME,
        // sidebar entries and section headers
        "General",
        "Appearance",
        "DDE Connection",
        "DDE Performance",
        "Plot Settings",
        "Updates",
        "Logging",
        "Files",
        // General section
        "These options take effect on the next application start.",
        "Restore window layout on startup",
        "When enabled, windows and their minimized states from the previous "
        "session are restored on the next start; when disabled, the layout "
        "starts fresh.",
        "Show Welcome window on startup",
        "The card appears only at application start. Closing it hides it for "
        "the rest of the session; it is not listed in the View menu.",
        "Default layout",
        "Save the current window arrangement and reuse it later.",
        "Apply the saved default layout on startup",
        "When enabled, the application starts with your saved layout instead "
        "of restoring the previous session's layout.",
        "Save current layout as default",
        "Reset layout to factory...",
        "Reset restores the factory docking and panel visibility; the saved "
        "default layout is kept.",
        // layout reset confirmation (inside Preferences)
        "This resets the window layout to the factory default.",
        "Your saved default layout (if any) is kept.",
        // DDE Connection section
        "New values apply to subsequent requests only.",
        "Connection",
        "Connection timeout",
        "Max retry count",
        "Max concurrent connections",
        // DDE Performance section (panel names reused from the dock waves)
        "Per-request timeout overrides (ms).",
        "Optical System Information",
        "Surface Profile Inspector",
        "Irregularity Map",
        // Plot Settings section
        "Visual style for new plots.",
        "Show grid by default",
        "Line weight (px)",
        "Marker size (px)",
        "3D Map",
        "Default color palettes for surface irregularity maps.",
        "Deviation Map",
        "Highlight worst",
        // Updates section
        "Applied on Save. \"Check for updates now\" uses the selection above.",
        "Check for updates on startup",
        "Update channel",
        "Stable",
        "Beta",
        "Stable checks the latest full release only \xe2\x80\x94 "
        "pre-releases (b, rc) are ignored; until one is published the check "
        "reports \"No stable releases published yet\". Beta checks the "
        "newest release of any kind, including pre-releases.",
        "Check for updates now",
        // Logging section
        "Applied on Save: startup visibility, file logging, rotation and "
        "what gets recorded.",
        "Show logs window on startup",
        "Applies only when \"Restore window layout on startup\" (General) is "
        "disabled; otherwise the previous session's layout decides.",
        "Enable file logging",
        "Max log file size (MB)",
        "Log folder size warning threshold (MB)",
        "Current log folder size",
        "Clean logs",
        "What to record",
        "Applied on Save. Errors, warnings and timeouts are always recorded, "
        "whatever is ticked here.",
        "Application [APP]",
        "DDE connection & errors [DDE]",
        "DDE request/response traffic [DDE]",
        "Per-request submit, send and receive lines. A single map calculation "
        "issues thousands of requests, so this is where most of the noise "
        "comes from.",
        "Interface [GUI]",
        "Services (initial load, profile, map)",
        "Settings & updates",
        // Files section (incl. the locales row added with this wave)
        "Configuration file locations (read-only).",
        "ImGui Layout",
        "Window Layout",
        "Application Settings",
        "Log Folder",
        "Locales Folder",
        // footer
        "Save",
        "Discard all changes and restore factory defaults.",
        "Discard all changes and revert to the last saved values. Closes the "
        "dialog.",
        "Persist the current values to settings.json. Closes the dialog.",
        // toasts and the font warning
        "Settings saved",
        "Settings applied, but the file could not be written",
        "Preferences reset to defaults",
        "Log folder cleaned: {} files deleted",
        "No log files to clean",
        "Font '{}' has no Cyrillic glyphs \xe2\x80\x94 using Segoe UI",
    };
    for (const char* key : kPrefsKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// The Logs panel: found untranslated during the live check after T8. Deliberately
// not keys: the log record contents themselves ([APP]/[DDE]/[GUI] tags incl. the
// filter checkboxes, DDE traffic, Zemax data), the dd.mm.yyyy - HH:MM:SS date
// format in the input hints and the logger.addLog() messages (they are data,
// not UI).
TEST(ShippedCatalog, LogsPanelKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kLogsKeys[] = {
        // header toolbar: export, copy, search
        "Export visible log entries",
        "Export logs to a temporary text file and open it",
        "Logs exported to a temporary file",
        "Log export failed",
        "Copy visible log entries",
        "Copy all log entries to clipboard",
        "Search log entries",
        "Search log entries...",
        "Clear",
        "Clear the search query",
        "{} / {} entries",
        "Filter entries by time and level",
        // selection help marker
        "Selecting log lines:\n"
        "Click - select a line\n"
        "Ctrl+Click - add or remove a line\n"
        "Shift+Click - select a range\n"
        "Ctrl+C - copy the selection\n"
        "Right-click - copy menu\n\n"
        "Colors: green - completed actions, red - errors/timeouts.",
        // filter popup: time range, presets, categories
        "From",
        "To",
        "Quick range",
        "All",
        "5 min",
        "15 min",
        "1 h",
        "24 h",
        "Levels",
        "Services",
        "Other",
        "Apply",
        "Expected dd.mm.yyyy - HH:MM:SS",
        "Autoscroll",
        "Clear all log entries (requires confirmation)",
        // active-filter chips
        "last 5 min",
        "last 15 min",
        "last hour",
        "last 24 h",
        "custom range",
        "levels {}/5",
        // row context menu and its footer hint
        "Copy selection",
        "Copy all visible",
        "Clear selection",
        "Click selects \xc2\xb7 Ctrl/Shift+Click extends \xc2\xb7 Ctrl+C copies",
        // empty state
        "No entries match the filter",
        "Clear filter",
        // delete confirmation modal (the title comes from the constant so a
        // reworded popup name fails here too)
        gui::DELETE_LOG_ENTRIES_CONFIRM_POPUP_NAME,
        "This will clear all entries in the on-screen log.",
        "Log files on disk are not removed.",
        "Log entries cleared",
        // clipboard toasts
        "Copied {} log lines",
        "Copied: {}",
    };
    for (const char* key : kLogsKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// Status-bar progress overlay, connection/layout toasts, the export toast and
// the update worker's HTTP error: all produced outside tr() (service/worker
// threads) but rendered on the UI thread, so the catalog must carry them.
TEST(ShippedCatalog, ToastsAndProgressKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kKeys[] = {
        // status-bar progress message (reportProgress, translated at source)
        "Section {}/{}",
        "Point {}/{}",
        // connection toasts
        "Connected to Zemax",
        "Connected to \"{}\"",
        "Disconnected from Zemax",
        // layout toasts
        "Default layout saved",
        "Failed to save the default layout",
        "Layout reset to factory defaults",
        // clipboard/export toasts
        "Copied to clipboard",
        "Copy to clipboard",
        "Image saved: {}",
        "Image copied to clipboard",
        // update checker worker error (tr() at the point of display)
        "GitHub API returned HTTP {}",
        // operation cancel state, set by the DDE layer
        "Cancelling...",
    };
    for (const char* key : kKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// The Win32 open-file error box and the DDE layer's connection-lost reasons:
// the DDE layer keeps English keys (they go to the logs verbatim), and the UI
// translates them at the point of display.
TEST(ShippedCatalog, ErrorAndConnectionLostKeysArePresent) {
    const auto j = loadShippedRuCatalog();
    ASSERT_TRUE(j.is_object());

    constexpr const char* kKeys[] = {
        // MessageBoxW in app_init.cpp (UTF-8 -> wide at the call site)
        "Error",
        "Failed to open file. Is Zemax installed?",
        // handleConnectionLost() reasons in client_connection.cpp
        "DDE connect timed out (no ACK)",
        "Zemax window handle is no longer valid",
        "Zemax process ID changed (process restarted?)",
        "Zemax process has exited",
        "Server sent WM_DDE_TERMINATE",
    };
    for (const char* key : kKeys) {
        EXPECT_TRUE(j.contains(key)) << "missing translation for key: " << key;
    }
}

// --- global instance --------------------------------------------------------

TEST(TranslatorGlobal, TrShorthandUsesProcessInstance) {
    // The UI calls i18n::tr(); the instance must be a single shared object.
    EXPECT_EQ(&i18n::translator(), &i18n::translator());
    EXPECT_STREQ(i18n::tr("no-such-key-anywhere"), "no-such-key-anywhere");
}

// --- trFormat ----------------------------------------------------------------

// std::format()'s format_string constructor is consteval: a translated
// string is a runtime value and cannot go through std::format at all, so
// the lookup and the formatting are combined in trFormat() instead.
TEST(TrFormat, FormatsRuntimeString) {
    EXPECT_EQ(i18n::trFormat("{} + {} = {}", 1, 2, 3), "1 + 2 = 3");
}

TEST(TrFormat, AppliesCatalogTranslation) {
    auto& g = i18n::translator();
    // loadUser only fails on invalid JSON, in which case the catalog stays
    // untouched - so an early ASSERT here cannot pollute other tests.
    ASSERT_TRUE(g.loadUser(
        R"({"DDE: Connected [Slot {}]": "DDE: Подключено [слот {}]"})"));
    const std::string out = i18n::trFormat("DDE: Connected [Slot {}]", 1);
    g.loadUser("{}");   // restore the empty catalog for the tests that follow
    EXPECT_EQ(out, "DDE: Подключено [слот 1]");
}

// The catalog validates placeholder structure, but a spec or argument type
// the call site cannot satisfy is only detectable while formatting - and
// locale files are user-editable. trFormat must degrade to the English key
// instead of letting std::format_error escape into the UI frame.
TEST(TrFormat, BadFormatSpecFallsBackInsteadOfThrowing) {
    EXPECT_EQ(i18n::trFormat("{:z}", 42), "{:z}");
}

// --- pluralization -----------------------------------------------------------

TEST(TranslatorPlural, RussianRuleSelectsOneFewMany) {
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadUser(
        R"({"{} files": {"one": "{} файл", "few": "{} файла", "many": "{} файлов"}})"));
    const struct { long long n; const char* expected; } cases[] = {
        {0, "{} файлов"},   {1, "{} файл"},    {2, "{} файла"},
        {4, "{} файла"},    {5, "{} файлов"},  {11, "{} файлов"},
        {12, "{} файлов"},  {13, "{} файлов"}, {14, "{} файлов"},
        {21, "{} файл"},    {22, "{} файла"},  {25, "{} файлов"},
        {101, "{} файл"},   {102, "{} файла"}, {111, "{} файлов"},
        {112, "{} файлов"},
    };
    for (const auto& c : cases) {
        EXPECT_STREQ(t.plural("{} files", c.n), c.expected) << "count=" << c.n;
    }
}

TEST(TranslatorPlural, EnglishRuleSelectsOneOrOther) {
    Translator t;
    t.setLanguage("en");
    ASSERT_TRUE(t.loadUser(
        R"({"{} files": {"one": "{} file", "other": "{} files"}})"));
    EXPECT_STREQ(t.plural("{} files", 1), "{} file");
    EXPECT_STREQ(t.plural("{} files", 0), "{} files");
    EXPECT_STREQ(t.plural("{} files", 2), "{} files");
}

TEST(TranslatorPlural, LegacyPlainStringIsUsedForEveryCount) {
    // Catalogs extracted before plural support hold a plain string under the
    // plural key: keep using it for every count instead of falling back to EN.
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadUser(
        R"({"Nominal profile ready: {} points": "Номинальный профиль готов: {} точек"})"));
    for (long long n : {1, 2, 5, 21}) {
        EXPECT_STREQ(t.plural("Nominal profile ready: {} points", n),
                     "Номинальный профиль готов: {} точек") << "count=" << n;
    }
}

TEST(TranslatorPlural, UserOverridesBuiltin) {
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadBuiltin(
        R"({"{} section": {"one": "{} сечение", "few": "{} сечения", "many": "{} сечений"}})"));
    ASSERT_TRUE(t.loadUser(
        R"({"{} section": {"one": "U1 {}", "few": "U2 {}", "many": "U3 {}"}})"));
    EXPECT_STREQ(t.plural("{} section", 1), "U1 {}");
    EXPECT_STREQ(t.plural("{} section", 2), "U2 {}");
    EXPECT_STREQ(t.plural("{} section", 5), "U3 {}");
}

TEST(TranslatorPlural, BuiltinCoversMissingUserForm) {
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadBuiltin(
        R"({"{} section": {"one": "{} сечение", "few": "{} сечения", "many": "{} сечений"}})"));
    ASSERT_TRUE(t.loadUser(R"({"{} section": {"one": "U1 {}"}})"));
    EXPECT_STREQ(t.plural("{} section", 1), "U1 {}");
    // few is missing in the user entry: fall through to the built-in catalog.
    EXPECT_STREQ(t.plural("{} section", 2), "{} сечения");
}

TEST(TranslatorPlural, VariantWithWrongPlaceholdersIsDropped) {
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadUser(
        R"({"{} files": {"one": "{} файл", "few": "файла", "many": "{} файлов"}})"));
    EXPECT_STREQ(t.plural("{} files", 1), "{} файл");
    EXPECT_EQ(t.plural("{} files", 2), nullptr);   // bad 'few' variant dropped
    EXPECT_STREQ(t.plural("{} files", 5), "{} файлов");
}

TEST(TranslatorPlural, NonStringVariantsAreIgnored) {
    Translator t;
    t.setLanguage("ru");
    ASSERT_TRUE(t.loadUser(
        R"({"{} files": {"one": 42, "few": "{} файла", "many": "{} файлов"}})"));
    EXPECT_EQ(t.plural("{} files", 1), nullptr);
    EXPECT_STREQ(t.plural("{} files", 2), "{} файла");
    EXPECT_STREQ(t.plural("{} files", 5), "{} файлов");
}

TEST(TranslatorPlural, NonObjectNonStringValuesAreDropped) {
    Translator t;
    ASSERT_TRUE(t.loadUser(R"({"{} files": 42, "Ok": "Хорошо"})"));
    EXPECT_EQ(t.plural("{} files", 2), nullptr);
    EXPECT_STREQ(t.tr("Ok"), "Хорошо");
}

TEST(TrFormatPlural, EnglishFallbackSelectsSingularAndPlural) {
    auto& g = i18n::translator();
    g.setLanguage("en");
    ASSERT_TRUE(g.loadUser("{}"));
    ASSERT_TRUE(g.loadBuiltin("{}"));
    EXPECT_EQ(i18n::trFormatPlural(1, "{} point", "{} points", 1), "1 point");
    EXPECT_EQ(i18n::trFormatPlural(0, "{} point", "{} points", 0), "0 points");
    EXPECT_EQ(i18n::trFormatPlural(2, "{} point", "{} points", 2), "2 points");
}

TEST(TrFormatPlural, RussianCatalogObjectFormatsSelectedForm) {
    auto& g = i18n::translator();
    g.setLanguage("ru");
    ASSERT_TRUE(g.loadUser(
        R"({"{} files": {"one": "{} файл", "few": "{} файла", "many": "{} файлов"}})"));
    const std::string one = i18n::trFormatPlural(1, "{} file", "{} files", 1);
    const std::string few = i18n::trFormatPlural(22, "{} file", "{} files", 22);
    const std::string many = i18n::trFormatPlural(5, "{} file", "{} files", 5);
    g.loadUser("{}");
    g.setLanguage("en");
    EXPECT_EQ(one, "1 файл");
    EXPECT_EQ(few, "22 файла");
    EXPECT_EQ(many, "5 файлов");
}

TEST(TrFormatPlural, BadFormatSpecFallsBackInsteadOfThrowing) {
    EXPECT_EQ(i18n::trFormatPlural(1, "{:z} file", "{:z} files", 42), "{:z} file");
    EXPECT_EQ(i18n::trFormatPlural(2, "{:z} file", "{:z} files", 42), "{:z} files");
}
