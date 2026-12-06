#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/settings.h"
#include "gui/font_catalog.h"
#include "gui/popups/clean_logs_confirm_dialog.h"
#include "gui/popups/reset_confirm_dialog.h"

class Logger;
class ThemeManager;

namespace gui {

    class SettingsManager;

    /// Resizable modal dialog with 7 sections (General, Appearance, DDE, DDE Performance, Plot, Updates, Files)
    /// plus Save/Cancel/Reset actions. Uses a "working copy" of AppSettings for live preview:
    /// per-section apply methods on SettingsManager are called as soon as the user mutates
    /// a value, and the cancel button restores the last-saved snapshot.
    class PreferencesDialog {
        public:
            explicit PreferencesDialog(SettingsManager& settings) noexcept;

            void open() noexcept;
            void close() noexcept;
            [[nodiscard]] bool isOpen() const noexcept { return m_open; }

            /// Closes the innermost open layer: nested confirm dialogs first,
            /// the Preferences dialog itself otherwise. Returns true (always
            /// closes something when open) for Esc dispatch.
            bool closeTopmost();

            // Must be called every frame from the main GUI loop while the dialog is open.
            void render();

            void setActiveLogPath(const std::string& path) { m_activeLogPath = path; }
            void setLogger(Logger* logger) noexcept { m_logger = logger; }
            void setThemeManager(ThemeManager* tm) noexcept;

            /// Layout actions owned by GuiManager (it holds the window manager):
            /// save the current layout as the default and reset to factory.
            void setLayoutActions(std::function<void()> saveDefault,
                                  std::function<void()> resetToFactory);

        private:
            enum class Section : int {
                General       = 0,
                Appearance    = 1,
                DDE           = 2,
                DDEPerformance = 3,
                PlotSettings  = 4,
                Updates       = 5,
                Logging       = 6,
                Files         = 7,
                Count         = 8,
            };

            void renderSidebar();
            void renderContent();
            void renderFooter();

            void renderSectionGeneral();
            void renderSectionAppearance();
            void renderSectionDDE();
            void renderSectionDDEPerformance();
            void renderSectionPlotSettings();
            void renderSectionUpdates();
            void renderSectionLogging();
            void renderSectionFiles();

            void applyWorkingTheme() const;
            void applyWorkingLanguage() const;
            void applyWorkingDDE() const;
            void applyWorkingPlot() const;
            void applyWorkingMap() const;

            void onSave();
            void onCancel();
            void onReset();
            void onCleanLogs();

            /// Restores the last-saved snapshot into the working copy and pushes
            /// it to the runtime (undoes live preview). Does not close or save.
            void revertWorkingCopy();

            SettingsManager& m_settings;
            std::unique_ptr<ResetConfirmDialog> m_resetConfirmDialog;
            std::unique_ptr<CleanLogsConfirmDialog> m_cleanLogsConfirmDialog;
            app::AppSettings m_working;
            app::AppSettings m_loaded;
            Section m_section = Section::General;
            float m_sidebarWidth = 0.0f;
            /// Width the labels measure at: recomputed when it changes (font
            /// scale or language), while a user-dragged m_sidebarWidth is kept
            /// until then.
            float m_contentWidth = 0.0f;
            bool m_open = false;
            // Last-frame visibility (X-click detection) and "closed by an
            // explicit action" (Save/Cancel) for the revert-on-X/Esc contract.
            bool m_wasOpen = false;
            bool m_closedByAction = false;
            std::string m_activeLogPath;
            /// System fonts, read once when the dialog opens (the folder scan is
            /// not free and the list does not change during a session).
            std::vector<gui::fonts::FontEntry> m_systemFonts;
            Logger* m_logger = nullptr;
            ThemeManager* m_themeManager = nullptr;
            std::function<void()> m_onSaveLayout;
            std::function<void()> m_onResetLayout;
            bool m_confirmResetLayout = false;
    };

} // namespace gui
