#include "gui/popups/preferences_dialog.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <format>

#include "app/config_path.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/popups/reset_confirm_dialog.h"
#include "gui/popups/update_checker.h"
#include "gui/settings_manager.h"
#include "gui/theme_manager.h"
#include "gui/notifications.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"
#include "logger/logger.h"

using i18n::tr;

namespace gui {

    namespace {
        std::string toLowerCopy(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        /// Combo with a search box: the system font list runs into hundreds of
        /// entries, and typing part of the name beats scrolling. Returns true
        /// when the choice changed. Enter in the search box takes the first
        /// match, Esc closes the popup unchanged.
        bool searchableFontCombo(const char* id,
                                 const std::vector<fonts::FontEntry>& fonts,
                                 std::string& path) {
            const auto current = std::find_if(fonts.begin(), fonts.end(),
                [&path](const fonts::FontEntry& font) { return font.path == path; });
            const std::string preview = current != fonts.end()
                ? current->name
                : (path.empty() ? std::string{tr("Default (Segoe UI)")} : path);

            bool changed = false;
            ImGui::SetNextWindowSizeConstraints(
                ImVec2(ImGuiUtils::DpiScale(240.0f), ImGuiUtils::DpiScale(180.0f)),
                ImVec2(ImGuiUtils::DpiScale(520.0f), ImGuiUtils::DpiScale(420.0f)));
            if (!ImGui::BeginCombo(id, preview.c_str())) {
                return false;
            }

            static char filter[64] = "";
            static bool focusFilter = false;
            if (ImGui::IsWindowAppearing()) {
                filter[0] = '\0';
                focusFilter = true;
            }
            if (focusFilter) {
                ImGui::SetKeyboardFocusHere();
                focusFilter = false;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            const std::string filterHint =
                std::string{ICON_FA_MAGNIFYING_GLASS " "} + tr("type to filter");
            ImGui::InputTextWithHint("##font_filter",
                filterHint.c_str(), filter, sizeof(filter));
            const bool submit = ImGui::IsItemFocused() &&
                                ImGui::IsKeyPressed(ImGuiKey_Enter, false);

            const std::string needle = toLowerCopy(filter);
            bool taken = false;
            for (const fonts::FontEntry& font : fonts) {
                if (!needle.empty() && toLowerCopy(font.name).find(needle) == std::string::npos) {
                    continue;
                }
                const bool selected = font.path == path;
                if (ImGui::Selectable(font.name.c_str(), selected) ||
                    (submit && !taken)) {
                    path = font.path;
                    changed = true;
                    taken = true;
                    ImGui::CloseCurrentPopup();
                    break;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
            return changed;
        }
    } // namespace

    namespace {
        /// Sidebar entries and the width measurement share one list: the old
        /// hand-written width array missed the icons and the Logging entry, so
        /// long labels could clip at larger font scales.
        constexpr const char* kSidebarLabels[] = {
            ICON_FA_SLIDERS " General",
            ICON_FA_PALETTE " Appearance",
            ICON_FA_PLUG " DDE Connection",
            ICON_FA_GAUGE_HIGH " DDE Performance",
            ICON_FA_CHART_LINE " Plot Settings",
            ICON_FA_ARROW_UP " Updates",
            ICON_FA_FILE_LINES " Logging",
            ICON_FA_FOLDER " Files",
        };
    }

    PreferencesDialog::PreferencesDialog(SettingsManager& settings) noexcept
        : m_settings(settings) {
        m_resetConfirmDialog = std::make_unique<ResetConfirmDialog>();
        m_resetConfirmDialog->setOnReset([this]() { onReset(); });

        m_cleanLogsConfirmDialog = std::make_unique<CleanLogsConfirmDialog>();
        m_cleanLogsConfirmDialog->setOnConfirm([this]() { onCleanLogs(); });
    }

    void PreferencesDialog::setThemeManager(ThemeManager* tm) noexcept {
        m_themeManager = tm;
        m_resetConfirmDialog->setThemeManager(tm);
        m_cleanLogsConfirmDialog->setThemeManager(tm);
    }

    void PreferencesDialog::open() noexcept {
        m_working = m_settings.current();
        m_loaded  = m_settings.current();
        m_section = Section::General;
        m_wasOpen = false;
        m_closedByAction = false;
        m_resetConfirmDialog->close();
        m_cleanLogsConfirmDialog->close();
        // The folder scan is not free and the list does not change while the
        // app runs, so it is read once per opening.
        if (m_systemFonts.empty()) {
            m_systemFonts = fonts::listSystemFonts();
        }
        // A saved path can point at a font the atlas refuses (no Cyrillic):
        // drop it here so the combo never shows a font that is not in use.
        if (!m_working.appearance.fontPath.empty() &&
            !fonts::hasCyrillic(m_working.appearance.fontPath)) {
            notify::warning("Font '" + m_working.appearance.fontPath +
                            "' has no Cyrillic glyphs — using Segoe UI");
            m_working.appearance.fontPath.clear();
        }
        m_open = true;
    }

    void PreferencesDialog::close() noexcept {
        m_open = false;
        m_confirmResetLayout = false;
        m_resetConfirmDialog->close();
        m_cleanLogsConfirmDialog->close();
    }

    bool PreferencesDialog::closeTopmost() {
        if (m_confirmResetLayout) {
            m_confirmResetLayout = false;
            return true;
        }
        if (m_resetConfirmDialog->isOpen()) {
            m_resetConfirmDialog->close();
            return true;
        }
        if (m_cleanLogsConfirmDialog->isOpen()) {
            m_cleanLogsConfirmDialog->close();
            return true;
        }
        close();
        return true;
    }

    void PreferencesDialog::setLayoutActions(std::function<void()> saveDefault,
                                             std::function<void()> resetToFactory) {
        m_onSaveLayout = std::move(saveDefault);
        m_onResetLayout = std::move(resetToFactory);
    }

    void PreferencesDialog::render() {
        if (m_open && !ImGui::IsPopupOpen(PREFERENCES_POPUP_NAME)) {
            ImGui::OpenPopup(PREFERENCES_POPUP_NAME);
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(PREFERENCES_POPUP_MIN_SIZE.x, PREFERENCES_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(PREFERENCES_POPUP_DEFAULT_SIZE);

        const bool wasOpen = m_wasOpen;
        if (!ImGuiUtils::BeginPopupModalEx(PREFERENCES_POPUP_NAME, &m_open, ImGuiWindowFlags_NoCollapse)) {
            // Fully closed. If it was visible and no action (Save/Cancel) did
            // it, the user hit X or Esc: revert the working copy like Cancel.
            if (wasOpen && !m_open && !m_closedByAction) {
                revertWorkingCopy();
            }
            m_wasOpen = false;
            m_closedByAction = false;
            return;
        }
        m_wasOpen = true;
        if (!m_open && !m_closedByAction) {
            // Title-bar X clicked this frame: ImGui cleared m_open behind our
            // back while the popup is still visible. Revert like Cancel.
            revertWorkingCopy();
            m_closedByAction = true;
        }

        // Recompute on font/DPI change: CalcTextSize follows the active scale,
        // while a stale cached width used to clip the labels.
        const float sidebarFontSize = ImGui::GetFontSize();
        if (m_sidebarWidth <= 0.0f || m_sidebarFontSize != sidebarFontSize) {
            float maxW = 0.0f;
            for (const char* label : kSidebarLabels) {
                maxW = std::max(maxW, ImGui::CalcTextSize(label).x);
            }
            m_sidebarWidth = maxW + ImGui::GetStyle().FramePadding.x * 2.0f
                + ImGuiUtils::DpiScale(PREFS_SIDEBAR_EXTRA_PAD);
            m_sidebarFontSize = sidebarFontSize;
        }

        const float footerH    = ImGui::GetFrameHeightWithSpacing();
        const float availH     = ImGui::GetContentRegionAvail().y - footerH;
        const float availW     = ImGui::GetContentRegionAvail().x;
        const float splitterW  = ImGuiUtils::DpiScale(PREFS_SPLITTER_WIDTH);

        ImGui::BeginChild("##prefs_sidebar",
                          ImVec2(m_sidebarWidth, availH),
                          ImGuiChildFlags_Borders);
        renderSidebar();
        ImGui::EndChild();

        ImGui::SameLine();

        ImGuiUtils::SplitterH("##prefs_splitter", m_sidebarWidth, availH,
                               splitterW, ImGuiUtils::DpiScale(PREFS_SIDEBAR_MIN_WIDTH), availW - ImGuiUtils::DpiScale(PREFS_RIGHT_MARGIN) - splitterW);

        ImGui::SameLine();

        ImGui::BeginChild("##prefs_content", ImVec2(0, availH), ImGuiChildFlags_Borders);
        renderContent();
        ImGui::EndChild();

        renderFooter();

        m_resetConfirmDialog->render();
        m_cleanLogsConfirmDialog->render();

        // Layout factory reset confirmation (nested inside Preferences).
        if (m_confirmResetLayout && !ImGui::IsPopupOpen(LAYOUT_RESET_POPUP_NAME)) {
            ImGui::OpenPopup(LAYOUT_RESET_POPUP_NAME);
        }
        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(RESET_CONFIRM_POPUP_MIN_SIZE.x,
                                                  RESET_CONFIRM_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(RESET_CONFIRM_POPUP_DEFAULT_SIZE);
        if (ImGuiUtils::BeginPopupModalEx(LAYOUT_RESET_POPUP_NAME, nullptr,
                                          ImGuiWindowFlags_NoCollapse)) {
            ImGui::BeginChild("##reset_layout_body", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()),
                              ImGuiChildFlags_Borders);
            ImGui::TextUnformatted("This resets the window layout to the factory default.");
            ImGui::TextUnformatted("Your saved default layout (if any) is kept.");
            ImGui::EndChild();

            const float cancelBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
            const float resetBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
            const float totalW = cancelBtnW + resetBtnW + ImGui::GetStyle().ItemSpacing.x;
            ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - totalW) * 0.5f);
            if (ImGui::Button(ICON_FA_XMARK " Cancel", ImVec2(cancelBtnW, 0))) {
                m_confirmResetLayout = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(ICON_FA_ROTATE_LEFT " Reset", ImVec2(resetBtnW, 0))) {
                m_confirmResetLayout = false;
                if (m_onResetLayout) {
                    m_onResetLayout();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        } else if (m_confirmResetLayout && !ImGui::IsPopupOpen(LAYOUT_RESET_POPUP_NAME)) {
            // Closed via Esc: drop the pending request so it does not reopen.
            m_confirmResetLayout = false;
        }

        ImGui::EndPopup();
    }

    void PreferencesDialog::renderSidebar() {
        static_assert(IM_ARRAYSIZE(kSidebarLabels) == static_cast<int>(Section::Count),
                      "Add a sidebar label for every section");

        for (int i = 0; i < static_cast<int>(Section::Count); ++i) {
            const bool selected = (static_cast<int>(m_section) == i);
            if (ImGui::Selectable(kSidebarLabels[i], selected)) {
                m_section = static_cast<Section>(i);
            }
        }
    }

    void PreferencesDialog::renderContent() {
        switch (m_section) {
            case Section::General:       renderSectionGeneral();       break;
            case Section::Appearance:    renderSectionAppearance();    break;
            case Section::DDE:           renderSectionDDE();           break;
            case Section::DDEPerformance: renderSectionDDEPerformance(); break;
            case Section::PlotSettings:  renderSectionPlotSettings();  break;
            case Section::Updates:       renderSectionUpdates();       break;
            case Section::Logging:       renderSectionLogging();       break;
            case Section::Files:         renderSectionFiles();         break;
            default: break;
        }
        // One bottom gap for every section: without it the last widget sits
        // directly on the footer border.
        ImGuiUtils::SpacingY(0.25f);
    }

    void PreferencesDialog::renderSectionGeneral() {
        ImGuiUtils::SectionHeader("General", "These options take effect on the next application start.");

        ImGui::Checkbox("Restore window layout on startup", &m_working.general.restoreWindowLayout);
        // The flag gates full restore of the previous session's window layout
        // (panel visibility + minimized state + floating rects); when off, only
        // the dedicated "Show logs window on startup" preference is applied.
        ImGuiUtils::HintText(
            "When enabled, windows and their minimized states from the previous session "
            "are restored on the next start; when disabled, the layout starts fresh.");

        ImGui::Checkbox("Show Welcome window on startup", &m_working.general.showWelcomeOnStartup);
        ImGuiUtils::HintText(
            "The card appears only at application start. Closing it hides it for the rest "
            "of the session; it is not listed in the View menu.");

        // Same block gap as before every other section bar.
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader("Default layout",
                                  "Save the current window arrangement and reuse it later.");
        ImGui::Checkbox("Apply the saved default layout on startup",
                        &m_working.general.applyDefaultLayoutOnStartup);
        ImGui::SameLine();
        ImGuiUtils::HelpMarker(
            "When enabled, the application starts with your saved layout instead of "
            "restoring the previous session's layout.");

        ImGui::BeginDisabled(!m_onSaveLayout);
        if (ImGui::Button(ICON_FA_FLOPPY_DISK " Save current layout as default")) {
            m_onSaveLayout();
        }
        ImGui::EndDisabled();

        ImGui::SameLine();

        ImGui::BeginDisabled(!m_onResetLayout);
        if (ImGui::Button(ICON_FA_ROTATE_LEFT " Reset layout to factory...")) {
            m_confirmResetLayout = true;
        }
        ImGui::EndDisabled();
        ImGuiUtils::HintText(
            "Reset restores the factory docking and panel visibility; the saved default "
            "layout is kept.");
    }

    void PreferencesDialog::renderSectionAppearance() {
        ImGuiUtils::SectionHeader(tr("Appearance"),
            tr("Theme, language, scale and font apply immediately. Icons stay: they come from the bundled icon font."));

        int mode = static_cast<int>(m_working.appearance.themeMode);
        // The icon stays outside the translation key: icon bytes in a JSON
        // key would break on any icon change and are unreadable in ru.json.
        const auto themeRadio = [&](const char* icon, const char* key, app::ThemeMode value) {
            const std::string label = std::string{icon} + " " + tr(key);
            if (ImGui::RadioButton(label.c_str(), &mode, static_cast<int>(value))) {
                m_working.appearance.themeMode = value;
                applyWorkingTheme();
            }
        };
        themeRadio(ICON_FA_SUN, "Light", app::ThemeMode::Light);
        ImGui::SameLine();
        themeRadio(ICON_FA_MOON, "Dark", app::ThemeMode::Dark);
        ImGui::SameLine();
        themeRadio(ICON_FA_DISPLAY, "System", app::ThemeMode::System);

        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Language"));
        // Same order as app::Language so the index maps to the enum directly.
        // Built per frame: tr() pointers die when a language switch reloads
        // the catalogs, so the labels must not outlive this frame.
        const char* languageLabels[] = {
            tr("Auto (system)"), tr("English"), tr("Russian")};
        static_assert(sizeof(languageLabels) / sizeof(languageLabels[0]) == 3);
        int language = static_cast<int>(m_working.appearance.language);
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_COMBO_WIDTH));
        if (ImGui::Combo("##language", &language, languageLabels,
                         IM_ARRAYSIZE(languageLabels))) {
            m_working.appearance.language = static_cast<app::Language>(language);
            applyWorkingLanguage();
        }

        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Interface scale"));
        // Same preset steps as Windows Settings → Display → Scale.
        static constexpr const char* kScaleLabels[] = {
            "100%", "125%", "150%", "175%", "200%", "225%", "250%", "300%"};
        static constexpr float kScaleValues[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f};
        static constexpr int kScaleCount = 8;
        int current = 0;
        float best = std::fabs(m_working.appearance.fontScale - kScaleValues[0]);
        for (int i = 1; i < kScaleCount; ++i) {
            float d = std::fabs(m_working.appearance.fontScale - kScaleValues[i]);
            if (d < best) {
                best = d;
                current = i;
            }
        }
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_COMBO_WIDTH));
        if (ImGui::Combo("##font_scale", &current, kScaleLabels, kScaleCount)) {
            m_working.appearance.fontScale = kScaleValues[current];
            applyWorkingTheme();
        }

        ImGui::Spacing();
        ImGui::TextUnformatted(tr("Interface font"));
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_COMBO_WIDTH));
        if (searchableFontCombo("##interface_font", m_systemFonts,
                                m_working.appearance.fontPath)) {
            // Reject before applying: silently falling back to Segoe UI would
            // leave the combo showing a font that is not actually used.
            if (!m_working.appearance.fontPath.empty() &&
                !fonts::hasCyrillic(m_working.appearance.fontPath)) {
                notify::warning("Font '" + m_working.appearance.fontPath +
                                "' has no Cyrillic glyphs — using Segoe UI");
                m_working.appearance.fontPath.clear();
            }
            applyWorkingTheme();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Default"))) {
            m_working.appearance.fontPath.clear();
            applyWorkingTheme();
        }
    }

    void PreferencesDialog::renderSectionDDE() {
        ImGuiUtils::SectionHeader("DDE Connection", "New values apply to subsequent requests only.");

        auto inputMs = [](const char* label, const char* id, int* value) -> bool {
            ImGui::TextUnformatted(label);
            ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
            ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_FIELD_WIDTH));
            bool changed = ImGui::InputInt(id, value, 0, 0);
            if (changed) {
                // The loader clamps stored values to the same range; keep the
                // live edit inside it so Save cannot persist an out-of-range value.
                *value = std::clamp(*value, app::kMinTimeoutMs, app::kMaxTimeoutMs);
            }
            ImGui::SameLine();
            ImGui::TextUnformatted("ms");
            return changed;
        };

        auto inputInt = [](const char* label, const char* id, int* value) -> bool {
            ImGui::TextUnformatted(label);
            ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
            ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_FIELD_WIDTH));
            return ImGui::InputInt(id, value, 0, 0);
        };

        if (ImGui::BeginChild("##dde_conn", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
            ImGui::TextUnformatted("Connection");
            ImGui::Spacing();
            bool changed = false;
            changed |= inputMs("Connection timeout", "##d timeout", &m_working.dde.connectionTimeoutMs);
            changed |= inputInt("Max retry count", "##d retry", &m_working.dde.maxRetryCount);
            changed |= inputInt("Max concurrent connections", "##d conns", &m_working.dde.maxConnections);
            if (changed) {
                m_working.dde.maxRetryCount = std::clamp(
                    m_working.dde.maxRetryCount, app::kMinRetries, app::kMaxRetries);
                m_working.dde.maxConnections = std::clamp(
                    m_working.dde.maxConnections, app::kMinConnections, app::kMaxConnections);
                applyWorkingDDE();
            }
        }
        ImGui::EndChild();
    }

    void PreferencesDialog::renderSectionDDEPerformance() {
        ImGuiUtils::SectionHeader("DDE Performance", "Per-request timeout overrides (ms).");

        auto inputMs = [](const char* label, const char* id, int* value) -> bool {
            ImGui::TextUnformatted(label);
            ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
            ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_FIELD_WIDTH));
            bool changed = ImGui::InputInt(id, value, 0, 0);
            if (changed) {
                *value = std::clamp(*value, app::kMinRequestTimeoutMs, app::kMaxRequestTimeoutMs);
            }
            ImGui::SameLine();
            ImGui::TextUnformatted("ms");
            return changed;
        };

        bool changed = false;

        if (ImGui::BeginChild("##perf_initdata", ImVec2(0, ImGui::GetFrameHeightWithSpacing() * 8), ImGuiChildFlags_Borders)) {
            ImGui::TextUnformatted("Optical System Info");
            ImGui::Spacing();
            changed |= inputMs("GetName",        "##t GetName",        &m_working.dde.getNameTimeoutMs);
            changed |= inputMs("GetFile",        "##t GetFile",        &m_working.dde.getFileTimeoutMs);
            changed |= inputMs("GetSystem",      "##t GetSystem",      &m_working.dde.getSystemTimeoutMs);
            changed |= inputMs("GetField",       "##t GetField",       &m_working.dde.getFieldTimeoutMs);
            changed |= inputMs("GetWave",        "##t GetWave",        &m_working.dde.getWaveTimeoutMs);
            changed |= inputMs("GetRefresh",     "##t GetRefresh",     &m_working.dde.getRefreshTimeoutMs);
        }
        ImGui::EndChild();

        ImGui::Spacing();

        if (ImGui::BeginChild("##perf_profile", ImVec2(0, ImGui::GetFrameHeightWithSpacing() * 4), ImGuiChildFlags_Borders)) {
            ImGui::TextUnformatted("Surface Profile Inspector");
            ImGui::Spacing();
            changed |= inputMs("GetSurfaceData", "##t P GetSurf", &m_working.dde.getSurfaceDataProfileTimeoutMs);
            changed |= inputMs("GetSag",         "##t P GetSag",  &m_working.dde.getSagProfileTimeoutMs);
        }
        ImGui::EndChild();

        ImGui::Spacing();

        if (ImGui::BeginChild("##perf_map", ImVec2(0, ImGui::GetFrameHeightWithSpacing() * 4), ImGuiChildFlags_Borders)) {
            ImGui::TextUnformatted("Irregularity Map");
            ImGui::Spacing();
            changed |= inputMs("GetSurfaceData", "##t M GetSurf", &m_working.dde.getSurfaceDataMapTimeoutMs);
            changed |= inputMs("GetSag",         "##t M GetSag",  &m_working.dde.getSagMapTimeoutMs);
        }
        ImGui::EndChild();

        if (changed) applyWorkingDDE();
    }

    void PreferencesDialog::renderSectionPlotSettings() {
        ImGuiUtils::SectionHeader("Plot Settings", "Visual style for new plots.");

        if (ImGui::Checkbox("Show grid by default", &m_working.plot.showGridByDefault)) {
            applyWorkingPlot();
        }

        if (ImGui::SliderFloat("Line weight (px)", &m_working.plot.lineWeight,
                               app::kMinLineWeight, app::kMaxLineWeight, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
            applyWorkingPlot();
        }

        if (ImGui::SliderFloat("Marker size (px)", &m_working.plot.markerSize,
                               app::kMinMarkerSize, app::kMaxMarkerSize, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
            applyWorkingPlot();
        }

        // Same block gap as before every other section bar.
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader("3D Map", "Default color palettes for surface irregularity maps.");

        constexpr const char* cmapNames[] = { "Cool", "Aqua-Purple", "Ocean", "Aurora" };

        ImGui::TextUnformatted("Irregularity Map");
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_COMBO_WIDTH));
        if (ImGui::Combo("##cmap_surface", &m_working.map.defaultColormapSurface, cmapNames, IM_ARRAYSIZE(cmapNames))) {
            applyWorkingMap();
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Highlight worst##s", &m_working.map.highlightWorstSurface)) {
            applyWorkingMap();
        }
        ImGui::SameLine();
        if (ImGui::ColorEdit3("##wcSurface", m_working.map.worstColorSurface, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
            applyWorkingMap();
        }

        ImGui::Spacing();

        ImGui::TextUnformatted("Deviation Map");
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_COMBO_WIDTH));
        if (ImGui::Combo("##cmap_deviation", &m_working.map.defaultColormapDeviation, cmapNames, IM_ARRAYSIZE(cmapNames))) {
            applyWorkingMap();
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Highlight worst##d", &m_working.map.highlightWorstDeviation)) {
            applyWorkingMap();
        }
        ImGui::SameLine();
        if (ImGui::ColorEdit3("##wcDeviation", m_working.map.worstColorDeviation, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
            applyWorkingMap();
        }
    }

    void PreferencesDialog::renderSectionUpdates() {
        ImGuiUtils::SectionHeader("Updates",
            "Applied on Save. \"Check for updates now\" uses the selection above.");

        ImGui::Checkbox("Check for updates on startup", &m_working.updates.autoCheckOnStartup);

        ImGui::Spacing();
        ImGui::TextUnformatted("Update channel");
        int channel = static_cast<int>(m_working.updates.channel);
        if (ImGui::RadioButton("Stable", &channel, static_cast<int>(app::UpdateChannel::Stable))) {
            m_working.updates.channel = app::UpdateChannel::Stable;
        }
        if (ImGui::RadioButton("Beta",   &channel, static_cast<int>(app::UpdateChannel::Beta))) {
            m_working.updates.channel = app::UpdateChannel::Beta;
        }
        ImGuiUtils::HintText(
            "Stable checks the latest full release only — pre-releases (b, rc) are "
            "ignored; until one is published the check reports \"No stable releases "
            "published yet\". Beta checks the newest release of any kind, including "
            "pre-releases.");

        ImGui::Spacing();
        if (auto* checker = m_settings.getUpdateChecker()) {
            ImGui::TextUnformatted(
                std::format("Current version: {}", checker->getCurrentVersion()).c_str());
            if (ImGui::Button(ICON_FA_ARROW_ROTATE_RIGHT " Check for updates now")) {
                // The radios above are a working copy; push them so the check
                // runs on the channel just picked (Cancel reverts this).
                m_settings.applyUpdates(m_working.updates);
                checker->checkForUpdates();
            }

            // The result stays in the section: a modal opened from here would
            // compete with Preferences for the same popup-stack level.
            const auto status = checker->getStatus();
            const auto& sem = m_themeManager->semantic();
            if (status.checking) {
                ImGui::TextUnformatted("Checking for updates...");
            } else if (status.complete) {
                if (!status.error.empty()) {
                    ImGui::TextColored(sem.danger, "Error: %s", status.error.c_str());
                } else if (!status.info.empty()) {
                    ImGui::TextColored(sem.muted, "%s", status.info.c_str());
                } else if (status.hasUpdate) {
                    ImGui::TextColored(sem.success, "New version available: %s",
                                       status.version.c_str());
                    ImGui::TextUnformatted(
                        std::format("Released: {}", status.releaseDate).c_str());
                } else {
                    ImGui::TextColored(sem.muted, "Your software is up to date!");
                }
            }
            // Nothing yet before the first check: the button above says it all.
        }
    }

    void PreferencesDialog::renderSectionLogging() {
        ImGuiUtils::SectionHeader("Logging",
            "Applied on Save: startup visibility, file logging, rotation and "
            "what gets recorded.");

        ImGui::Checkbox("Show logs window on startup", &m_working.logging.showLogsOnStartup);
        ImGuiUtils::HintText(
            "Applies only when \"Restore window layout on startup\" (General) is disabled; "
            "otherwise the previous session's layout decides.");
        ImGui::Checkbox("Enable file logging", &m_working.logging.enableFileLogging);

        ImGui::Spacing();
        ImGui::TextUnformatted("Max log file size (MB)");
        ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_FIELD_WIDTH));
        ImGui::InputInt("##logFileSizeMB", &m_working.logging.logFileSizeMB, 0, 0);
        // A zero/negative size made the logger rotate on every line; clamp to the
        // same bounds the settings loader enforces.
        m_working.logging.logFileSizeMB = std::clamp(
            m_working.logging.logFileSizeMB, app::kMinFileSizeMB, app::kMaxFileSizeMB);

        ImGui::Spacing();
        ImGui::TextUnformatted("Log folder size warning threshold (MB)");
        ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
        ImGui::SetNextItemWidth(ImGuiUtils::DpiScale(PREFS_FIELD_WIDTH));
        ImGui::InputInt("##logFolderThresholdMB", &m_working.logging.logFolderSizeThresholdMB, 0, 0);
        m_working.logging.logFolderSizeThresholdMB = std::clamp(
            m_working.logging.logFolderSizeThresholdMB,
            app::kMinFolderThresholdMB, app::kMaxFolderThresholdMB);

        ImGui::Spacing();
        ImGui::TextUnformatted("Current log folder size");
        ImGui::SameLine(ImGuiUtils::DpiScale(PREFS_LABEL_COLUMN));
        ImGui::TextUnformatted(app::getLogFolderSize().c_str());
        ImGui::SameLine();
        const auto& sem = m_themeManager->semantic();
        ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
        if (ImGui::Button(ICON_FA_BROOM " Clean logs")) {
            m_cleanLogsConfirmDialog->open();
        }
        ImGuiUtils::PopFilledButton();

        // Same block gap as before every other section bar.
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader("What to record",
            "Applied on Save. Errors, warnings and timeouts are always recorded, "
            "whatever is ticked here.");
        ImGui::Checkbox("Application [APP]", &m_working.logging.recordApp);
        ImGui::Checkbox("DDE connection & errors [DDE]", &m_working.logging.recordDdeConnection);
        ImGui::Checkbox("DDE request/response traffic [DDE]", &m_working.logging.recordDdeTraffic);
        ImGuiUtils::HintText(
            "Per-request submit, send and receive lines. A single map calculation "
            "issues thousands of requests, so this is where most of the noise comes from.");
        ImGui::Checkbox("Interface [GUI]", &m_working.logging.recordGui);
        ImGui::Checkbox("Services (initial load, profile, map)",
                        &m_working.logging.recordServices);
        ImGui::Checkbox("Settings & updates", &m_working.logging.recordSettingsUpdates);
    }

    void PreferencesDialog::renderSectionFiles() {
        ImGuiUtils::SectionHeader("Files", "Configuration file locations (read-only).");

        const auto& sem = m_themeManager->semantic();
        auto pathRow = [&sem](const char* label, const char* inputId, const char* copyId, const char* path) {
            ImGui::TextUnformatted(label);
            ImGui::SetNextItemWidth(-(ImGuiUtils::CopyButtonWidth()
                + ImGui::GetStyle().ItemSpacing.x));
            ImGui::InputText(inputId, const_cast<char*>(path),
                             static_cast<int>(std::strlen(path)), ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            ImGuiUtils::CopyButton(copyId, path);
            ImGui::Spacing();
        };

        pathRow("ImGui Layout",         "##path_imgui",    ICON_FA_COPY "##copy_imgui",    app::getImguiIniPath());
        pathRow("Window Layout",        "##path_window",   ICON_FA_COPY "##copy_window",   app::getWindowStatePath());
        pathRow("Application Settings", "##path_settings", ICON_FA_COPY "##copy_settings", app::getSettingsJsonPath());
        pathRow("Log Folder",           "##path_log",      ICON_FA_COPY "##copy_log",      app::getLogFolderPath());
    }

    void PreferencesDialog::renderFooter() {
        float resetBtnW   = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        float cancelBtnW  = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        float saveBtnW    = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);

        const auto& sem = m_themeManager->semantic();

        if (ImGui::Button(ICON_FA_ROTATE_LEFT " Reset", ImVec2(resetBtnW, 0))) {
            m_resetConfirmDialog->open();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Discard all changes and restore factory defaults.");
        }

        const float groupWidth = cancelBtnW + saveBtnW + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - groupWidth);

        if (ImGui::Button(ICON_FA_XMARK " Cancel", ImVec2(cancelBtnW, 0))) {
            onCancel();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Discard all changes and revert to the last saved values. Closes the dialog.");
        }

        ImGui::SameLine();

        {
            ImGuiUtils::PushFilledButton(sem.successButton, sem.successButtonHover, sem.successButtonActive, sem.onAccent);
            if (ImGui::Button(ICON_FA_FLOPPY_DISK " Save", ImVec2(saveBtnW, 0))) {
                onSave();
            }
            ImGuiUtils::PopFilledButton();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Persist the current values to settings.json. Closes the dialog.");
        }
    }

    void PreferencesDialog::applyWorkingTheme() const {
        m_settings.applyTheme(m_working.appearance);
    }

    void PreferencesDialog::applyWorkingLanguage() const {
        m_settings.applyLanguage(m_working.appearance);
    }

    void PreferencesDialog::applyWorkingDDE() const {
        m_settings.applyDDE(m_working.dde);
    }

    void PreferencesDialog::applyWorkingPlot() const {
        m_settings.applyPlot(m_working.plot);
    }

    void PreferencesDialog::applyWorkingMap() const {
        m_settings.applyMap(m_working.map);
    }

    void PreferencesDialog::onSave() {
        m_settings.apply(m_working);
        m_loaded = m_working;
        const bool saved = m_settings.saveToFile();
        m_closedByAction = true;
        close();
        if (saved) {
            notify::success("Settings saved");
        } else {
            notify::error("Settings applied, but the file could not be written");
        }
    }

    void PreferencesDialog::onCancel() {
        revertWorkingCopy();
        m_closedByAction = true;
        close();
    }

    void PreferencesDialog::revertWorkingCopy() {
        m_working = m_loaded;
        m_settings.apply(m_working);
    }

    void PreferencesDialog::onReset() {
        m_working = app::AppSettings::defaults();
        m_settings.apply(m_working);
        notify::info("Preferences reset to defaults");
    }

    void PreferencesDialog::onCleanLogs() {
        size_t deleted = app::cleanLogFolder(m_activeLogPath);
        if (m_logger) {
            m_logger->addLog("[APP] Cleaned log folder: " + std::to_string(deleted) + " file(s) deleted");
        }
        if (deleted > 0) {
            notify::success(std::format("Log folder cleaned: {} file(s) deleted", deleted));
        } else {
            notify::info("No log files to clean");
        }
    }

} // namespace gui
