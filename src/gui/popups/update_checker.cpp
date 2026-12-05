#include "gui/popups/update_checker.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/theme_manager.h"
#include "gui/update_version_util.h"
#include "gui/notifications.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"
#include "logger/logger.h"
#include "version.h"
#include "app/app.h"
#include <nlohmann/json.hpp>
#include <winhttp.h>
#include <windows.h>
#include <string>
#include <format>

using i18n::tr;
using i18n::trFormat;

namespace gui {
    namespace {
        constexpr DWORD kHttpTimeoutMs = 10000;
        constexpr size_t kReadBufferSize = 4096;
    }

    UpdateChecker::UpdateChecker() = default;

    UpdateChecker::~UpdateChecker() {
        joinThread();
    }

    void UpdateChecker::joinThread() {
        if (m_workerThread.joinable()) {
            m_workerThread.join();
        }
    }

    void UpdateChecker::open() noexcept {
        m_open = true;
    }

    void UpdateChecker::close() noexcept {
        m_open = false;
    }

    std::string UpdateChecker::getCurrentVersion() const {
        return APP_FULL_VERSION;
    }

    UpdateCheckStatus UpdateChecker::getStatus() const {
        UpdateCheckStatus status;
        status.checking = m_isChecking;
        status.complete = m_isCheckComplete;
        std::lock_guard<std::mutex> lock(m_dataMutex);
        status.hasUpdate = m_updateInfo.hasUpdate;
        status.version = m_updateInfo.version;
        status.releaseDate = m_updateInfo.releaseDate;
        status.error = m_errorMessage;
        status.info = m_infoMessage;
        return status;
    }

    bool UpdateChecker::fetchLatestVersion() {
        HINTERNET hSession = WinHttpOpen(L"ZemaxDDEClient/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;

        DWORD timeout = kHttpTimeoutMs;
        WinHttpSetOption(hSession, WINHTTP_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
        WinHttpSetOption(hSession, WINHTTP_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
        WinHttpSetOption(hSession, WINHTTP_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));

        HINTERNET hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            return false;
        }

        const wchar_t* path = (m_channel == app::UpdateChannel::Beta)
            ? L"/repos/d3m37r4/ZemaxDDEClient/releases"
            : L"/repos/d3m37r4/ZemaxDDEClient/releases/latest";

        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        WinHttpSendRequest(hRequest, nullptr, 0, nullptr, 0, 0, 0);
        bool success = WinHttpReceiveResponse(hRequest, nullptr);

        // GitHub answers errors (403 rate limit, 404 no release) with a JSON
        // body that parses fine but carries no tag_name; without the status a
        // failed check looked like "You are up to date".
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (success) {
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX,
                &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        }

        std::string response;
        if (success) {
            char buffer[kReadBufferSize];
            DWORD dwSize = sizeof(buffer);
            while (WinHttpReadData(hRequest, buffer, sizeof(buffer) - 1, &dwSize) && dwSize > 0) {
                buffer[dwSize] = '\0';
                response += buffer;
                dwSize = sizeof(buffer);
            }
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);

        if (!success || response.empty()) {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_errorMessage = "Failed to connect to GitHub API";
            return false;
        }

        if (statusCode == 403) {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_errorMessage = "GitHub API rate limit exceeded, try again later";
            return false;
        }
        if (statusCode == 404) {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            // /releases/latest answers 404 while every release is a prerelease:
            // the channel is empty, the check itself succeeded.
            m_infoMessage = (m_channel == app::UpdateChannel::Beta)
                ? "No releases found on Beta channel"
                : "No stable releases published yet";
            return false;
        }
        if (statusCode != 0 && statusCode != 200) {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_errorMessage = std::format("GitHub API returned HTTP {}", statusCode);
            return false;
        }

        try {
            auto json = nlohmann::json::parse(response);

            std::lock_guard<std::mutex> lock(m_dataMutex);

            if (m_channel == app::UpdateChannel::Beta) {
                // /releases is sorted newest-first; drafts are never listed for
                // anonymous callers, so the first entry is the newest release
                // of any kind (a stable release also updates a beta user).
                if (!json.is_array() || json.empty()) {
                    m_infoMessage = "No releases found on Beta channel";
                    return false;
                }
                const nlohmann::json* match = nullptr;
                for (const auto& rel : json) {
                    if (rel.is_object() && !rel.value("draft", false)) {
                        match = &rel;
                        break;
                    }
                }
                if (!match) {
                    m_infoMessage = "No releases found on Beta channel";
                    return false;
                }
                m_updateInfo.version     = match->value("tag_name", "");
                m_updateInfo.releaseDate = match->value("published_at", "");
                m_updateInfo.downloadUrl = match->value("html_url", "");
            } else {
                m_updateInfo.version     = json.value("tag_name", "");
                m_updateInfo.releaseDate = json.value("published_at", "");
                m_updateInfo.downloadUrl = json.value("html_url", "");
            }
            if (m_updateInfo.version.empty()) {
                m_errorMessage = "Malformed GitHub response";
                return false;
            }
            return true;
        } catch (...) {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_errorMessage = "Failed to parse GitHub response";
            return false;
        }
    }

    void UpdateChecker::checkForUpdates(bool manual) {
        // A check in flight owns the worker thread; joining here would freeze
        // the UI for up to the network timeout on a repeated click.
        if (m_isChecking) return;
        joinThread();

        m_lastCheckManual = manual;
        m_isChecking = true;
        m_isCheckComplete = false;
        m_reportedThisCheck = false;
        {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_errorMessage.clear();
            m_infoMessage.clear();
            m_updateInfo = {};
        }

        m_workerThread = std::thread([this]() {
            workerThread();
        });
    }

    void UpdateChecker::workerThread() {
        bool found = fetchLatestVersion();
        {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            if (found) {
                m_updateInfo.hasUpdate =
                    updates::compareVersions(getCurrentVersion(), m_updateInfo.version) < 0;
            } else {
                m_updateInfo.hasUpdate = false;
            }
        }

        m_isCheckComplete = true;
        m_isChecking = false;
    }

    void UpdateChecker::render() {
        // Completion toast fires even while the dialog is closed: a startup
        // auto-check used to stay silent until the dialog was opened once.
        if (m_isCheckComplete && !m_reportedThisCheck) {
            m_reportedThisCheck = true;
            UpdateInfo info;
            std::string err;
            std::string note;
            {
                std::lock_guard<std::mutex> lock(m_dataMutex);
                info = m_updateInfo;
                err = m_errorMessage;
                note = m_infoMessage;
            }
            // The auto-check reports only actionable news: "up to date" and
            // transient network errors would repeat on every launch.
            if (info.hasUpdate) {
                notify::info(trFormat("Update available: {}", info.version));
            } else if (m_lastCheckManual) {
                if (!err.empty()) {
                    // err comes from the worker thread in English; translate
                    // here, on the UI thread, at the point of display.
                    notify::error(trFormat("Update check failed: {}", tr(err.c_str())));
                } else if (!note.empty()) {
                    notify::info(tr(note.c_str()));
                } else {
                    notify::success(tr("You are up to date"));
                }
            }
            if (m_logger) {
                const std::string outcome = !err.empty() ? "failed: " + err
                    : !note.empty() ? note
                    : info.hasUpdate ? "update available: " + info.version
                    : "up to date";
                m_logger->addLog("[UPDATE] Check " + outcome);
            }
        }

        // The popup name doubles as its title: tr() at every open/check/begin
        // point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr(UPDATE_POPUP_NAME))) {
            ImGui::OpenPopup(tr(UPDATE_POPUP_NAME));
        }

        ImGuiUtils::CenterNextWindow();

        ImGuiUtils::SetDpiScaledWindowConstraints(UPDATE_POPUP_MIN_SIZE.x, UPDATE_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(UPDATE_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr(UPDATE_POPUP_NAME), &m_open, ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        if (!m_themeManager) {
            ImGui::EndPopup();
            return;
        }

        const float footerH = ImGui::GetFrameHeightWithSpacing();

        ImGui::BeginChild("##update_body", ImVec2(0, -footerH), ImGuiChildFlags_Borders);

        std::string currentVer = trFormat("Current version: {}", getCurrentVersion());
        ImGui::TextUnformatted(currentVer.c_str());

        ImGui::Spacing();

        if (m_isChecking) {
            ImGui::TextUnformatted(tr("Checking for updates..."));
        } else if (!m_isCheckComplete) {
            ImGui::TextUnformatted(tr("Click the button below to check for updates."));
        } else {
            // Take a consistent snapshot so the UI never reads a half-updated struct
            // that the network worker thread may still be writing.
            UpdateInfo info;
            std::string errMsg;
            std::string noteMsg;
            {
                std::lock_guard<std::mutex> lock(m_dataMutex);
                info = m_updateInfo;
                errMsg = m_errorMessage;
                noteMsg = m_infoMessage;
            }

            const auto& sem = m_themeManager->semantic();
            if (!errMsg.empty()) {
                // errMsg is an English key produced by the worker thread -
                // translate on the UI thread at the point of display.
                const std::string errLine = std::string{tr("Error:")} + " " + tr(errMsg.c_str());
                ImGui::TextColored(sem.danger, "%s", errLine.c_str());
            } else if (!noteMsg.empty()) {
                ImGui::TextColored(sem.muted, "%s", tr(noteMsg.c_str()));
            } else if (info.hasUpdate) {
                const std::string updateLine =
                    std::string{tr("New version available:")} + " " + info.version;
                ImGui::TextColored(sem.success, "%s", updateLine.c_str());
                ImGui::TextUnformatted(trFormat("Released: {}", info.releaseDate).c_str());
            } else {
                ImGui::TextColored(sem.muted, "%s", tr("Your software is up to date!"));
            }
        }

        ImGui::EndChild();

        float windowWidth = ImGui::GetWindowSize().x;
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        float okBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);

        if (!m_isChecking) {
            float actionBtnW = ImGuiUtils::DpiScale(UPDATE_ACTION_BUTTON_WIDTH);
            float totalW = actionBtnW + spacing + okBtnW;
            ImGui::SetCursorPosX((windowWidth - totalW) * 0.5f);

            bool hasUpdate = false;
            std::string downloadUrl;
            {
                std::lock_guard<std::mutex> lock(m_dataMutex);
                hasUpdate = m_updateInfo.hasUpdate;
                downloadUrl = m_updateInfo.downloadUrl;
            }

            if (!hasUpdate || !m_isCheckComplete) {
                if (ImGuiUtils::SpinnerButton(tr(UPDATE_POPUP_NAME), m_isChecking, ImVec2(actionBtnW, 0))) {
                    checkForUpdates();
                }
            } else {
                if (ImGuiUtils::SpinnerButton(tr("Download Update"), false, ImVec2(actionBtnW, 0))) {
                    // Use the snapshot: the worker may overwrite m_updateInfo
                    // between the frame read and this click handler.
                    if (!downloadUrl.empty()) {
                        ShellExecuteA(nullptr, "open", downloadUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                }
            }
            ImGui::SameLine();
        } else {
            ImGui::SetCursorPosX((windowWidth - okBtnW) * 0.5f);
        }

        if (ImGui::Button(tr("OK"), ImVec2(okBtnW, 0))) {
            {
                std::lock_guard<std::mutex> lock(m_dataMutex);
                close();
                m_isCheckComplete = false;
                m_updateInfo.hasUpdate = false;
                m_errorMessage.clear();
                m_infoMessage.clear();
            }
        }

        ImGui::EndPopup();
    }
}
