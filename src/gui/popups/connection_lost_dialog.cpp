#include "gui/popups/connection_lost_dialog.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"

using i18n::tr;

namespace gui {
    void ConnectionLostDialog::open(const std::string& reason) {
        m_reason = reason;
        m_open = true;
    }

    void ConnectionLostDialog::close() noexcept {
        m_open = false;
    }

    void ConnectionLostDialog::render() {
        // The popup name doubles as its title: tr() at every open/check/begin
        // point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr("Connection Lost"))) {
            ImGui::OpenPopup(tr("Connection Lost"));
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(CONNECTION_LOST_POPUP_MIN_SIZE.x, CONNECTION_LOST_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(CONNECTION_LOST_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr("Connection Lost"), &m_open, ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        ImGui::BeginChild("##connection_lost_body", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);

        ImGui::TextWrapped("%s", tr("Connection to Zemax has been lost."));
        // The reason comes from the DDE layer as an English key
        // ("Zemax process has exited", ...) that also goes to the logs
        // verbatim; translate it here, on the UI thread, at the point of display.
        ImGui::TextWrapped("%s", tr(m_reason.c_str()));

        ImGui::EndChild();

        float okBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        ImGui::SetCursorPosX((ImGui::GetWindowSize().x - okBtnW) * 0.5f);
        if (ImGui::Button(tr("OK"), ImVec2(okBtnW, 0))) {
            close();
        }

        ImGui::EndPopup();
    }
}
