#include "ui/theme.h"
#include "imgui.h"

void style() {
    ImGui::StyleColorsLight();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.0f;
    st.ChildRounding = 0.0f;
    st.FrameRounding = 0.0f;
    st.PopupRounding = 0.0f;
    st.ScrollbarRounding = 0.0f;
    st.GrabRounding = 0.0f;
    st.TabRounding = 0.0f;
    st.WindowBorderSize = 0.0f;
    st.ChildBorderSize = 1.0f;
    st.FrameBorderSize = 1.0f;
    st.TabBorderSize = 1.0f;
    st.FramePadding = ImVec2(8.0f, 3.0f);
    st.ItemSpacing = ImVec2(8.0f, 5.0f);
    st.WindowPadding = ImVec2(8.0f, 8.0f);

    auto c = [](int r, int g, int b, int a = 255) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f); };
    ImVec4* col = st.Colors;
    col[ImGuiCol_Text] = c(0, 0, 0);
    col[ImGuiCol_TextDisabled] = c(109, 109, 109);
    col[ImGuiCol_WindowBg] = c(240, 240, 240);
    col[ImGuiCol_ChildBg] = c(255, 255, 255);
    col[ImGuiCol_PopupBg] = c(250, 250, 250);
    col[ImGuiCol_Border] = c(173, 173, 173);
    col[ImGuiCol_FrameBg] = c(255, 255, 255);
    col[ImGuiCol_FrameBgHovered] = c(229, 241, 251);
    col[ImGuiCol_FrameBgActive] = c(204, 228, 247);
    col[ImGuiCol_TitleBg] = c(240, 240, 240);
    col[ImGuiCol_TitleBgActive] = c(240, 240, 240);
    col[ImGuiCol_MenuBarBg] = c(240, 240, 240);
    col[ImGuiCol_ScrollbarBg] = c(240, 240, 240);
    col[ImGuiCol_ScrollbarGrab] = c(205, 205, 205);
    col[ImGuiCol_ScrollbarGrabHovered] = c(166, 166, 166);
    col[ImGuiCol_ScrollbarGrabActive] = c(96, 96, 96);
    col[ImGuiCol_CheckMark] = c(0, 0, 0);
    col[ImGuiCol_SliderGrab] = c(173, 173, 173);
    col[ImGuiCol_SliderGrabActive] = c(120, 120, 120);
    col[ImGuiCol_Button] = c(225, 225, 225);
    col[ImGuiCol_ButtonHovered] = c(229, 241, 251);
    col[ImGuiCol_ButtonActive] = c(204, 228, 247);
    col[ImGuiCol_Header] = c(204, 232, 255);
    col[ImGuiCol_HeaderHovered] = c(229, 241, 251);
    col[ImGuiCol_HeaderActive] = c(204, 228, 247);
    col[ImGuiCol_Separator] = c(173, 173, 173);
    col[ImGuiCol_Tab] = c(236, 236, 236);
    col[ImGuiCol_TabHovered] = c(229, 241, 251);
    col[ImGuiCol_TabSelected] = c(255, 255, 255);
    col[ImGuiCol_TabDimmed] = c(236, 236, 236);
    col[ImGuiCol_TabDimmedSelected] = c(255, 255, 255);
    col[ImGuiCol_TableHeaderBg] = c(240, 240, 240);
    col[ImGuiCol_TableBorderStrong] = c(160, 160, 160);
    col[ImGuiCol_TableBorderLight] = c(215, 215, 215);
    col[ImGuiCol_TableRowBg] = c(255, 255, 255);
    col[ImGuiCol_TableRowBgAlt] = c(246, 246, 246);
    col[ImGuiCol_TextSelectedBg] = c(0, 120, 215, 90);
}
