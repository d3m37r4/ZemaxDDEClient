#include "gui/popups/reset_confirm_dialog.h"

#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/theme_manager.h"
#include "i18n/translator.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "lib/imgui/imgui.h"

using i18n::tr;

namespace gui {

    void ResetConfirmDialog::open() noexcept {
        m_confirmReset = true;
        m_open = true;
    }

    void ResetConfirmDialog::close() noexcept {
        m_confirmReset = false;
        m_open = false;
    }

    void ResetConfirmDialog::render() {
        if (!m_confirmReset) return;

        // The popup name doubles as its title: tr() at every open/check/begin
        // point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr(RESET_CONFIRM_POPUP_NAME))) {
            ImGui::OpenPopup(tr(RESET_CONFIRM_POPUP_NAME));
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(RESET_CONFIRM_POPUP_MIN_SIZE.x, RESET_CONFIRM_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(RESET_CONFIRM_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr(RESET_CONFIRM_POPUP_NAME), &m_confirmReset,
                                    ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        ImGui::BeginChild("##reset_confirm_body",
                          ImVec2(0, -ImGui::GetFrameHeightWithSpacing()),
                          ImGuiChildFlags_Borders);
        ImGui::TextWrapped("%s", tr("This will reset all preferences to their factory defaults."));
        ImGui::TextWrapped("%s", tr("Unsaved changes will be lost."));
        ImGui::EndChild();

        float cancelBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        float resetBtnW  = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        const float totalW = cancelBtnW + resetBtnW + ImGui::GetStyle().ItemSpacing.x;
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

        const std::string resetLabel = std::string{ICON_FA_ROTATE_LEFT " "} + tr("Reset");
        if (ImGui::Button(resetLabel.c_str(), ImVec2(resetBtnW, 0))) {
            if (m_onReset) m_onReset();
            close();
        }

        if (m_themeManager) {
            ImGuiUtils::PopFilledButton();
        }

        ImGui::EndPopup();
    }

} // namespace gui
