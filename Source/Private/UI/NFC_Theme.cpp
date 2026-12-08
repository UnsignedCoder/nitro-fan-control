#include "Public/UI/NFC_Theme.h"

#include "implot.h"

#include <windows.h>

#include <algorithm>
#include <string>

FNFC_Fonts FNFC_Theme::LoadFonts() {
    ImGuiIO& Io = ImGui::GetIO();
    FNFC_Fonts Fonts;

    // System fonts only (trusted files); ImGui 1.92+ rasterizes glyphs on demand at any size.
    wchar_t WindowsDirectory[MAX_PATH] = {};
    GetWindowsDirectoryW(WindowsDirectory, MAX_PATH);
    char FontDirectory[MAX_PATH * 3] = {};
    WideCharToMultiByte(CP_UTF8, 0, WindowsDirectory, -1, FontDirectory, sizeof(FontDirectory), nullptr, nullptr);
    const std::string FontPath = std::string(FontDirectory) + "\\Fonts\\";

    auto LoadFont = [&Io, &FontPath](const char* FileName) -> ImFont* {
        const std::string FullPath = FontPath + FileName;
        if (GetFileAttributesA(FullPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return nullptr;
        }
        ImFontConfig Config;
        Config.OversampleH = 2;
        return Io.Fonts->AddFontFromFileTTF(FullPath.c_str(), 16.0f, &Config);
    };
    Fonts.Regular = LoadFont("segoeui.ttf");
    Fonts.Semibold = LoadFont("seguisb.ttf");
    Fonts.Bold = LoadFont("segoeuib.ttf");
    if (!Fonts.Regular) {
        Fonts.Regular = Io.Fonts->AddFontDefaultVector();
    }
    if (!Fonts.Semibold) {
        Fonts.Semibold = Fonts.Regular;
    }
    if (!Fonts.Bold) {
        Fonts.Bold = Fonts.Semibold;
    }
    Io.FontDefault = Fonts.Regular;
    return Fonts;
}

void FNFC_Theme::ApplyStyle(float DpiScale) {
    ImGuiStyle& Style = ImGui::GetStyle();
    Style = ImGuiStyle();
    Style.FontSizeBase = 16.0f;
    Style.WindowPadding = ImVec2(22, 18);
    Style.FramePadding = ImVec2(12, 7);
    Style.ItemSpacing = ImVec2(10, 10);
    Style.ItemInnerSpacing = ImVec2(8, 6);
    Style.WindowRounding = 0.0f;
    Style.ChildRounding = 16.0f;
    Style.FrameRounding = 9.0f;
    Style.PopupRounding = 12.0f;
    Style.GrabRounding = 9.0f;
    Style.TabRounding = 9.0f;
    Style.ScrollbarRounding = 9.0f;
    Style.ScrollbarSize = 10.0f;
    Style.GrabMinSize = 14.0f;
    Style.WindowBorderSize = 0.0f;
    Style.ChildBorderSize = 1.0f;
    Style.FrameBorderSize = 0.0f;
    Style.PopupBorderSize = 1.0f;
    Style.ScaleAllSizes(DpiScale);
    Style.FontScaleDpi = DpiScale;

    ImVec4* Colors = Style.Colors;
    auto ToVec4 = [](ImU32 Color) { return ImGui::ColorConvertU32ToFloat4(Color); };
    Colors[ImGuiCol_Text] = ToVec4(NFC_Palette::Text);
    Colors[ImGuiCol_TextDisabled] = ToVec4(NFC_Palette::TextFaint);
    Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    Colors[ImGuiCol_ChildBg] = ToVec4(NFC_Palette::Card);
    Colors[ImGuiCol_PopupBg] = ToVec4(NFC_Palette::CardRaised);
    Colors[ImGuiCol_Border] = ToVec4(NFC_Palette::CardBorder);
    Colors[ImGuiCol_FrameBg] = ToVec4(NFC_Palette::Track);
    Colors[ImGuiCol_FrameBgHovered] = ToVec4(NFC_Palette::Rgb(0x2C3242));
    Colors[ImGuiCol_FrameBgActive] = ToVec4(NFC_Palette::Rgb(0x333A4D));
    Colors[ImGuiCol_Button] = ToVec4(NFC_Palette::Track);
    Colors[ImGuiCol_ButtonHovered] = ToVec4(NFC_Palette::Rgb(0x2E3546));
    Colors[ImGuiCol_ButtonActive] = ToVec4(NFC_Palette::Rgb(0x3A4256));
    Colors[ImGuiCol_Header] = ToVec4(NFC_Palette::Rgb(0x2A3040));
    Colors[ImGuiCol_HeaderHovered] = ToVec4(NFC_Palette::Rgb(0x323949));
    Colors[ImGuiCol_HeaderActive] = ToVec4(NFC_Palette::Rgb(0x3A4256));
    Colors[ImGuiCol_SliderGrab] = ToVec4(NFC_Palette::AccentRed);
    Colors[ImGuiCol_SliderGrabActive] = ToVec4(NFC_Palette::AccentOrange);
    Colors[ImGuiCol_CheckMark] = ToVec4(NFC_Palette::AccentRed);
    Colors[ImGuiCol_Separator] = ToVec4(NFC_Palette::CardBorder);
    Colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    Colors[ImGuiCol_ScrollbarGrab] = ToVec4(NFC_Palette::Track);
    Colors[ImGuiCol_ScrollbarGrabHovered] = ToVec4(NFC_Palette::Rgb(0x343B4C));
    Colors[ImGuiCol_ScrollbarGrabActive] = ToVec4(NFC_Palette::Rgb(0x3E465A));
    Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.02f, 0.03f, 0.65f);
    Colors[ImGuiCol_NavCursor] = ToVec4(NFC_Palette::AccentOrange);

    ImPlotStyle& PlotStyle = ImPlot::GetStyle();
    PlotStyle.PlotBorderSize = 0.0f;
    PlotStyle.MinorAlpha = 0.0f;
    PlotStyle.PlotPadding = ImVec2(6 * DpiScale, 6 * DpiScale);
    PlotStyle.LabelPadding = ImVec2(4 * DpiScale, 4 * DpiScale);
    PlotStyle.LegendPadding = ImVec2(8 * DpiScale, 6 * DpiScale);
    PlotStyle.LegendInnerPadding = ImVec2(6 * DpiScale, 2 * DpiScale);
    PlotStyle.Colors[ImPlotCol_FrameBg] = ImVec4(0, 0, 0, 0);
    PlotStyle.Colors[ImPlotCol_PlotBg] = ToVec4(NFC_Palette::Rgb(0x0F1219));
    PlotStyle.Colors[ImPlotCol_PlotBorder] = ImVec4(0, 0, 0, 0);
    PlotStyle.Colors[ImPlotCol_LegendBg] = ToVec4(NFC_Palette::Rgb(0x141821, 0.85f));
    PlotStyle.Colors[ImPlotCol_LegendBorder] = ImVec4(0, 0, 0, 0);
    PlotStyle.Colors[ImPlotCol_AxisText] = ToVec4(NFC_Palette::TextDim);
    PlotStyle.Colors[ImPlotCol_AxisGrid] = ToVec4(NFC_Palette::Rgb(0x1E2330));
    PlotStyle.Colors[ImPlotCol_AxisTick] = ImVec4(0, 0, 0, 0);
    PlotStyle.Colors[ImPlotCol_InlayText] = ToVec4(NFC_Palette::Text);
    PlotStyle.Colors[ImPlotCol_Crosshairs] = ToVec4(NFC_Palette::TextDim);
}

ImU32 FNFC_Theme::TemperatureColor(float Celsius) {
    // Stops chosen around this laptop's behavior: idle ~45, gaming ~75-85, throttling ~95+.
    if (Celsius < 50.0f) {
        return LerpColor(NFC_Palette::Cool, NFC_Palette::Good, (Celsius - 35.0f) / 15.0f);
    }
    if (Celsius < 70.0f) {
        return LerpColor(NFC_Palette::Good, NFC_Palette::Warm, (Celsius - 50.0f) / 20.0f);
    }
    return LerpColor(NFC_Palette::Warm, NFC_Palette::Hot, (Celsius - 70.0f) / 18.0f);
}

ImU32 FNFC_Theme::LerpColor(ImU32 From, ImU32 To, float Alpha) {
    Alpha = std::clamp(Alpha, 0.0f, 1.0f);
    const ImVec4 A = ImGui::ColorConvertU32ToFloat4(From);
    const ImVec4 B = ImGui::ColorConvertU32ToFloat4(To);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(A.x + (B.x - A.x) * Alpha, A.y + (B.y - A.y) * Alpha,
                                                 A.z + (B.z - A.z) * Alpha, A.w + (B.w - A.w) * Alpha));
}

ImU32 FNFC_Theme::WithAlpha(ImU32 Color, float Opacity) {
    return (Color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(Opacity, 0.0f, 1.0f) * 255.0f) << IM_COL32_A_SHIFT);
}
