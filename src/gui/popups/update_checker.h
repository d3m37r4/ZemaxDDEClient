#pragma once

#include <string>
#include <thread>
#include <atomic>
#include <mutex>

#include "app/settings.h"
#include "gui/theme_manager.h"

class Logger;

namespace gui {
    struct UpdateInfo {
        std::string version;
        std::string releaseDate;
        std::string downloadUrl;
        bool hasUpdate = false;
    };

    /// Immutable snapshot of the last check for rendering outside the dialog
    /// (Preferences → Updates section): the section must not read the worker
    /// state piecemeal.
    struct UpdateCheckStatus {
        bool checking = false;
        bool complete = false;
        bool hasUpdate = false;
        std::string version;
        std::string releaseDate;
        std::string error;
        std::string info;
    };

    class UpdateChecker {
        public:
            UpdateChecker();
            ~UpdateChecker();

            void open() noexcept;
            void close() noexcept;
            [[nodiscard]] bool isOpen() const noexcept { return m_open; }

            void render();
            /// @param manual true when the user asked for the check (dialog or
            /// Preferences): every outcome is toasted. A startup auto-check
            /// only raises a toast when an update exists; "up to date" and
            /// network failures would otherwise repeat on every run.
            void checkForUpdates(bool manual = true);
            std::string getCurrentVersion() const;
            /// Thread-safe snapshot of the check state for external rendering.
            [[nodiscard]] UpdateCheckStatus getStatus() const;

            void setChannel(app::UpdateChannel c) noexcept { m_channel = c; }
            void setAutoCheckOnStartup(bool b) noexcept { m_autoCheckOnStartup = b; }
            [[nodiscard]] bool isAutoCheckEnabled() const noexcept { return m_autoCheckOnStartup; }

            /// Non-owning; bound by GuiManager after graphics.initialize().
            void setThemeManager(const ThemeManager* themeManager) noexcept { m_themeManager = themeManager; }
            /// Non-owning; every completed check is mirrored to the log.
            void setLogger(Logger* logger) noexcept { m_logger = logger; }

        private:
            bool m_open = false;
            UpdateInfo m_updateInfo;
            std::string m_errorMessage;
            /// Neutral notice (channel has no releases yet): displayed instead
            /// of an error, never toasted as a failure.
            std::string m_infoMessage;

            /// Guards m_updateInfo and m_errorMessage, which are written by the network
            /// worker thread and read by the UI thread during render(). Plain std::atom
            /// covers only the flags; the payload strings need this mutex.
            mutable std::mutex m_dataMutex;

            std::atomic<bool> m_isChecking{false};
            std::atomic<bool> m_isCheckComplete{false};

            /// One-shot toast guard: the worker only flips the flags, the UI
            /// thread reports completion even when the dialog is closed.
            bool m_reportedThisCheck{false};
            /// Whether the completed check was user-initiated (UI thread only).
            bool m_lastCheckManual{true};

            std::thread m_workerThread;

            /// Read by the worker thread while running; atomic so a channel change
            /// in Preferences cannot race the request being built.
            std::atomic<app::UpdateChannel> m_channel{app::UpdateChannel::Stable};
            bool m_autoCheckOnStartup{false};
            const ThemeManager* m_themeManager = nullptr;
            Logger* m_logger = nullptr;

            bool fetchLatestVersion();
            void workerThread();
            void joinThread();
    };
}