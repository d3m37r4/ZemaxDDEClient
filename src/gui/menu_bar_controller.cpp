#include "menu_bar_controller.h"
#include "app/app.h"
#include "logger/logger.h"
#include "dde/dde_connection_manager.h"
#include "dde/utils.h"
#include "gui/constants.h"
#include "gui/dockable_windows_manager.h"
#include "gui/theme_manager.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"
#include <format>

using i18n::tr;
using i18n::trFormat;

namespace gui {
    MenuBarController::MenuBarController(Logger& logger, DDEConnectionManager* ddeMgr) : m_logger(logger), m_pDDEClientMgr(ddeMgr) {}

    void MenuBarController::setExitCallback(std::function<void()> cb) {
        m_onExit = std::move(cb);
    }

    void MenuBarController::setAboutCallback(std::function<void()> cb) {
        m_onAbout = std::move(cb);
    }

    void MenuBarController::setUpdatesCallback(std::function<void()> cb) {
        m_onUpdates = std::move(cb);
    }

    void MenuBarController::setShortcutsCallback(std::function<void()> cb) {
        m_onShortcuts = std::move(cb);
    }

    void MenuBarController::setConnectCallback(std::function<void()> cb) {
        m_onConnect = std::move(cb);
    }

    void MenuBarController::setDisconnectCallback(std::function<void()> cb) {
        m_onDisconnect = std::move(cb);
    }

    void MenuBarController::setSelectTargetCallback(std::function<void(int)> cb) {
        m_onSelectTarget = std::move(cb);
    }

    void MenuBarController::setCycleTargetCallback(std::function<void()> cb) {
        m_onCycleTarget = std::move(cb);
    }

    void MenuBarController::setThemeManager(const ThemeManager* themeManager) noexcept {
        m_themeManager = themeManager;
    }

    void MenuBarController::setWindowManager(DockableWindowsManager* wndMgr) {
        m_pWndMgr = wndMgr;
    }

    void MenuBarController::setPreferencesCallback(std::function<void()> cb) {
        m_onPreferences = std::move(cb);
    }

    void MenuBarController::openPreferences() {
        if (m_onPreferences) m_onPreferences();
    }

    void MenuBarController::render() {
        if (ImGui::BeginMainMenuBar()) {
            const std::string fileMenu = std::string{ICON_FA_FOLDER_OPEN " "} + tr("File");
            if (ImGui::BeginMenu(fileMenu.c_str())) {
                const std::string openItem =
                    std::string{ICON_FA_FILE_IMPORT " "} + tr("Open *.ZMX file in Zemax");
                if (ImGui::MenuItem(openItem.c_str(), "Ctrl+O")) App::openZmxFileInZemax(m_logger);
                ImGui::Separator();
                const std::string prefsItem = std::string{ICON_FA_GEAR " "} + tr("Preferences");
                if (ImGui::MenuItem(prefsItem.c_str(), "Ctrl+,", false, true)) {
                    if (m_onPreferences) m_onPreferences();
                }
                ImGui::Separator();
                const std::string exitItem = std::string{ICON_FA_RIGHT_FROM_BRACKET " "} + tr("Exit");
                if (ImGui::MenuItem(exitItem.c_str(), "Alt+F4")) {
                    if (m_onExit) m_onExit();
                }
                ImGui::EndMenu();
            }
            // "DDE" is a protocol acronym: nothing to translate, so no tr().
            if (ImGui::BeginMenu(ICON_FA_COMPUTER " DDE")) {
                if (m_pDDEClientMgr) {
                    int connectedCount = 0;
                    for (int i = 0; i < m_pDDEClientMgr->getMaxConnections(); ++i) {
                        auto* conn = m_pDDEClientMgr->getConnection(i);
                        if (conn && conn->isConnected()) {
                            ++connectedCount;
                        }
                    }
                    const int activeIdx = m_pDDEClientMgr->getActiveIndex();
                    if (ImGui::MenuItem(tr("Connect to Zemax..."), "Ctrl+Shift+C", false,
                                        connectedCount < m_pDDEClientMgr->getMaxConnections())) {
                        if (m_onConnect) m_onConnect();
                    }
                    if (ImGui::MenuItem(tr("Disconnect Active Slot"), "Ctrl+Shift+D", false, activeIdx >= 0)) {
                        if (m_onDisconnect) m_onDisconnect();
                    }
                    ImGui::Separator();
                    for (int i = 0; i < m_pDDEClientMgr->getMaxConnections(); ++i) {
                        auto* conn = m_pDDEClientMgr->getConnection(i);
                        const bool slotConnected = conn && conn->isConnected();
                        std::string label = trFormat("Select Slot {}", i);
                        if (slotConnected) {
                            label += std::format(" - {}", ZemaxDDE::wstring_to_utf8(conn->serverTitle));
                        }
                        const char* hint = (i == 0) ? "Alt+1" : "Alt+2";
                        bool selected = slotConnected && (i == activeIdx);
                        const bool pushedColor = slotConnected && (m_themeManager != nullptr);
                        if (pushedColor) {
                            ImGui::PushStyleColor(ImGuiCol_Text, m_themeManager->semantic().success);
                        }
                        if (ImGui::MenuItem(label.c_str(), hint, &selected, slotConnected)) {
                            if (m_onSelectTarget) m_onSelectTarget(i);
                        }
                        if (pushedColor) {
                            ImGui::PopStyleColor();
                        }
                    }
                    if (ImGui::MenuItem(tr("Next Target"), "F6", false, connectedCount >= 2)) {
                        if (m_onCycleTarget) m_onCycleTarget();
                    }
                }
                ImGui::EndMenu();
            }
            const std::string viewMenu = std::string{ICON_FA_EYE " "} + tr("View");
            if (m_pWndMgr && ImGui::BeginMenu(viewMenu.c_str())) {
                struct ViewEntry {
                    WindowID id;
                    const char* hint{nullptr};
                };
                static constexpr ViewEntry kViewPanels[] = {
                    {WindowID::DDEStatus, "Ctrl+1"},
                    {WindowID::SystemInfo, "Ctrl+2"},
                    {WindowID::SurfaceProfileInspector, "Ctrl+3"},
                    {WindowID::SurfaceIrregularityMap, "Ctrl+4"},
                    {WindowID::Logs, "Ctrl+5"},
                };
                for (const auto& entry : kViewPanels) {
                    bool visible = m_pWndMgr->IsVisible(entry.id);
                    const char* name = m_pWndMgr->GetName(entry.id);
                    if (!name) continue;
                    if (ImGui::MenuItem(tr(name), entry.hint, &visible)) {
                        m_pWndMgr->SetVisible(entry.id, visible);
                    }
                }
                ImGui::EndMenu();
            }
            const std::string helpMenu = std::string{ICON_FA_CIRCLE_QUESTION " "} + tr("Help");
            if (ImGui::BeginMenu(helpMenu.c_str())) {
                if (ImGui::MenuItem(tr("Check for Updates"), "Ctrl+U")) {
                    if (m_onUpdates) m_onUpdates();
                }
                if (ImGui::MenuItem(tr("Keyboard Shortcuts"), "F1")) {
                    if (m_onShortcuts) m_onShortcuts();
                }
                if (ImGui::MenuItem(tr("About"), "Ctrl+I")) {
                    if (m_onAbout) m_onAbout();
                }
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
    }
}
