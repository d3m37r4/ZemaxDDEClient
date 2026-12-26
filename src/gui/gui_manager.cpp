#include "gui/gui.h"
#include "gui/constants.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <format>
#include <string>
#include "gui/surface_profile_service.h"
#include "gui/surface_irregularity_map_service.h"
#include "gui/menu_bar_controller.h"
#include "gui/imgui_utils.h"
#include "gui/dockable_windows_manager.h"
#include "gui/layout_presets.h"
#include "gui/shortcuts.h"
#include "gui/notifications.h"
#include "app/config_path.h"
#include "dde/dde_connection_manager.h"
#include "dde/utils.h"
#include "i18n/translator.h"
#include "windows_dockable/dde_status.h"
#include "logger/logger.h"

#ifdef ZEMAX_ENABLE_TEST_ENGINE
#include "test_engine/test_engine.h"
#endif

using i18n::tr;
using i18n::trFormat;
using i18n::trFormatPlural;

namespace gui {
namespace {
    // Welcome card texts: single source for the metrics helper and the
    // content renderer. The English source doubles as the translation key;
    // the button label is rebuilt per call so measure and render see the
    // same text within a frame (the icon prefix stays outside the key).
    constexpr const char* kWelcomeTitle = "Welcome to ZemaxDDEClient";
    constexpr const char* kWelcomeHint1 = "Start Zemax, then connect to the DDE server.";
    constexpr const char* kWelcomeHint2 = "Also in the menu: DDE > Connect to Zemax... (Ctrl+Shift+C).";

    std::string welcomeButtonLabel() {
        return std::string{ICON_FA_PLUG " "} + tr("Connect to Zemax...");
    }

    // "[Slot N]" suffix for detached plot titles: which DDE connection slot
    // supplied the plotted data. Two different contributors sort and join
    // with "+"; unknown slots (-1) produce no tag.
    std::string slotTag(int a, int b = -1) {
        if (a < 0 && b < 0) return {};
        if (a < 0) return trFormat(" [Slot {}]", b);
        if (b < 0 || b == a) return trFormat(" [Slot {}]", a);
        return trFormat(" [Slot {}+{}]", std::min(a, b), std::max(a, b));
    }
} // namespace

    GuiManager::GuiManager(GLFWwindow* glfwWindow, DDEConnectionManager* ddeConnectionManager, Logger& logger)
: m_glfwWindow(glfwWindow)
, m_ddeConnectionManager(ddeConnectionManager)
, m_zemaxDDEClient(ddeConnectionManager ? ddeConnectionManager->getActiveClient() : nullptr)
, m_logger(logger)
{
    m_profileService = std::make_unique<SurfaceProfileService>(m_ddeConnectionManager, logger);
    m_irregularityMapService = std::make_unique<SurfaceIrregularityMapService>(m_ddeConnectionManager, logger);
    m_uiOpMonitor.setMonitor(m_zemaxDDEClient ? m_zemaxDDEClient->getOperationMonitor() : nullptr);
    m_profileService->setUiOperationMonitor(&m_uiOpMonitor);
    m_irregularityMapService->setUiOperationMonitor(&m_uiOpMonitor);

    // Cancel from the status bar: route by the task id itself. TaskSource
    // alone is ambiguous — a NominalSurfaceProfile task can be owned either
    // by the profile service or by the map service's nominal reference run.
    m_uiOpMonitor.setOnCancelTask([this](uint64_t taskId, app::models::TaskSource /*source*/) {
        if (m_profileService->cancelTask(taskId)) {
            return;
        }
        (void)m_irregularityMapService->cancelTask(taskId);
    });

    // When a connection slot is torn down, drop tasks bound to it so the status
    // bar never dereferences a destroyed OperationMonitor (use-after-free guard).
    if (ddeConnectionManager) {
        ddeConnectionManager->setOnClientDisconnect([this](int index) {
            m_uiOpMonitor.failAllTasksOnSlot(index);
            m_profileService->onClientDisconnected(index);
            m_irregularityMapService->onClientDisconnected(index);
            // The callback fires while the slot is being torn down, before the
            // client is destroyed: drop the cached pointers now instead of
            // letting a renderer in this frame touch the dying connection.
            m_zemaxDDEClient = nullptr;
            m_uiOpMonitor.setMonitor(nullptr);
        });
    }
    m_menuBarController = std::make_unique<MenuBarController>(m_logger, m_ddeConnectionManager);
    m_menuBarController->setExitCallback([this]() {
        if (m_glfwWindow) glfwSetWindowShouldClose(m_glfwWindow, true);
    });
    m_menuBarController->setAboutCallback([this]() {
        m_aboutDialog->open();
    });
    m_menuBarController->setUpdatesCallback([this]() {
        m_updateChecker->open();
    });
    m_menuBarController->setShortcutsCallback([this]() {
        m_shortcutsHelpDialog->open();
    });
    m_menuBarController->setConnectCallback([this]() {
        openDdeConnect();
    });
    m_menuBarController->setDisconnectCallback([this]() {
        disconnectDdeSlot();
    });
    m_menuBarController->setSelectTargetCallback([this](int slot) {
        selectDdeTarget(slot);
    });
    m_menuBarController->setCycleTargetCallback([this]() {
        cycleDdeTarget();
    });
    m_ddeStatusRenderer = std::make_unique<DDEStatus>(m_ddeConnectionManager);
    m_logsRenderer = std::make_unique<Logs>();
    m_aboutDialog        = std::make_unique<AboutDialog>();
    m_shortcutsHelpDialog = std::make_unique<ShortcutsHelpDialog>();
    m_connectionLostDialog = std::make_unique<ConnectionLostDialog>();
    m_refreshFailedDialog  = std::make_unique<RefreshFailedDialog>();
    m_updateChecker      = std::make_unique<UpdateChecker>();
    m_settingsManager   = std::make_unique<SettingsManager>();
    m_preferencesDialog = std::make_unique<PreferencesDialog>(*m_settingsManager);
    m_preferencesDialog->setLogger(&m_logger);
    m_preferencesDialog->setThemeManager(&m_graphics.getThemeManager());
    m_settingsManager->setUpdateChecker(m_updateChecker.get());
    m_settingsManager->setLogger(&m_logger);
    m_updateChecker->setLogger(&m_logger);
    m_settingsManager->setMapService(m_irregularityMapService.get());

    // GetRefresh reported a model Zemax cannot update: the calculation was not
    // started. requestOpen() only stores the reason (safe from a DDE callback);
    // the modal opens in the next render phase.
    auto onUpdateFailed = [this](const std::string& reason) {
        if (m_refreshFailedDialog) {
            m_refreshFailedDialog->requestOpen(reason);
        }
        notify::error(tr("Zemax could not update the system"));
    };
    m_profileService->onUpdateFailed = onUpdateFailed;
    m_irregularityMapService->onUpdateFailed = onUpdateFailed;
    m_menuBarController->setPreferencesCallback([this]() {
        m_preferencesDialog->setActiveLogPath(m_logger.getCurrentLogPath());
        m_preferencesDialog->open();
    });
}

GuiManager::~GuiManager() = default;

void GuiManager::initialize(bool isLightTheme, float dpiScale) {
    m_graphics.initialize(m_glfwWindow, m_logger, isLightTheme, dpiScale);
    m_settingsManager->bind(&m_graphics.getThemeManager(), m_ddeConnectionManager);
    m_settingsManager->setGraphicsBackend(&m_graphics);
    m_profileService->setSettingsManager(m_settingsManager.get());
    m_irregularityMapService->setSettingsManager(m_settingsManager.get());

    // One place owns the map state: applyMap() copies palettes, the highlight
    // flags and the worst colours into the service, so the Preferences live
    // preview and the startup path cannot drift apart.
    m_settingsManager->applyMap(m_settingsManager->current().map);

    const auto& themeManager = m_graphics.getThemeManager();
    m_menuBarController->setThemeManager(&themeManager);
    m_ddeStatusRenderer->setThemeManager(&themeManager);
    m_ddeStatusRenderer->setLogger(&m_logger);
    m_updateChecker->setThemeManager(&themeManager);
    m_uiOpMonitor.setThemeManager(&themeManager);
    m_uiOpMonitor.setConnectionManager(m_ddeConnectionManager);
}

void GuiManager::render() {
    // DDE housekeeping first: checkAllConnectionHealth() tears a dead slot down
    // in this very call (the client and its OperationMonitor are destroyed).
    // Caching m_zemaxDDEClient before it would leave both pointers dangling for
    // every renderer below - a use-after-free right after a Zemax crash.
    if (m_ddeConnectionManager) {
        m_ddeConnectionManager->processAllTimeouts();
        m_ddeConnectionManager->checkAllConnectionHealth();
    }
    m_zemaxDDEClient = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveClient() : nullptr;
    m_uiOpMonitor.setMonitor(m_zemaxDDEClient ? m_zemaxDDEClient->getOperationMonitor() : nullptr);

    constexpr unsigned int kThemeCheckInterval = 60;
    if (++m_frameCount % kThemeCheckInterval == 0) {
        m_settingsManager->checkAndApplySystemTheme();
    }

    m_graphics.beginFrame();
    // Input is final only after NewFrame(): handling shortcuts before it (as the
    // main loop did) read the previous frame's key state and could double-fire.
    handleShortcuts();
    if (m_menuBarController) {
        m_menuBarController->render();
    }

    float navbarHeight = ImGui::GetFrameHeight();
    float statusBarHeight = m_uiOpMonitor.computeStatusBarHeight();
    ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(mainViewport->Pos.x, mainViewport->Pos.y + navbarHeight));
    ImGui::SetNextWindowSize(ImVec2(
        mainViewport->Size.x,
        mainViewport->Size.y - navbarHeight - statusBarHeight
    ));
    // Under multi-viewport ImGui window coords are desktop coords, so an
    // anchoring SetNextWindowPos(0, ...) would spawn this host window as its
    // own platform window (seen as a second entry in the task bar). Pin it
    // to the main viewport so it can never own one.
    ImGui::SetNextWindowViewport(mainViewport->ID);
    // Square corners: the dockspace background drawn with the theme's
    // windowRounding shows rounded corners against the window edges even
    // when every dockable panel is hidden. The theme window padding is
    // applied explicitly so the host keeps it regardless of any style
    // stack pushed by outer callers.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImGui::GetStyle().WindowPadding);
    ImGui::Begin("MainDockSpace", nullptr,
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus
    );
    ImGuiID dockSpaceId = ImGui::GetID("MainDockSpace");
    ImGui::DockSpace(dockSpaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_NoCloseButton);
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (m_pWndMgr) {
        m_pWndMgr->RenderAll();
    }

    auto& profileState = m_profileService->m_windowState;

    {
        auto& tolSurface = m_profileService->m_tolerancedSurfaceData;
        auto& nomSurface = m_profileService->m_nominalSurfaceData;

        if (m_profileService->m_showTolerancedProfileWindow) {
            if (tolSurface.isValid()) {
                const auto sampling = static_cast<long long>(tolSurface.sampling);
                std::string title = trFormatPlural(sampling,
                    "Toleranced Surface Profile ({}°, {} pt){}",
                    "Toleranced Surface Profile ({}°, {} pts){}",
                    tolSurface.angle, tolSurface.sampling, slotTag(tolSurface.sourceSlot));
                renderToolbarWindow(title.c_str(), &m_profileService->m_showTolerancedProfileWindow, "plot:ShowTolerancedProfileWindow", [&]() {
                    auto& units = profileState.tolerancedUnits;
                    m_profileService->renderToolbar(units, false);
                    m_profileService->renderSurfaceProfilePlot("##TolerancedProfile", title.c_str(),
                                                               tolSurface, units, ImVec2(-1, -1));
                });
            }
        }

        if (m_profileService->m_showNominalProfileWindow) {
            if (nomSurface.isValid()) {
                const auto sampling = static_cast<long long>(nomSurface.sampling);
                std::string title = trFormatPlural(sampling,
                    "Nominal Surface Profile ({}°, {} pt){}",
                    "Nominal Surface Profile ({}°, {} pts){}",
                    nomSurface.angle, nomSurface.sampling, slotTag(nomSurface.sourceSlot));
                renderToolbarWindow(title.c_str(), &m_profileService->m_showNominalProfileWindow, "plot:ShowNominalProfileWindow", [&]() {
                    auto& units = profileState.nominalUnits;
                    m_profileService->renderToolbar(units, false);
                    m_profileService->renderSurfaceProfilePlot("##NominalProfile", title.c_str(),
                                                               nomSurface, units, ImVec2(-1, -1));
                });
            }
        }

        if (m_profileService->m_showComparisonProfileWindow) {
            if (nomSurface.isValid() && tolSurface.isValid()) {
                std::string title = trFormat("Surface Profile Comparison{}",
                    slotTag(nomSurface.sourceSlot, tolSurface.sourceSlot));
                renderToolbarWindow(title.c_str(), &m_profileService->m_showComparisonProfileWindow, "plot:ShowComparisonProfileWindow", [&]() {
                    auto& units = profileState.comparisonUnits;
                    m_profileService->renderToolbar(units, false);
                    m_profileService->renderProfileComparisonPlot("##DetachedProfiles", title.c_str(),
                                                                  nomSurface, tolSurface, units, ImVec2(-1, -1));
                });
            }
        }

        if (m_profileService->m_showDeviationProfileWindow) {
            if (nomSurface.isValid() && tolSurface.isValid()) {
                std::string title = trFormat("Surface Profile Irregularity (PV){}",
                    slotTag(nomSurface.sourceSlot, tolSurface.sourceSlot));
                renderToolbarWindow(title.c_str(), &m_profileService->m_showDeviationProfileWindow, "plot:ShowDeviationProfileWindow", [&]() {
                    auto& units = profileState.deviationUnits;
                    m_profileService->renderToolbar(units, false);
                    m_profileService->renderProfileDeviationPlot("##DetachedDeviation", title.c_str(),
                                                                 nomSurface, tolSurface, units, ImVec2(-1, -1));
                });
            }
        }
    }

    {
        auto* mapService = m_irregularityMapService.get();

        if (mapService->m_showTolerancedSurfaceMap) {
            if (mapService->hasData()) {
                std::string title = trFormat("Surface Map 3D{}",
                    slotTag(mapService->getProfiles().front().sourceSlot));
                renderToolbarWindow(title.c_str(), &mapService->m_showTolerancedSurfaceMap, "plot:ShowTolerancedSurfaceMap", [&]() {
                    auto& units = mapService->m_windowState.surfaceUnits;
                    m_profileService->renderToolbar(units, true,
                        &mapService->m_windowState.selectedColormapSurface,
                        &mapService->m_windowState.highlightWorstSurface,
                        mapService->m_windowState.worstColorSurface,
                        &mapService->m_windowState.renderModeSurface);
                    mapService->renderSurfacePlotLines(ImVec2(-1, -1), units, title.c_str());
                });
            } else {
                mapService->m_showTolerancedSurfaceMap = false;
            }
        }

        if (mapService->m_showDeviationSurfaceMap) {
            if (mapService->hasData() && mapService->m_nominalSurfaceData.isValid()) {
                std::string title = trFormat("Surface Deviation Map 3D{}",
                    slotTag(mapService->m_nominalSurfaceData.sourceSlot,
                        mapService->getProfiles().front().sourceSlot));
                renderToolbarWindow(title.c_str(), &mapService->m_showDeviationSurfaceMap, "plot:ShowDeviationSurfaceMap", [&]() {
                    auto& units = mapService->m_windowState.deviationUnits;
                    m_profileService->renderToolbar(units, true,
                        &mapService->m_windowState.selectedColormapDeviation,
                        &mapService->m_windowState.highlightWorstDeviation,
                        mapService->m_windowState.worstColorDeviation,
                        &mapService->m_windowState.renderModeDeviation);
                    mapService->renderDeviationSurfacePlotLines(ImVec2(-1, -1), units, title.c_str());
                });
            } else {
                mapService->m_showDeviationSurfaceMap = false;
            }
        }

        if (mapService->m_showWorstSectionProfile) {
            if (mapService->m_worstProfileData.isValid()) {
                std::string title = trFormat("Worst Section Profile{}",
                    slotTag(mapService->m_worstProfileData.sourceSlot));
                renderToolbarWindow(title.c_str(), &mapService->m_showWorstSectionProfile, "plot:ShowWorstSectionProfile", [&]() {
                    auto& units = profileState.worstProfileUnits;
                    m_profileService->renderToolbar(units, false);
                    auto& wp = mapService->m_worstProfileData;
                    const auto sampling = static_cast<long long>(wp.sampling);
                    std::string caption = trFormatPlural(sampling,
                        "Worst Section ({}°, {} pt)",
                        "Worst Section ({}°, {} pts)",
                        wp.angle, wp.sampling) + slotTag(wp.sourceSlot);
                    m_profileService->renderSurfaceProfilePlot("##WorstSectionProfile", caption.c_str(),
                                                               wp, units, ImVec2(-1, -1));
                });
            } else {
                mapService->m_showWorstSectionProfile = false;
            }
        }

        if (mapService->m_showWorstSectionDeviation) {
            if (mapService->m_worstProfileData.isValid()
                && mapService->m_nominalSurfaceData.isValid()) {
                std::string title = trFormat("Worst Section Deviation{}",
                    slotTag(mapService->m_nominalSurfaceData.sourceSlot,
                        mapService->m_worstProfileData.sourceSlot));
                renderToolbarWindow(title.c_str(), &mapService->m_showWorstSectionDeviation, "plot:ShowWorstSectionDeviation", [&]() {
                    auto& units = profileState.worstDeviationUnits;
                    m_profileService->renderToolbar(units, false);
                    m_profileService->renderProfileDeviationPlot("##WorstDeviation", title.c_str(),
                        mapService->m_nominalSurfaceData,
                        mapService->m_worstProfileData, units, ImVec2(-1, -1));
                });
            } else {
                mapService->m_showWorstSectionDeviation = false;
            }
        }
    }

    // The popup below consumes the loss flag; remember it so the transition
    // below does not stack a second "disconnected" toast on top of the error.
    const bool lossPending = m_ddeConnectionManager && m_ddeConnectionManager->hasConnectionLost();

    renderUpdatesPopup();
    renderAboutPopup();
    renderShortcutsHelpDialog();
    renderPreferencesDialog();
    renderConnectionLostPopup();
    renderRefreshFailedPopup();

    m_uiOpMonitor.renderGlobalStatusBar();

    // DDE transitions: one toast per state change; the log stays the detailed
    // source of truth. The active slot's window title makes the toast concrete.
    static bool wasConnected = false;
    const bool connected = isDDEInitialized();
    if (connected != wasConnected) {
        wasConnected = connected;
        if (connected) {
            std::string title;
            if (m_ddeConnectionManager) {
                const int slot = m_ddeConnectionManager->getActiveIndex();
                if (const DDEConnection* conn = m_ddeConnectionManager->getConnection(slot);
                    conn && !conn->serverTitle.empty()) {
                    title = ZemaxDDE::wstring_to_utf8(conn->serverTitle);
                }
            }
            notify::success(title.empty()
                ? std::string{tr("Connected to Zemax")}
                : trFormat("Connected to \"{}\"", title));
        } else if (!lossPending) {
            // A user-initiated disconnect is a normal action, not a warning; an
            // unexpected loss already reported an error toast in the popup path.
            notify::info(tr("Disconnected from Zemax"));
        }
    }

    // Toasts inherit the active theme (window background, rounding, border) and
    // are drawn above every window by ImGuiNotify.
    ImGui::RenderNotifications();

#ifdef ZEMAX_ENABLE_TEST_ENGINE
    // The Test Engine UI must be rendered inside the ImGui frame, after the
    // application UI and before ImGui::Render().
    if (m_testEngine) {
        m_testEngine->renderUi();
    }
#endif

    m_graphics.endFrame(isAnyModalOpen());
}

void GuiManager::setWindowManager(DockableWindowsManager* wndMgr) {
    m_pWndMgr = wndMgr;
    if (!m_preferencesDialog || !wndMgr) {
        return;
    }
    const std::string layoutPath = app::getDefaultLayoutPath();
    m_preferencesDialog->setLayoutActions(
        [this, layoutPath]() {
            if (!m_pWndMgr) {
                return;
            }
            if (gui::layout::saveDefaultLayout(layoutPath, *m_pWndMgr)) {
                notify::success(tr("Default layout saved"));
            } else {
                notify::error(tr("Failed to save the default layout"));
            }
        },
        [this]() {
            if (!m_pWndMgr) {
                return;
            }
            gui::layout::resetToFactoryLayout(*m_pWndMgr);
            notify::info(tr("Layout reset to factory defaults"));
        });
}

void GuiManager::updateDpiStyle(float dpiScale) {
    m_graphics.updateDpiStyle(dpiScale);
}

void GuiManager::renderLogs() {
    if (m_logsRenderer) {
        m_logsRenderer->render(m_logger, &m_graphics.getThemeManager());
    }
}

void GuiManager::renderAboutPopup() {
    if (m_aboutDialog) {
        m_aboutDialog->render();
    }
}

void GuiManager::renderShortcutsHelpDialog() {
    if (m_shortcutsHelpDialog) {
        m_shortcutsHelpDialog->render();
    }
}

void GuiManager::renderUpdatesPopup() {
    if (m_updateChecker) {
        m_updateChecker->render();
    }
}

void GuiManager::renderPreferencesDialog() {
    if (m_preferencesDialog) {
        m_preferencesDialog->render();
    }
}

void GuiManager::renderConnectionLostPopup() {
    if (!m_ddeConnectionManager) return;

    // The dead slot is cleaned up by DDEConnectionManager at detection time;
    // the dialog only informs about the reason.
    if (m_ddeConnectionManager->hasConnectionLost() && !m_connectionLostDialog->isOpen()) {
        std::string reason = m_ddeConnectionManager->getConnectionLostReason();
        m_ddeConnectionManager->clearConnectionLost();
        m_connectionLostDialog->open(reason);
        // Report the loss here, while the reason is still available: the state
        // transition below sees the already-cleared flag. The reason is an
        // English key from the DDE layer; translate it at the point of display.
        notify::error(trFormat("Connection lost: {}", tr(reason.c_str())));
    }

    if (m_connectionLostDialog) {
        m_connectionLostDialog->render();
    }
}

void GuiManager::renderRefreshFailedPopup() {
    if (m_refreshFailedDialog) {
        m_refreshFailedDialog->render();
    }
}

ImVec2 GuiManager::welcomeWindowSize() const {
    WelcomeMetrics m;
    measureWelcome(m);
    const float blockW = std::max({m.icon.x, m.title.x, m.hint1.x, m.hint2.x, m.button.x});
    const float blockH = m.icon.y + m.gap + m.title.y + m.gap + m.hint1.y
                       + m.gap + m.hint2.y + m.gap + m.button.y;
    const float padX = ImGuiUtils::DpiScale(WELCOME_CARD_PADDING.x);
    const float padY = ImGuiUtils::DpiScale(WELCOME_CARD_PADDING.y);
    // Window chrome on top of the body: card padding, the title bar and the
    // 1px window border.
    return ImVec2(blockW + padX * 2.0f + 2.0f,
                  blockH + padY * 2.0f + ImGui::GetFrameHeight() + 2.0f);
}

void GuiManager::measureWelcome(WelcomeMetrics& m) const {
    ImFont* font = ImGui::GetFont();
    // The base font is already DPI-scaled, so the icon scale stays a plain ratio.
    const float baseFont = ImGui::GetFontSize();
    const float iconFont = baseFont * WELCOME_ICON_FONT_SCALE;

    m.wrap = ImGuiUtils::DpiScale(WELCOME_HINT_WRAP_WIDTH);
    m.gap = ImGuiUtils::DpiScale(WELCOME_ROW_GAP);
    m.icon = font->CalcTextSizeA(iconFont, FLT_MAX, 0.0f, ICON_FA_PLUG);
    m.title = font->CalcTextSizeA(baseFont, FLT_MAX, 0.0f, tr(kWelcomeTitle));
    // Same measurement call chain as the TextUnformatted rendering below
    // (ImFontCalcTextSizeEx with a wrap width) so the rows center on what is
    // actually drawn.
    m.hint1 = ImGui::CalcTextSize(tr(kWelcomeHint1), nullptr, false, m.wrap);
    m.hint2 = ImGui::CalcTextSize(tr(kWelcomeHint2), nullptr, false, m.wrap);
    m.button = ImVec2(ImGui::CalcTextSize(welcomeButtonLabel().c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f,
                      ImGui::GetFrameHeight());
}

void GuiManager::renderWelcomeContent() {
    const auto& sem = m_graphics.getThemeManager().semantic();
    ImFont* font = ImGui::GetFont();
    // The base font is already DPI-scaled, so the icon scale stays a plain ratio.
    const float baseFont = ImGui::GetFontSize();
    const float iconFont = baseFont * WELCOME_ICON_FONT_SCALE;

    // Center within the window's content area, not the dock region: the
    // window chrome (title bar, padding) belongs to DockableWindowsManager.
    const ImVec2 contentStart = ImGui::GetCursorStartPos();
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 areaMin(winPos.x + contentStart.x, winPos.y + contentStart.y);
    const ImVec2 areaSize = ImGui::GetContentRegionAvail();

    WelcomeMetrics m;
    measureWelcome(m);
    const float blockH = m.icon.y + m.gap + m.title.y + m.gap + m.hint1.y + m.gap + m.hint2.y + m.gap + m.button.y;
    const float centerX = areaMin.x + areaSize.x * 0.5f;
    float y = areaMin.y + (areaSize.y - blockH) * 0.5f;

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddText(font, iconFont, ImVec2(centerX - m.icon.x * 0.5f, y),
                      ImGui::GetColorU32(sem.info), ICON_FA_PLUG);
    y += m.icon.y + m.gap;

    ImGui::SetCursorScreenPos(ImVec2(centerX - m.title.x * 0.5f, y));
    ImGui::TextUnformatted(tr(kWelcomeTitle));
    y += m.title.y + m.gap;

    // Hint rows are centered independently (each on the card axis) instead of
    // one ragged wrapped block: the "Also in the menu" sentence reads better on
    // its own line. Wrap safety for a narrow card: window-local wrap pos, see
    // CalcWrapWidthForPos (it shifts the value by window->Pos.x).
    ImGui::PushStyleColor(ImGuiCol_Text, sem.muted);
    auto renderHintRow = [&](const char* text, const ImVec2& size) {
        ImGui::SetCursorScreenPos(ImVec2(centerX - size.x * 0.5f, y));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + m.wrap);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        y += size.y + m.gap;
    };
    renderHintRow(tr(kWelcomeHint1), m.hint1);
    renderHintRow(tr(kWelcomeHint2), m.hint2);
    ImGui::PopStyleColor();

    ImGui::SetCursorScreenPos(ImVec2(centerX - m.button.x * 0.5f, y));
    ImGuiUtils::PushFilledButton(sem.successButton, sem.successButtonHover,
                                 sem.successButtonActive, sem.onAccent);
    const std::string buttonLabel = welcomeButtonLabel();
    if (ImGui::Button(buttonLabel.c_str(), m.button)) {
        openDdeConnect();
    }
    ImGuiUtils::PopFilledButton();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", shortcuts::tooltipFor("dde-connect").c_str());
    }
}

}

