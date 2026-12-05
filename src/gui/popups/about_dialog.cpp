#include "gui/popups/about_dialog.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "lib/imgui/imgui.h"
#include "app/app.h"
#include "i18n/translator.h"
#include "version.h"
#include <string>
#include <format>

using i18n::tr;
using i18n::trFormat;

namespace gui {
    void AboutDialog::open() noexcept {
        m_open = true;
    }

    void AboutDialog::close() noexcept {
        m_open = false;
    }

    void AboutDialog::render() {
        // The popup name doubles as its title: tr() at every open/check/
        // begin point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr(ABOUT_POPUP_NAME))) {
            ImGui::OpenPopup(tr(ABOUT_POPUP_NAME));
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(ABOUT_POPUP_MIN_SIZE.x, ABOUT_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(ABOUT_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr(ABOUT_POPUP_NAME), &m_open, ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        ImGui::BeginChild("##about_body", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);

        std::string version = trFormat("Version: {}", APP_FULL_VERSION);
        std::string built   = trFormat("Built: {} {}", __DATE__, __TIME__);

        std::string commitUrl = std::format(GITHUB_COMMIT_URL_FMT, APP_GIT_COMMIT);

        ImGui::TextWrapped("%s - %s", APP_NAME,
            tr("Advanced analysis of optical systems using parameters "
               "retrieved from Zemax via DDE (Dynamic Data Exchange)"));
        ImGui::Spacing();
        ImGui::Separator();

        ImGui::TextUnformatted(tr("GitHub Repository:"));
        ImGui::SameLine();
        ImGui::TextLinkOpenURL(GITHUB_REPO_LABEL, GITHUB_REPO_URL);

        ImGui::TextUnformatted(tr("License:"));
        ImGui::SameLine();
        ImGui::TextLinkOpenURL("MIT", GITHUB_LICENSE_URL);

        ImGui::TextUnformatted(tr("Author:"));
        ImGui::SameLine();
        ImGui::TextLinkOpenURL(GITHUB_OWNER_NAME, GITHUB_OWNER_URL);

        ImGui::TextUnformatted(version.c_str());
        ImGui::TextUnformatted(built.c_str());
        ImGui::TextUnformatted(tr("Git commit:"));
        ImGui::SameLine();
        ImGui::TextLinkOpenURL(APP_GIT_COMMIT, commitUrl.c_str());

        ImGui::EndChild();

        float okBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        ImGui::SetCursorPosX((ImGui::GetWindowSize().x - okBtnW) * 0.5f);
        if (ImGui::Button(tr("OK"), ImVec2(okBtnW, 0))) {
            close();
        }
        ImGui::EndPopup();
    }
}
