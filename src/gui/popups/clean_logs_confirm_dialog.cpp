#include "gui/popups/clean_logs_confirm_dialog.h"

#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/theme_manager.h"
#include "i18n/translator.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "lib/imgui/imgui.h"

using i18n::tr;

namespace gui {

    void CleanLogsConfirmDialog::open() noexcept {
        m_confirm = true;
        m_open = true;
    }

    void CleanLogsConfirmDialog::close() noexcept {
        m_confirm = false;
        m_open = false;
    }

    void CleanLogsConfirmDialog::render() {
        if (!m_confirm) return;

        // The popup name doubles as its title: tr() at every open/check/begin
        // point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr(CLEAN_LOG_FILES_CONFIRM_POPUP_NAME))) {
            ImGui::OpenPopup(tr(CLEAN_LOG_FILES_CONFIRM_POPUP_NAME));
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(CLEAN_LOG_FILES_CONFIRM_POPUP_MIN_SIZE.x, CLEAN_LOG_FILES_CONFIRM_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(CLEAN_LOG_FILES_CONFIRM_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr(CLEAN_LOG_FILES_CONFIRM_POPUP_NAME), &m_confirm,
                                    ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        ImGui::BeginChild("##clean_logs_confirm_body",
                          ImVec2(0, -ImGui::GetFrameHeightWithSpacing()),
                          ImGuiChildFlags_Borders);
        ImGui::TextWrapped("%s", tr("This will delete all log files except the currently active log."));
        ImGui::EndChild();

        float cancelBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        float cleanBtnW  = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        const float totalW = cancelBtnW + cleanBtnW + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - totalW) * 0.5f);

        // The icon stays outside the translation key.
        const std::string cancelLabel = std::string{ICON_FA_XMARK " "} + tr("Cancel");
        if (ImGui::Button(cancelLabel.c_str(), ImVec2(cancelBtnW, 0))) {
            close();
        }

        ImGui::SameLine();

        if (m_themeManager) {
            const auto& sem = m_themeManager->semantic();
            ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
        }

        const std::string cleanLabel = std::string{ICON_FA_BROOM " "} + tr("Clean");
        if (ImGui::Button(cleanLabel.c_str(), ImVec2(cleanBtnW, 0))) {
            if (m_onConfirm) m_onConfirm();
            close();
        }

        if (m_themeManager) {
            ImGuiUtils::PopFilledButton();
        }

        ImGui::EndPopup();
    }

} // namespace gui
