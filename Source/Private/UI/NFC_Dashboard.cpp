#define IMGUI_DEFINE_MATH_OPERATORS
#include "Public/UI/NFC_Dashboard.h"

#include "Public/Core/NFC_Logging.h"

#include "imgui_internal.h"
#include "implot.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
    /** Temperature axis range of the curve editor and gauges, in °C. */
    constexpr float AxisMinCelsius = 20.0f;
    constexpr float AxisMaxCelsius = 105.0f;

    /** Visual spin per measured RPM. Far below real speed so 5 blades never strobe at 60 fps. */
    constexpr float GlyphRevolutionsPerRpm = 1.0f / 2400.0f;

    /** Seconds a toast stays on screen. */
    constexpr double ToastLifetimeSeconds = 6.0;

    /** Idle time after the last edit before settings are written to disk. */
    constexpr double PersistDelaySeconds = 0.6;

    /** Frame-rate independent exponential smoothing factor. */
    float SmoothingAlpha(float DeltaTime, float Speed) {
        return 1.0f - std::exp(-DeltaTime * Speed);
    }

    /** "5660" -> "5,660". */
    void FormatThousands(int Value, char* OutBuffer, size_t BufferSize) {
        if (Value >= 1000) {
            snprintf(OutBuffer, BufferSize, "%d,%03d", Value / 1000, Value % 1000);
        } else {
            snprintf(OutBuffer, BufferSize, "%d", Value);
        }
    }

    /** ImPlot tick formatter for the history axis: seconds ago -> "-5 min" / "now". */
    int FormatSecondsAgo(double Value, char* Buffer, int Size, void*) {
        if (Value > -1.0) {
            return snprintf(Buffer, Size, "now");
        }
        return snprintf(Buffer, Size, "%.0f min", Value / 60.0);
    }
}

void FNFC_Dashboard::Initialize(const FNFC_Fonts& InFonts, float InScale) {
    Fonts = InFonts;
    Scale = InScale;
}

void FNFC_Dashboard::PushToast(const std::string& Text, ImU32 Color) {
    Toasts.push_back({Text, Color, ImGui::GetTime()});
    if (Toasts.size() > 4) {
        Toasts.erase(Toasts.begin());
    }
}

void FNFC_Dashboard::MarkSettingsChanged(FNFC_FanController& Controller) {
    Controller.ApplySettings(EditedSettings, false);
    bPersistPending = true;
    LastEditTime = ImGui::GetTime();
}

void FNFC_Dashboard::Draw(FNFC_FanController& Controller, const FNFC_DashboardContext& Context) {
    const FNFC_ControllerSnapshot State = Controller.GetSnapshot();
    const ImGuiIO& Io = ImGui::GetIO();
    const float S = Scale;

    // Follow external changes (tray menu) whenever the user isn't mid-edit.
    if (!bHasEditedSettings || (!bPersistPending && !ImGui::IsAnyItemActive())) {
        EditedSettings = Controller.GetSettings();
        bHasEditedSettings = true;
    }

    // --- Animation state ---
    for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
        const bool bValid = FanIndex == 0 ? State.bCpuValid : State.bGpuValid;
        const float Temperature = FanIndex == 0 ? State.Cpu.Celsius : State.Gpu.Celsius;
        if (bValid) {
            DisplayedTemperature[FanIndex] = DisplayedTemperature[FanIndex] <= 0.0f
                ? Temperature
                : DisplayedTemperature[FanIndex] + (Temperature - DisplayedTemperature[FanIndex]) * SmoothingAlpha(Io.DeltaTime, 5.0f);
        }
        const FNFC_FanState& Fan = State.Fans[FanIndex];
        const float Duty = Fan.AppliedPercent >= 0.0f ? Fan.AppliedPercent : std::clamp(Fan.Rpm / 70.0f, 0.0f, 100.0f);
        DisplayedDuty[FanIndex] += (Duty - DisplayedDuty[FanIndex]) * SmoothingAlpha(Io.DeltaTime, 6.0f);
        FanRotation[FanIndex] = std::fmod(FanRotation[FanIndex] + Io.DeltaTime * Fan.Rpm * GlyphRevolutionsPerRpm * 2.0f * IM_PI, 2.0f * IM_PI);
    }

    // --- Backdrop: vertical graphite gradient with faint red and cyan glows ---
    ImDrawList* Backdrop = ImGui::GetBackgroundDrawList();
    Backdrop->AddRectFilledMultiColor(ImVec2(0, 0), Io.DisplaySize, NFC_Palette::BackgroundTop, NFC_Palette::BackgroundTop,
                                      NFC_Palette::BackgroundBottom, NFC_Palette::BackgroundBottom);
    for (int Ring = 0; Ring < 14; ++Ring) {
        const float Fraction = 1.0f - Ring / 14.0f;
        Backdrop->AddCircleFilled(ImVec2(Io.DisplaySize.x * 0.12f, -80 * S), 640 * S * Fraction, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.010f), 96);
        Backdrop->AddCircleFilled(ImVec2(Io.DisplaySize.x * 0.95f, Io.DisplaySize.y + 60 * S), 520 * S * Fraction, FNFC_Theme::WithAlpha(NFC_Palette::Cool, 0.007f), 96);
    }

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(Io.DisplaySize);
    ImGui::Begin("##Root", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    DrawHeader(Controller, State, Context);

    // --- Responsive layout: rows share the height, each with a floor; the window scrolls below that ---
    const ImGuiStyle& Style = ImGui::GetStyle();
    const ImVec2 Available = ImGui::GetContentRegionAvail();
    const float Gap = Style.ItemSpacing.y * 1.4f;
    // Child borders and the last row's item spacing aren't in Available; leave room so no scrollbar appears.
    const float Remaining = Available.y - Gap * 2.0f - Style.ItemSpacing.y * 2.0f - 4 * S;
    // Preferred shares first; if the editor would get squeezed, take the deficit from the
    // history and then the cards, down to their floors. Below that the window scrolls.
    float CardsHeight = std::clamp(Remaining * 0.29f, 165 * S, 230 * S);
    float HistoryHeight = std::clamp(Remaining * 0.25f, 120 * S, 260 * S);
    const float MinEditorHeight = 270 * S;
    float Deficit = MinEditorHeight - (Remaining - CardsHeight - HistoryHeight);
    if (Deficit > 0.0f) {
        const float FromHistory = std::min(Deficit, HistoryHeight - 120 * S);
        HistoryHeight -= FromHistory;
        Deficit -= FromHistory;
        CardsHeight -= std::min(Deficit, CardsHeight - 165 * S);
    }
    const float EditorHeight = std::max(Remaining - CardsHeight - HistoryHeight, MinEditorHeight);
    const float CardWidth = (Available.x - Style.ItemSpacing.x * 1.4f) * 0.5f;
    const float TuningWidth = std::clamp(Available.x * 0.30f, 300 * S, 380 * S);

    DrawSensorCard(ENFC_FanId::Cpu, State, ImVec2(CardWidth, CardsHeight));
    ImGui::SameLine(0, Style.ItemSpacing.x * 1.4f);
    DrawSensorCard(ENFC_FanId::Gpu, State, ImVec2(CardWidth, CardsHeight));
    ImGui::Dummy(ImVec2(0, Gap - Style.ItemSpacing.y));

    DrawCurveEditor(Controller, State, ImVec2(Available.x - TuningWidth - Style.ItemSpacing.x * 1.4f, EditorHeight));
    ImGui::SameLine(0, Style.ItemSpacing.x * 1.4f);
    DrawTuningPanel(Controller, State, Context, ImVec2(TuningWidth, EditorHeight));
    ImGui::Dummy(ImVec2(0, Gap - Style.ItemSpacing.y));

    DrawHistory(Controller, ImVec2(Available.x, HistoryHeight));

    ImGui::End();
    DrawOverlays();

    // Debounced save: slider drags and curve edits apply live, but hit the disk once they settle.
    if (bPersistPending && !ImGui::IsAnyItemActive() && ImGui::GetTime() - LastEditTime > PersistDelaySeconds) {
        Controller.ApplySettings(EditedSettings, true);
        bPersistPending = false;
    }
}

void FNFC_Dashboard::DrawHeader(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const FNFC_DashboardContext& Context) {
    const float S = Scale;
    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    const ImVec2 Origin = ImGui::GetCursorScreenPos();
    const float Width = ImGui::GetContentRegionAvail().x;

    // --- Logo and title ---
    const float LogoSpin = (FanRotation[0] + FanRotation[1]) * 0.5f;
    DrawList->AddCircleFilled(Origin + ImVec2(22 * S, 24 * S), 23 * S, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.12f), 48);
    DrawFanGlyph(DrawList, Origin + ImVec2(22 * S, 24 * S), 17 * S, LogoSpin, NFC_Palette::AccentRed);
    const float TitleSize = 23 * S;
    DrawList->AddText(Fonts.Bold, TitleSize, Origin + ImVec2(56 * S, 4 * S), NFC_Palette::Text, "NITRO");
    const float NitroWidth = Fonts.Bold->CalcTextSizeA(TitleSize, FLT_MAX, 0.0f, "NITRO").x;
    DrawList->AddText(Fonts.Semibold, TitleSize, Origin + ImVec2(56 * S + NitroWidth + 7 * S, 4 * S), NFC_Palette::TextDim, "FAN CONTROL");
    DrawList->AddText(Fonts.Regular, 13.5f * S, Origin + ImVec2(57 * S, 33 * S), NFC_Palette::TextFaint, "Acer Nitro AN515-57  \xC2\xB7  custom fan curves");

    // --- Mode switch ---
    const float ModeWidth = 330 * S;
    ImGui::SetCursorScreenPos(Origin + ImVec2(Width - ModeWidth, 5 * S));
    static const char* const ModeLabels[] = {"Auto", "Custom", "Max"};
    static const ImU32 ModeColors[] = {NFC_Palette::Rgb(0x465066), NFC_Palette::AccentRed, NFC_Palette::AccentOrange};
    // Sets both fans at once; when they differ (set per fan in the curve editor) nothing is highlighted.
    ENFC_FanMode SharedMode = ENFC_FanMode::Curve;
    const bool bSharedMode = EditedSettings.GetSharedMode(SharedMode);
    int Mode = bSharedMode ? static_cast<int>(SharedMode) : -1;
    ImGui::BeginDisabled(!State.bEcAvailable);
    if (SegmentedControl("##Mode", ModeLabels, 3, Mode, ModeHighlight, ModeWidth, ModeColors)) {
        EditedSettings.SetAllFanModes(static_cast<ENFC_FanMode>(Mode));
        Controller.ApplySettings(EditedSettings, true);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetItemTooltip("Sets both fans. Each fan can also have its own mode in the curve editor.\n\n"
                              "Auto: Acer's own fan curve\nCustom: your curves below\nMax: fans at 100%%");
    }

    // --- Status chips ---
    ImGui::SetCursorScreenPos(Origin + ImVec2(0, 62 * S));
    float ChipX = Origin.x;
    const float ChipY = Origin.y + 62 * S;
    const float ChipHeight = 28 * S;
    const float Pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 4.0f);
    auto DrawChip = [&](const char* Text, ImU32 Color, bool bPulse) {
        const float TextWidth = Fonts.Semibold->CalcTextSizeA(13 * S, FLT_MAX, 0.0f, Text).x;
        const ImVec2 Min(ChipX, ChipY);
        const ImVec2 Max(ChipX + TextWidth + 36 * S, ChipY + ChipHeight);
        DrawList->AddRectFilled(Min, Max, FNFC_Theme::WithAlpha(Color, bPulse ? 0.12f + 0.10f * Pulse : 0.12f), ChipHeight * 0.5f);
        DrawList->AddRect(Min, Max, FNFC_Theme::WithAlpha(Color, 0.35f), ChipHeight * 0.5f, 1.0f * S);
        DrawList->AddCircleFilled(ImVec2(Min.x + 14 * S, Min.y + ChipHeight * 0.5f), 4 * S, Color, 16);
        DrawList->AddText(Fonts.Semibold, 13 * S, ImVec2(Min.x + 25 * S, Min.y + (ChipHeight - 13 * S) * 0.5f - 1 * S), FNFC_Theme::LerpColor(Color, NFC_Palette::Text, 0.55f), Text);
        ChipX = Max.x + 8 * S;
    };

    if (!State.bEcAvailable) {
        DrawChip(State.bDriverInstalled ? "Embedded controller unreachable" : "PawnIO driver not installed", NFC_Palette::Hot, true);
        ImGui::SetCursorScreenPos(ImVec2(ChipX, ChipY + 1 * S));
        if (ImGui::SmallButton(State.bDriverInstalled ? "Open log" : "Get PawnIO")) {
            if (State.bDriverInstalled) {
                bOpenLogPopup = true;
            } else {
                ShellExecuteW(nullptr, L"open", L"https://pawnio.eu", nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        ChipX = ImGui::GetItemRectMax().x + 8 * S;
    } else if (State.bFailsafeActive) {
        char Text[160];
        snprintf(Text, sizeof(Text), "%s  \xC2\xB7  %s at 100%%", State.FailsafeReason.c_str(), State.GetForcedFansLabel());
        DrawChip(Text, NFC_Palette::Hot, true);
    } else if (State.Fans[0].Mode == State.Fans[1].Mode) {
        switch (State.Fans[0].Mode) {
            case ENFC_FanMode::Auto:  DrawChip("Acer automatic control", NFC_Palette::TextDim, false);     break;
            case ENFC_FanMode::Curve: DrawChip("Custom curve active", NFC_Palette::Good, false);            break;
            case ENFC_FanMode::Max:   DrawChip("Maximum cooling", NFC_Palette::AccentOrange, false);        break;
        }
    } else {
        static const char* const ShortModeNames[] = {"Acer auto", "custom curve", "max"};
        char Text[96];
        snprintf(Text, sizeof(Text), "CPU fan: %s  \xC2\xB7  GPU fan: %s",
                 ShortModeNames[static_cast<int>(State.Fans[0].Mode)], ShortModeNames[static_cast<int>(State.Fans[1].Mode)]);
        DrawChip(Text, NFC_Palette::Good, false);
    }
    if (Context.bNitroSenseServiceRunning && State.bEcAvailable) {
        DrawChip("NitroSense service running", NFC_Palette::Warm, false);
        ImGui::SetCursorScreenPos(ImVec2(ChipX - 2 * S, ChipY + 3 * S));
        if (ImGui::SmallButton("Stop it")) {
            OnStopNitroSenseRequested.Broadcast();
        }
        ImGui::SetItemTooltip("Acer's Predator/NitroSense service (PSSvc) can switch the fans back to\nAcer's mode. This app re-applies your settings when that happens,\nbut stopping the service avoids the tug-of-war. It starts again on reboot\nor when you open NitroSense.");
    }

    char EcText[64];
    if (State.UnlockRegisterValue >= 0) {
        snprintf(EcText, sizeof(EcText), "EC 0x03 = 0x%02X   \xC2\xB7   tick %llu", State.UnlockRegisterValue, static_cast<unsigned long long>(State.TickCount));
    } else {
        snprintf(EcText, sizeof(EcText), "EC not available");
    }
    const float EcTextWidth = Fonts.Regular->CalcTextSizeA(12.5f * S, FLT_MAX, 0.0f, EcText).x;
    DrawList->AddText(Fonts.Regular, 12.5f * S, ImVec2(Origin.x + Width - EcTextWidth, ChipY + 7 * S), NFC_Palette::TextFaint, EcText);

    ImGui::SetCursorScreenPos(Origin + ImVec2(0, 62 * S + ChipHeight + 14 * S));
}

void FNFC_Dashboard::DrawSensorCard(ENFC_FanId FanId, const FNFC_ControllerSnapshot& State, const ImVec2& Size) {
    const float S = Scale;
    const int FanIndex = static_cast<int>(FanId);
    const bool bCpu = FanId == ENFC_FanId::Cpu;
    const bool bValid = bCpu ? State.bCpuValid : State.bGpuValid;
    const FNFC_TemperatureReading& Reading = bCpu ? State.Cpu : State.Gpu;
    const FNFC_FanState& Fan = State.Fans[FanIndex];
    const float Temperature = DisplayedTemperature[FanIndex];
    const ImU32 TemperatureColor = bValid ? FNFC_Theme::TemperatureColor(Temperature) : NFC_Palette::TextFaint;

    ImGui::BeginChild(bCpu ? "##CpuCard" : "##GpuCard", Size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    const ImVec2 CardPos = ImGui::GetWindowPos();
    const ImVec2 CardSize = ImGui::GetWindowSize();

    // --- Ring gauge: 270° sweep, colored along the temperature ramp up to the current value ---
    const float Radius = std::min(CardSize.y * 0.34f, 74 * S);
    const float Thickness = 11 * S;
    const ImVec2 Center(CardPos.x + 26 * S + Radius + Thickness, CardPos.y + CardSize.y * 0.53f);
    const float StartAngle = IM_PI * 0.75f;
    const float EndAngle = IM_PI * 2.25f;
    const float Fraction = bValid ? std::clamp((Temperature - AxisMinCelsius) / (100.0f - AxisMinCelsius), 0.0f, 1.0f) : 0.0f;

    DrawList->AddCircleFilled(Center, Radius * 0.86f, FNFC_Theme::WithAlpha(TemperatureColor, 0.045f), 64);
    DrawList->AddCircleFilled(Center, Radius * 0.66f, FNFC_Theme::WithAlpha(TemperatureColor, 0.05f), 64);
    for (int Tick = 0; Tick <= 8; ++Tick) {
        const float Angle = StartAngle + (EndAngle - StartAngle) * Tick / 8.0f;
        const ImVec2 Direction(std::cos(Angle), std::sin(Angle));
        DrawList->AddLine(Center + Direction * (Radius + Thickness * 0.9f), Center + Direction * (Radius + Thickness * 0.9f + 4 * S), NFC_Palette::TextFaint, 1.2f * S);
    }
    DrawList->PathArcTo(Center, Radius, StartAngle, EndAngle, 72);
    DrawList->PathStroke(NFC_Palette::Track, Thickness);
    DrawList->AddCircleFilled(Center + ImVec2(std::cos(StartAngle), std::sin(StartAngle)) * Radius, Thickness * 0.5f, NFC_Palette::Track, 20);
    DrawList->AddCircleFilled(Center + ImVec2(std::cos(EndAngle), std::sin(EndAngle)) * Radius, Thickness * 0.5f, NFC_Palette::Track, 20);
    if (Fraction > 0.0f) {
        const int Segments = std::max(2, static_cast<int>(Fraction * 64));
        for (int Pass = 0; Pass < 2; ++Pass) {
            // Pass 0 is a wide translucent glow, pass 1 the crisp arc on top.
            const float PassThickness = Pass == 0 ? Thickness * 2.4f : Thickness;
            const float PassAlpha = Pass == 0 ? 0.10f : 1.0f;
            for (int Segment = 0; Segment < Segments; ++Segment) {
                const float SegmentStart = StartAngle + (EndAngle - StartAngle) * Fraction * Segment / Segments;
                const float SegmentEnd = StartAngle + (EndAngle - StartAngle) * Fraction * (Segment + 1) / Segments + 0.01f;
                const float SegmentCelsius = AxisMinCelsius + (100.0f - AxisMinCelsius) * Fraction * (Segment + 0.5f) / Segments;
                DrawList->PathArcTo(Center, Radius, SegmentStart, SegmentEnd, 3);
                DrawList->PathStroke(FNFC_Theme::WithAlpha(FNFC_Theme::TemperatureColor(SegmentCelsius), PassAlpha), PassThickness);
            }
        }
        DrawList->AddCircleFilled(Center + ImVec2(std::cos(StartAngle), std::sin(StartAngle)) * Radius, Thickness * 0.5f, FNFC_Theme::TemperatureColor(AxisMinCelsius), 20);
        const float KnobAngle = StartAngle + (EndAngle - StartAngle) * Fraction;
        const ImVec2 Knob = Center + ImVec2(std::cos(KnobAngle), std::sin(KnobAngle)) * Radius;
        DrawList->AddCircleFilled(Knob, Thickness * 0.95f, FNFC_Theme::WithAlpha(TemperatureColor, 0.25f), 24);
        DrawList->AddCircleFilled(Knob, Thickness * 0.62f, NFC_Palette::Text, 24);
        DrawList->AddCircle(Knob, Thickness * 0.62f, TemperatureColor, 24, 2.5f * S);
    }

    char TemperatureText[16];
    if (bValid) {
        snprintf(TemperatureText, sizeof(TemperatureText), "%.0f\xC2\xB0", Temperature);
    } else {
        snprintf(TemperatureText, sizeof(TemperatureText), "--");
    }
    const float BigSize = 40 * S;
    const ImVec2 BigExtent = Fonts.Bold->CalcTextSizeA(BigSize, FLT_MAX, 0.0f, TemperatureText);
    DrawList->AddText(Fonts.Bold, BigSize, Center - ImVec2(BigExtent.x * 0.5f - 4 * S, BigExtent.y * 0.62f), NFC_Palette::Text, TemperatureText);
    const char* ChipLabel = bCpu ? "CPU" : "GPU";
    const ImVec2 LabelExtent = Fonts.Semibold->CalcTextSizeA(12.5f * S, FLT_MAX, 0.0f, ChipLabel);
    DrawList->AddText(Fonts.Semibold, 12.5f * S, Center + ImVec2(-LabelExtent.x * 0.5f, BigExtent.y * 0.36f), TemperatureColor, ChipLabel);

    // --- Right column: title, fan speed, duty bar ---
    const float ColumnLeft = Center.x + Radius + Thickness + 30 * S;
    const float ColumnRight = CardPos.x + CardSize.x - 22 * S;
    float Y = CardPos.y + 20 * S;

    DrawList->AddText(Fonts.Semibold, 16 * S, ImVec2(ColumnLeft, Y), NFC_Palette::Text, bCpu ? "Processor" : "Graphics");
    const float TitleWidth = Fonts.Semibold->CalcTextSizeA(16 * S, FLT_MAX, 0.0f, bCpu ? "Processor" : "Graphics").x;
    std::string SensorText = bCpu ? State.CpuSensorName : State.GpuSensorName;
    if (SensorText.empty()) {
        SensorText = "no sensor";
    }
    if (bValid && Reading.PeakCelsius > 0.0f) {
        char PeakText[32];
        snprintf(PeakText, sizeof(PeakText), "  \xC2\xB7  peak %.0f\xC2\xB0", Reading.GetPeakCelsius());
        SensorText += PeakText;
    }
    if (bValid && Reading.ThrottleCelsius > 0.0f) {
        char ThrottleText[48];
        snprintf(ThrottleText, sizeof(ThrottleText), "  \xC2\xB7  throttles at %.0f\xC2\xB0", Reading.ThrottleCelsius);
        SensorText += ThrottleText;
    }
    DrawList->AddText(Fonts.Regular, 12.5f * S, ImVec2(ColumnLeft + TitleWidth + 8 * S, Y + 2.5f * S), NFC_Palette::TextFaint, SensorText.c_str());
    if (bValid && Reading.bThermalThrottling) {
        const char* Badge = "THROTTLING";
        const float BadgeWidth = Fonts.Bold->CalcTextSizeA(11 * S, FLT_MAX, 0.0f, Badge).x + 18 * S;
        const float Pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
        DrawList->AddRectFilled(ImVec2(ColumnRight - BadgeWidth, Y), ImVec2(ColumnRight, Y + 20 * S), FNFC_Theme::WithAlpha(NFC_Palette::Hot, 0.25f + 0.25f * Pulse), 10 * S);
        DrawList->AddText(Fonts.Bold, 11 * S, ImVec2(ColumnRight - BadgeWidth + 9 * S, Y + 3.5f * S), NFC_Palette::Text, Badge);
    }

    Y += 34 * S;
    const ImU32 FanColor = Fan.Rpm > 0 ? FNFC_Theme::LerpColor(NFC_Palette::TextDim, NFC_Palette::AccentOrange, DisplayedDuty[FanIndex] / 100.0f) : NFC_Palette::TextFaint;
    DrawList->AddCircleFilled(ImVec2(ColumnLeft + 20 * S, Y + 20 * S), 22 * S, NFC_Palette::CardRaised, 40);
    DrawFanGlyph(DrawList, ImVec2(ColumnLeft + 20 * S, Y + 20 * S), 17 * S, FanRotation[FanIndex], FanColor);
    char RpmText[24];
    if (Fan.bRpmValid) {
        FormatThousands(Fan.Rpm, RpmText, sizeof(RpmText));
    } else {
        snprintf(RpmText, sizeof(RpmText), "--");
    }
    DrawList->AddText(Fonts.Bold, 31 * S, ImVec2(ColumnLeft + 54 * S, Y), NFC_Palette::Text, RpmText);
    const float RpmWidth = Fonts.Bold->CalcTextSizeA(31 * S, FLT_MAX, 0.0f, RpmText).x;
    DrawList->AddText(Fonts.Semibold, 13.5f * S, ImVec2(ColumnLeft + 54 * S + RpmWidth + 6 * S, Y + 14 * S), NFC_Palette::TextDim, "RPM");

    Y += 56 * S;
    const bool bManual = Fan.AppliedPercent >= 0.0f;
    DrawList->AddText(Fonts.Regular, 13 * S, ImVec2(ColumnLeft, Y), NFC_Palette::TextDim, bManual ? "Fan duty" : "Fan speed (estimated)");
    char DutyText[16];
    snprintf(DutyText, sizeof(DutyText), "%.0f%%", DisplayedDuty[FanIndex]);
    const float DutyWidth = Fonts.Semibold->CalcTextSizeA(13.5f * S, FLT_MAX, 0.0f, DutyText).x;
    DrawList->AddText(Fonts.Semibold, 13.5f * S, ImVec2(ColumnRight - DutyWidth, Y - 0.5f * S), NFC_Palette::Text, DutyText);
    Y += 22 * S;
    const float BarHeight = 8 * S;
    DrawList->AddRectFilled(ImVec2(ColumnLeft, Y), ImVec2(ColumnRight, Y + BarHeight), NFC_Palette::Track, BarHeight * 0.5f);
    const float FillWidth = (ColumnRight - ColumnLeft) * std::clamp(DisplayedDuty[FanIndex] / 100.0f, 0.0f, 1.0f);
    if (FillWidth > BarHeight) {
        const ImU32 FillColor = FNFC_Theme::LerpColor(NFC_Palette::AccentOrange, NFC_Palette::AccentRed, DisplayedDuty[FanIndex] / 100.0f);
        DrawList->AddRectFilled(ImVec2(ColumnLeft, Y - 3 * S), ImVec2(ColumnLeft + FillWidth, Y + BarHeight + 3 * S), FNFC_Theme::WithAlpha(FillColor, 0.12f), BarHeight);
        DrawList->AddRectFilled(ImVec2(ColumnLeft, Y), ImVec2(ColumnLeft + FillWidth, Y + BarHeight), FillColor, BarHeight * 0.5f);
    }
    if (bManual) {
        const float TargetX = ColumnLeft + (ColumnRight - ColumnLeft) * std::clamp(Fan.TargetPercent / 100.0f, 0.0f, 1.0f);
        DrawList->AddLine(ImVec2(TargetX, Y - 4 * S), ImVec2(TargetX, Y + BarHeight + 4 * S), FNFC_Theme::WithAlpha(NFC_Palette::Text, 0.75f), 2 * S);
    }

    Y += BarHeight + 12 * S;
    char Footer[96];
    static const char* const SourceNames[] = {"CPU", "GPU", "hottest chip"};
    if (Fan.bForcedMax) {
        snprintf(Footer, sizeof(Footer), "Safety override  \xC2\xB7  100%%");
    } else if (!bManual) {
        snprintf(Footer, sizeof(Footer), "Acer automatic control");
    } else if (Fan.Mode == ENFC_FanMode::Max) {
        snprintf(Footer, sizeof(Footer), "Max mode  \xC2\xB7  100%%");
    } else {
        snprintf(Footer, sizeof(Footer), "Follows %s at %.0f\xC2\xB0  \xC2\xB7  target %.0f%%",
                 SourceNames[static_cast<int>(EditedSettings.Fans[FanIndex].Source)], Fan.SourceTemperatureCelsius, Fan.TargetPercent);
    }
    if (Y + 14 * S < CardPos.y + CardSize.y - 8 * S) {
        DrawList->AddText(Fonts.Regular, 12.5f * S, ImVec2(ColumnLeft, Y), NFC_Palette::TextFaint, Footer);
    }

    ImGui::EndChild();
}

void FNFC_Dashboard::DrawCurveEditor(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const ImVec2& Size) {
    const float S = Scale;
    ImGui::BeginChild("##CurveEditor", Size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // --- Toolbar: title, fan tabs, presets ---
    ImGui::PushFont(Fonts.Semibold, 17.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Fan curve");
    ImGui::PopFont();
    ImGui::SameLine(0, 16 * S);
    static const char* const FanLabels[] = {"CPU fan", "GPU fan"};
    static const ImU32 FanColors[] = {NFC_Palette::AccentRed, NFC_Palette::AccentRed};
    SegmentedControl("##FanTab", FanLabels, 2, SelectedCurveFan, CurveTabHighlight, 210 * S, FanColors);

    const char* PresetNames[] = {"Silent", "Balanced", "Performance"};
    const char* UserPresetsLabel = "My presets      ";
    float PresetsWidth = ImGui::CalcTextSize(UserPresetsLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    for (const char* Name : PresetNames) {
        PresetsWidth += ImGui::CalcTextSize(Name).x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetStyle().ItemSpacing.x;
    }
    ImGui::SameLine((ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x) - PresetsWidth);
    for (int Preset = 0; Preset < 3; ++Preset) {
        if (Preset > 0) {
            ImGui::SameLine();
        }
        if (ImGui::Button(PresetNames[Preset])) {
            EditedSettings.Fans[SelectedCurveFan].Curve = FNFC_FanCurve::MakePreset(static_cast<ENFC_CurvePreset>(Preset), static_cast<ENFC_FanId>(SelectedCurveFan));
            MarkSettingsChanged(Controller);
        }
        ImGui::SetItemTooltip("Reshape the %s curve only", SelectedCurveFan == 0 ? "CPU fan" : "GPU fan");
    }

    // --- Saved user presets: whole fan setup (both curves and sources) by name ---
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.38f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.55f));
    if (ImGui::Button(UserPresetsLabel)) {
        ImGui::OpenPopup("##UserPresets");
    }
    ImGui::PopStyleColor(3);
    {
        // Drawn chevron: Segoe UI has no reliable down-triangle glyph.
        const ImVec2 ButtonMax = ImGui::GetItemRectMax();
        const ImVec2 Tip(ButtonMax.x - 16 * S, (ImGui::GetItemRectMin().y + ButtonMax.y) * 0.5f + 3 * S);
        ImGui::GetWindowDrawList()->AddTriangleFilled(Tip + ImVec2(-5 * S, -6 * S), Tip + ImVec2(5 * S, -6 * S), Tip, NFC_Palette::Text);
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(300 * S, 0), ImVec2(420 * S, 520 * S));
    if (ImGui::BeginPopup("##UserPresets")) {
        auto CurvesMatch = [this](const FNFC_UserPreset& Preset) {
            for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
                const FNFC_FanSettings& Saved = Preset.Fans[FanIndex];
                const FNFC_FanSettings& Current = EditedSettings.Fans[FanIndex];
                if (Saved.Source != Current.Source || Saved.Curve.Points.size() != Current.Curve.Points.size()) {
                    return false;
                }
                for (size_t PointIndex = 0; PointIndex < Saved.Curve.Points.size(); ++PointIndex) {
                    if (std::abs(Saved.Curve.Points[PointIndex].TemperatureCelsius - Current.Curve.Points[PointIndex].TemperatureCelsius) > 0.05f
                        || std::abs(Saved.Curve.Points[PointIndex].FanPercent - Current.Curve.Points[PointIndex].FanPercent) > 0.05f) {
                        return false;
                    }
                }
            }
            return true;
        };

        ImGui::PushFont(Fonts.Semibold, 15.0f);
        ImGui::TextUnformatted("My presets");
        ImGui::PopFont();
        ImGui::TextDisabled("Each preset stores both fan curves and what they follow.");
        ImGui::Separator();

        std::vector<FNFC_UserPreset>& Presets = EditedSettings.UserPresets;
        int DeleteIndex = -1;
        if (Presets.empty()) {
            ImGui::TextDisabled("No saved presets yet.");
        }
        for (int Index = 0; Index < static_cast<int>(Presets.size()); ++Index) {
            ImGui::PushID(Index);
            const bool bActive = CurvesMatch(Presets[Index]);
            const float DeleteWidth = ImGui::GetFrameHeight();
            ImGui::PushStyleColor(ImGuiCol_Text, bActive ? NFC_Palette::Good : NFC_Palette::Text);
            char RowLabel[64];
            snprintf(RowLabel, sizeof(RowLabel), "      %s", Presets[Index].Name.c_str());
            if (ImGui::Selectable(RowLabel, false, ImGuiSelectableFlags_None, ImVec2(ImGui::GetContentRegionAvail().x - DeleteWidth - 6 * S, 0))) {
                EditedSettings.Fans = Presets[Index].Fans;
                MarkSettingsChanged(Controller);
                PushToast("Loaded preset \"" + Presets[Index].Name + "\"", NFC_Palette::Good);
            }

            // Segoe UI has no check glyph, so the active marker is drawn as two strokes.
            if (bActive) {
                const ImVec2 RowMin = ImGui::GetItemRectMin();
                const float MidY = RowMin.y + ImGui::GetItemRectSize().y * 0.5f;
                const ImVec2 Check[3] = {
                    ImVec2(RowMin.x + 2 * S, MidY),
                    ImVec2(RowMin.x + 5 * S, MidY + 3 * S),
                    ImVec2(RowMin.x + 11 * S, MidY - 3.5f * S)
                };
                ImGui::GetWindowDrawList()->AddPolyline(Check, 3, ImGui::GetColorU32(NFC_Palette::Good), 1.8f * S);
            }
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("Load this preset into both fans");
            ImGui::SameLine();
            if (ImGui::SmallButton("\xC3\x97")) {
                DeleteIndex = Index;
            }
            ImGui::SetItemTooltip("Delete \"%s\"", Presets[Index].Name.c_str());
            ImGui::PopID();
        }
        if (DeleteIndex >= 0) {
            PushToast("Deleted preset \"" + Presets[DeleteIndex].Name + "\"", NFC_Palette::TextDim);
            Presets.erase(Presets.begin() + DeleteIndex);
            MarkSettingsChanged(Controller);
        }

        ImGui::Separator();
        ImGui::TextDisabled("Save the current curves as");
        ImGui::SetNextItemWidth(-1);
        const bool bSubmitted = ImGui::InputTextWithHint("##PresetName", "e.g. Gaming, Quiet night", PresetNameBuffer,
                                                         FNFC_UserPreset::MaxNameLength + 1, ImGuiInputTextFlags_EnterReturnsTrue);
        // Names are stored on one settings line split by ';', so strip separators and control characters.
        std::string Name;
        for (const char* Character = PresetNameBuffer; *Character; ++Character) {
            if (*Character != ';' && static_cast<unsigned char>(*Character) >= 0x20) {
                Name += *Character;
            }
        }
        while (!Name.empty() && Name.back() == ' ') {
            Name.pop_back();
        }
        const auto Existing = std::find_if(Presets.begin(), Presets.end(), [&Name](const FNFC_UserPreset& Preset) { return Preset.Name == Name; });
        const bool bCanSave = !Name.empty() && (Existing != Presets.end() || Presets.size() < FNFC_UserPreset::MaxPresets);
        ImGui::BeginDisabled(!bCanSave);
        const bool bSaveClicked = ImGui::Button(Existing != Presets.end() ? "Overwrite preset" : "Save preset", ImVec2(-1, 0));
        ImGui::EndDisabled();
        if (bCanSave && (bSaveClicked || bSubmitted)) {
            FNFC_UserPreset Preset;
            Preset.Name = Name;
            Preset.Fans = EditedSettings.Fans;
            if (Existing != Presets.end()) {
                *Existing = Preset;
            } else {
                Presets.push_back(Preset);
            }
            MarkSettingsChanged(Controller);
            PushToast("Saved preset \"" + Name + "\"", NFC_Palette::Good);
            PresetNameBuffer[0] = '\0';
        }
        if (Presets.size() >= FNFC_UserPreset::MaxPresets && Existing == Presets.end()) {
            ImGui::TextDisabled("Preset limit reached (%zu). Delete one to save more.", FNFC_UserPreset::MaxPresets);
        }
        ImGui::EndPopup();
    }

    // --- Second row: temperature source and hints ---
    FNFC_FanSettings& FanSettings = EditedSettings.Fans[SelectedCurveFan];
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Follows");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(165 * S);
    int Source = static_cast<int>(FanSettings.Source);
    if (ImGui::Combo("##Source", &Source, "CPU temperature\0GPU temperature\0Hottest of both\0")) {
        FanSettings.Source = static_cast<ENFC_TemperatureSource>(Source);
        MarkSettingsChanged(Controller);
    }
    // --- This fan's own mode ---
    ImGui::SameLine(0, 18 * S);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Mode");
    ImGui::SameLine();
    {
        static const char* const FanModeLabels[] = {"Auto", "Custom", "Max"};
        static const ImU32 FanModeColors[] = {NFC_Palette::Rgb(0x465066), NFC_Palette::AccentRed, NFC_Palette::AccentOrange};
        // Centre the shorter switch on the combo's line.
        const float SwitchHeight = 30.0f;
        const float LineHeight = ImGui::GetFrameHeight();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (LineHeight - SwitchHeight * S) * 0.5f);
        int FanMode = static_cast<int>(EditedSettings.FanModes[SelectedCurveFan]);
        ImGui::BeginDisabled(!State.bEcAvailable);
        if (SegmentedControl("##FanMode", FanModeLabels, 3, FanMode, FanModeHighlight[SelectedCurveFan], 210 * S, FanModeColors, SwitchHeight)) {
            EditedSettings.FanModes[SelectedCurveFan] = static_cast<ENFC_FanMode>(FanMode);
            Controller.ApplySettings(EditedSettings, true);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetItemTooltip("Mode for the %s only.\nAuto: Acer's own curve\nCustom: this curve\nMax: 100%%",
                                  SelectedCurveFan == 0 ? "CPU fan" : "GPU fan");
        }
    }

    ImGui::SameLine(0, 16 * S);
    ImGui::AlignTextToFramePadding();
    // Pick the longest hint that fits the remaining width, so it is never cut off.
    auto FirstThatFits = [](std::initializer_list<const char*> Candidates) -> const char* {
        const float Room = ImGui::GetContentRegionAvail().x;
        for (const char* Candidate : Candidates) {
            if (ImGui::CalcTextSize(Candidate).x <= Room) {
                return Candidate;
            }
        }
        return nullptr;
    };
    if (EditedSettings.FanModes[SelectedCurveFan] != ENFC_FanMode::Curve) {
        if (const char* Hint = FirstThatFits({"This curve applies in Custom mode", "Curve not active"})) {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(NFC_Palette::Warm), "%s", Hint);
        }
    } else if (const char* Hint = FirstThatFits({"Drag points  \xC2\xB7  double-click to add  \xC2\xB7  right-click to remove",
                                                 "Drag  \xC2\xB7  double-click adds  \xC2\xB7  right-click removes"})) {
        ImGui::TextDisabled("%s", Hint);
    }

    // --- Plot ---
    FNFC_FanCurve& Curve = FanSettings.Curve;
    const FNFC_FanState& LiveFan = State.Fans[SelectedCurveFan];
    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(4 * S, 10 * S));
    if (ImPlot::BeginPlot("##Curve", ImVec2(-1, -1), ImPlotFlags_CanvasOnly)) {
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoHighlight, ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoHighlight);
        ImPlot::SetupAxisLimits(ImAxis_X1, AxisMinCelsius, AxisMaxCelsius, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, -3, 106, ImPlotCond_Always);
        // Formats first: custom ticks are labelled with the formatter active when they are set up.
        ImPlot::SetupAxisFormat(ImAxis_X1, "%.0f\xC2\xB0");
        ImPlot::SetupAxisFormat(ImAxis_Y1, "%.0f%%");
        ImPlot::SetupAxisTicks(ImAxis_X1, 20, 100, 9);
        ImPlot::SetupAxisTicks(ImAxis_Y1, 0, 100, 5);
        ImPlot::SetupFinish();

        ImDrawList* PlotDrawList = ImPlot::GetPlotDrawList();
        ImPlot::PushPlotClipRect();

        // Critical zone: everything above this temperature runs the fans at 100 % anyway.
        const float Critical = EditedSettings.CriticalTemperatureCelsius;
        const ImVec2 CriticalTop = ImPlot::PlotToPixels(Critical, 106);
        const ImVec2 CriticalBottom = ImPlot::PlotToPixels(AxisMaxCelsius, -3);
        PlotDrawList->AddRectFilled(CriticalTop, CriticalBottom, FNFC_Theme::WithAlpha(NFC_Palette::Hot, 0.07f));
        PlotDrawList->AddLine(ImVec2(CriticalTop.x, CriticalTop.y), ImVec2(CriticalTop.x, CriticalBottom.y), FNFC_Theme::WithAlpha(NFC_Palette::Hot, 0.45f), 1.2f * S);
        PlotDrawList->AddText(Fonts.Bold, 10.5f * S, ImVec2(CriticalTop.x + 6 * S, CriticalBottom.y - 20 * S), FNFC_Theme::WithAlpha(NFC_Palette::Hot, 0.8f), "CRITICAL");

        // Gradient fill and line, sampled every half degree so the color follows the temperature ramp.
        const ImVec2 WhiteUv = PlotDrawList->_Data->TexUvWhitePixel;
        const float Step = 0.5f;
        ImVec2 PreviousTop = ImPlot::PlotToPixels(AxisMinCelsius, Curve.Evaluate(AxisMinCelsius));
        ImVec2 PreviousBase = ImPlot::PlotToPixels(AxisMinCelsius, 0);
        for (float Celsius = AxisMinCelsius + Step; Celsius <= AxisMaxCelsius + 0.01f; Celsius += Step) {
            const ImVec2 Top = ImPlot::PlotToPixels(Celsius, Curve.Evaluate(Celsius));
            const ImVec2 Base = ImPlot::PlotToPixels(Celsius, 0);
            const ImU32 Color = FNFC_Theme::TemperatureColor(Celsius);
            const ImU32 TopColor = FNFC_Theme::WithAlpha(Color, 0.30f);
            const ImU32 BaseColor = FNFC_Theme::WithAlpha(Color, 0.02f);
            PlotDrawList->PrimReserve(6, 4);
            const ImDrawIdx FirstVertex = static_cast<ImDrawIdx>(PlotDrawList->_VtxCurrentIdx);
            PlotDrawList->PrimWriteIdx(FirstVertex);
            PlotDrawList->PrimWriteIdx(static_cast<ImDrawIdx>(FirstVertex + 1));
            PlotDrawList->PrimWriteIdx(static_cast<ImDrawIdx>(FirstVertex + 2));
            PlotDrawList->PrimWriteIdx(FirstVertex);
            PlotDrawList->PrimWriteIdx(static_cast<ImDrawIdx>(FirstVertex + 2));
            PlotDrawList->PrimWriteIdx(static_cast<ImDrawIdx>(FirstVertex + 3));
            PlotDrawList->PrimWriteVtx(PreviousTop, WhiteUv, TopColor);
            PlotDrawList->PrimWriteVtx(Top, WhiteUv, TopColor);
            PlotDrawList->PrimWriteVtx(Base, WhiteUv, BaseColor);
            PlotDrawList->PrimWriteVtx(PreviousBase, WhiteUv, BaseColor);
            PlotDrawList->AddLine(PreviousTop, Top, FNFC_Theme::WithAlpha(Color, 0.18f), 9 * S);
            PlotDrawList->AddLine(PreviousTop, Top, Color, 3 * S);
            PreviousTop = Top;
            PreviousBase = Base;
        }

        // Live operating point: where the selected fan sits on its curve right now.
        if (LiveFan.SourceTemperatureCelsius > 0.0f) {
            const float LiveCelsius = std::clamp(LiveFan.SourceTemperatureCelsius, AxisMinCelsius, AxisMaxCelsius);
            const float LivePercent = Curve.Evaluate(LiveCelsius);
            const ImVec2 Point = ImPlot::PlotToPixels(LiveCelsius, LivePercent);
            const ImVec2 Floor = ImPlot::PlotToPixels(LiveCelsius, -3);
            const ImU32 LiveColor = FNFC_Theme::TemperatureColor(LiveCelsius);
            PlotDrawList->AddLine(Floor, Point, FNFC_Theme::WithAlpha(LiveColor, 0.55f), 1.5f * S);
            const float Pulse = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.8f, 1.0f);
            PlotDrawList->AddCircle(Point, 7 * S + 14 * S * Pulse, FNFC_Theme::WithAlpha(LiveColor, 0.7f * (1.0f - Pulse)), 32, 2 * S);
            PlotDrawList->AddCircleFilled(Point, 6 * S, LiveColor, 24);
            PlotDrawList->AddCircleFilled(Point, 2.5f * S, NFC_Palette::Text, 12);
            char LiveText[48];
            snprintf(LiveText, sizeof(LiveText), "%.0f\xC2\xB0  \xE2\x86\x92  %.0f%%", LiveCelsius, LivePercent);
            const ImVec2 LiveExtent = Fonts.Semibold->CalcTextSizeA(13 * S, FLT_MAX, 0.0f, LiveText);
            const ImVec2 LabelMin(Point.x - LiveExtent.x * 0.5f - 9 * S, Point.y - 40 * S);
            PlotDrawList->AddRectFilled(LabelMin, LabelMin + LiveExtent + ImVec2(18 * S, 10 * S), FNFC_Theme::WithAlpha(NFC_Palette::CardRaised, 0.95f), 8 * S);
            PlotDrawList->AddRect(LabelMin, LabelMin + LiveExtent + ImVec2(18 * S, 10 * S), FNFC_Theme::WithAlpha(LiveColor, 0.6f), 8 * S, 1 * S);
            PlotDrawList->AddText(Fonts.Semibold, 13 * S, LabelMin + ImVec2(9 * S, 5 * S), NFC_Palette::Text, LiveText);
        }
        ImPlot::PopPlotClipRect();

        // --- Editable points ---
        bool bAnyPointHovered = false;
        bool bCurveChanged = false;
        int DeleteIndex = -1;
        const int PointCount = static_cast<int>(Curve.Points.size());
        for (int Index = 0; Index < PointCount; ++Index) {
            FNFC_CurvePoint& Point = Curve.Points[Index];
            double X = Point.TemperatureCelsius;
            double Y = Point.FanPercent;
            bool bClicked = false;
            bool bHovered = false;
            bool bHeld = false;
            if (ImPlot::DragPoint(Index, &X, &Y, ImGui::ColorConvertU32ToFloat4(NFC_Palette::AccentRed), 7 * S, ImPlotDragToolFlags_Delayed, &bClicked, &bHovered, &bHeld)) {
                // Keep points ordered: a point can't be dragged past its neighbors.
                const float Lower = Index > 0 ? Curve.Points[Index - 1].TemperatureCelsius + 1.0f : AxisMinCelsius;
                const float Upper = Index < PointCount - 1 ? Curve.Points[Index + 1].TemperatureCelsius - 1.0f : AxisMaxCelsius;
                Point.TemperatureCelsius = std::clamp(static_cast<float>(std::round(X)), Lower, Upper);
                Point.FanPercent = std::clamp(static_cast<float>(std::round(Y)), 0.0f, 100.0f);
                bCurveChanged = true;
            }
            const ImVec2 Pixel = ImPlot::PlotToPixels(Point.TemperatureCelsius, Point.FanPercent);
            ImPlot::GetPlotDrawList()->AddCircleFilled(Pixel, (bHovered || bHeld ? 4.0f : 3.0f) * S, NFC_Palette::Text, 16);
            if (bHovered || bHeld) {
                bAnyPointHovered = true;
                ImGui::SetTooltip("%.0f\xC2\xB0  \xE2\x86\x92  %.0f%%", Point.TemperatureCelsius, Point.FanPercent);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                    DeleteIndex = Index;
                }
            }
        }
        if (DeleteIndex >= 0 && Curve.Points.size() > FNFC_FanCurve::MinPoints) {
            Curve.Points.erase(Curve.Points.begin() + DeleteIndex);
            bCurveChanged = true;
        }
        if (!bAnyPointHovered && ImPlot::IsPlotHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)
            && Curve.Points.size() < FNFC_FanCurve::MaxPoints) {
            const ImPlotPoint Mouse = ImPlot::GetPlotMousePos();
            Curve.Points.push_back({static_cast<float>(std::round(Mouse.x)), static_cast<float>(std::round(Mouse.y))});
            bCurveChanged = true;
        }
        if (bCurveChanged) {
            Curve.Normalize();
            MarkSettingsChanged(Controller);
        }
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar();
    ImGui::EndChild();
}

void FNFC_Dashboard::DrawTuningPanel(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const FNFC_DashboardContext& Context, const ImVec2& Size) {
    const float S = Scale;
    ImGui::BeginChild("##Tuning", Size, ImGuiChildFlags_Borders);
    bool bChanged = false;

    ImGui::PushFont(Fonts.Semibold, 17.0f);
    ImGui::TextUnformatted("Tuning");
    ImGui::PopFont();

    SectionCaption("RESPONSE");
    bChanged |= LabeledSlider("Hysteresis", EditedSettings.HysteresisCelsius, 0.0f, 10.0f, "%.0f\xC2\xB0" "C");
    ImGui::SetItemTooltip("How far a temperature must drop before the fan slows down.\nStops the fan hunting up and down around a curve point.");
    bChanged |= LabeledSlider("Spin-up speed", EditedSettings.RampUpPercentPerSecond, 5.0f, 100.0f, "%.0f %%/s");
    bChanged |= LabeledSlider("Spin-down speed", EditedSettings.RampDownPercentPerSecond, 1.0f, 30.0f, "%.0f %%/s");
    ImGui::SetItemTooltip("Low values let the fan noise fade out gently after a load spike.");
    float PollInterval = static_cast<float>(EditedSettings.PollIntervalMs);
    if (LabeledSlider("Update interval", PollInterval, 250.0f, 3000.0f, "%.0f ms")) {
        EditedSettings.PollIntervalMs = static_cast<int>(std::round(PollInterval / 50.0f) * 50.0f);
        bChanged = true;
    }

    SectionCaption("SAFETY");
    bChanged |= ToggleSwitch("Max fans while throttling", EditedSettings.bMaxFansWhenThrottling);
    ImGui::SetItemTooltip("When the CPU or GPU reports thermal throttling, that chip's own fan goes\nto 100%% for at least 15 seconds, whatever its mode or curve (even Auto).\nThe other fan keeps its normal mode.");
    bChanged |= LabeledSlider("Critical temperature", EditedSettings.CriticalTemperatureCelsius, 80.0f, 100.0f, "%.0f\xC2\xB0" "C");
    ImGui::SetItemTooltip("When the CPU or GPU reaches this, that chip's own fan runs at 100%%\nfor at least 15 seconds in every mode. The other fan keeps its normal mode.");
    bChanged |= ToggleSwitch("CoolBoost off while in control", EditedSettings.bDisableCoolBoostWhileManual);

    SectionCaption("SENSORS");
    ImGui::TextDisabled("CPU temperature");
    ImGui::SetNextItemWidth(-1);
    int CpuSensor = static_cast<int>(EditedSettings.CpuSensor);
    if (ImGui::Combo("##CpuSensor", &CpuSensor, "Intel MSR  (precise, detects throttling)\0Embedded controller\0")) {
        EditedSettings.CpuSensor = static_cast<ENFC_CpuSensorSource>(CpuSensor);
        bChanged = true;
    }
    ImGui::TextDisabled("GPU temperature");
    ImGui::SetNextItemWidth(-1);
    int GpuSensor = static_cast<int>(EditedSettings.GpuSensor);
    if (ImGui::Combo("##GpuSensor", &GpuSensor, "Embedded controller  (never wakes the GPU)\0NVIDIA NVML  (precise, detects throttling)\0")) {
        EditedSettings.GpuSensor = static_cast<ENFC_GpuSensorSource>(GpuSensor);
        bChanged = true;
    }
    ImGui::SetItemTooltip("NVML reads the GPU directly but can keep it from sleeping on battery.\nThe embedded controller's reading runs a few degrees warmer.");

    SectionCaption("APP");
    bool bAutostart = Context.bAutostartEnabled;
    if (ToggleSwitch("Start with Windows", bAutostart)) {
        OnAutostartToggled.Broadcast(bAutostart);
    }
    bChanged |= ToggleSwitch("Close button hides to tray", EditedSettings.bCloseToTray);
    bChanged |= ToggleSwitch("NitroSense key opens the app", EditedSettings.bNitroSenseKeyOpensApp);
    ImGui::SetItemTooltip("The dedicated NitroSense key above the keyboard brings this window up,\neven while it's hidden in the tray.");
    bChanged |= ToggleSwitch("Intro animation", EditedSettings.bShowSplashScreen);
    ImGui::SetItemTooltip("Plays the splash screen whenever the window is brought up.\nClick or press any key to skip it.");
    ImGui::Dummy(ImVec2(0, 2 * S));
    if (ImGui::Button("View log", ImVec2(-1, 0))) {
        bOpenLogPopup = true;
    }
    ImGui::Dummy(ImVec2(0, 4 * S));
    ImGui::TextDisabled("PawnIO %s  \xC2\xB7  EC %s", State.bDriverInstalled ? "installed" : "missing", State.bEcAvailable ? "connected" : "unavailable");
    ImGui::TextDisabled("v%s  \xC2\xB7  \xC2\xA9 2026 Unsigned Hub", NFC_AppVersion);

    if (bChanged) {
        MarkSettingsChanged(Controller);
    }
    ImGui::EndChild();
}

void FNFC_Dashboard::DrawHistory(FNFC_FanController& Controller, const ImVec2& Size) {
    const float S = Scale;
    ImGui::BeginChild("##History", Size, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    Controller.GetHistory(HistorySamples);
    const size_t Count = HistorySamples.size();
    const double Now = Count > 0 ? HistorySamples.back().TimeSeconds : 0.0;
    HistoryTime.resize(Count);
    HistoryCpu.resize(Count);
    HistoryGpu.resize(Count);
    HistoryCpuFan.resize(Count);
    HistoryGpuFan.resize(Count);
    for (size_t Index = 0; Index < Count; ++Index) {
        const FNFC_HistorySample& Sample = HistorySamples[Index];
        HistoryTime[Index] = static_cast<float>(Sample.TimeSeconds - Now);
        HistoryCpu[Index] = Sample.CpuCelsius;
        HistoryGpu[Index] = Sample.GpuCelsius;
        HistoryCpuFan[Index] = Sample.CpuFanPercent;
        HistoryGpuFan[Index] = Sample.GpuFanPercent;
    }

    // Title with an inline legend (ImPlot's own legend would cover the data).
    ImGui::PushFont(Fonts.Semibold, 17.0f);
    ImGui::TextUnformatted("History");
    ImGui::PopFont();
    const ImU32 CpuColor = NFC_Palette::AccentOrange;
    const ImU32 GpuColor = NFC_Palette::Cool;
    const ImU32 CpuFanColor = NFC_Palette::Rgb(0xFFC9A3);
    const ImU32 GpuFanColor = NFC_Palette::Rgb(0xA8ECF7);
    struct FLegendEntry { const char* Label; ImU32 Color; bool bThin; };
    const FLegendEntry Legend[] = {{"CPU \xC2\xB0" "C", CpuColor, false}, {"GPU \xC2\xB0" "C", GpuColor, false},
                                   {"CPU fan %", CpuFanColor, true}, {"GPU fan %", GpuFanColor, true}};
    float LegendX = ImGui::GetItemRectMax().x + 22 * S;
    const float LegendY = ImGui::GetItemRectMin().y + 6 * S;
    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    for (const FLegendEntry& Entry : Legend) {
        DrawList->AddLine(ImVec2(LegendX, LegendY + 7 * S), ImVec2(LegendX + 16 * S, LegendY + 7 * S), Entry.Color, (Entry.bThin ? 1.5f : 3.0f) * S);
        DrawList->AddText(Fonts.Regular, 13 * S, ImVec2(LegendX + 22 * S, LegendY), NFC_Palette::TextDim, Entry.Label);
        LegendX += 22 * S + Fonts.Regular->CalcTextSizeA(13 * S, FLT_MAX, 0.0f, Entry.Label).x + 18 * S;
    }

    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(4 * S, 6 * S));
    if (ImPlot::BeginPlot("##HistoryPlot", ImVec2(-1, ImGui::GetContentRegionAvail().y - 2 * S), ImPlotFlags_CanvasOnly)) {
        ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoHighlight);
        ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoHighlight);
        ImPlot::SetupAxis(ImAxis_Y2, nullptr, ImPlotAxisFlags_AuxDefault | ImPlotAxisFlags_Lock | ImPlotAxisFlags_NoHighlight);
        ImPlot::SetupAxisLimits(ImAxis_X1, -600, 0, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, 25, 100, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y2, 0, 100, ImPlotCond_Always);
        ImPlot::SetupAxisFormat(ImAxis_X1, FormatSecondsAgo);
        ImPlot::SetupAxisTicks(ImAxis_X1, -600, 0, 11);
        ImPlot::SetupAxisFormat(ImAxis_Y1, "%.0f\xC2\xB0");
        ImPlot::SetupAxisFormat(ImAxis_Y2, "%.0f%%");
        ImPlot::SetupFinish();

        const int PlotCount = static_cast<int>(Count);
        if (PlotCount > 1) {
            ImPlotSpec ShadeSpec;
            ShadeSpec.FillAlpha = 0.10f;
            ImPlotSpec LineSpec;
            LineSpec.LineWeight = 2.4f * S;

            ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
            LineSpec.LineWeight = 1.4f * S;
            LineSpec.LineColor = ImGui::ColorConvertU32ToFloat4(FNFC_Theme::WithAlpha(CpuFanColor, 0.7f));
            ImPlot::PlotLine("CPU fan", HistoryTime.data(), HistoryCpuFan.data(), PlotCount, LineSpec);
            LineSpec.LineColor = ImGui::ColorConvertU32ToFloat4(FNFC_Theme::WithAlpha(GpuFanColor, 0.7f));
            ImPlot::PlotLine("GPU fan", HistoryTime.data(), HistoryGpuFan.data(), PlotCount, LineSpec);

            ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
            LineSpec.LineWeight = 2.4f * S;
            ShadeSpec.FillColor = ImGui::ColorConvertU32ToFloat4(GpuColor);
            ImPlot::PlotShaded("GPU shade", HistoryTime.data(), HistoryGpu.data(), PlotCount, 25.0, ShadeSpec);
            LineSpec.LineColor = ImGui::ColorConvertU32ToFloat4(GpuColor);
            ImPlot::PlotLine("GPU", HistoryTime.data(), HistoryGpu.data(), PlotCount, LineSpec);
            ShadeSpec.FillColor = ImGui::ColorConvertU32ToFloat4(CpuColor);
            ImPlot::PlotShaded("CPU shade", HistoryTime.data(), HistoryCpu.data(), PlotCount, 25.0, ShadeSpec);
            LineSpec.LineColor = ImGui::ColorConvertU32ToFloat4(CpuColor);
            ImPlot::PlotLine("CPU", HistoryTime.data(), HistoryCpu.data(), PlotCount, LineSpec);

            // Hover readout: nearest sample under the mouse.
            if (ImPlot::IsPlotHovered()) {
                const double MouseTime = ImPlot::GetPlotMousePos(ImAxis_X1, ImAxis_Y1).x;
                size_t Nearest = 0;
                for (size_t Index = 1; Index < Count; ++Index) {
                    if (std::abs(HistoryTime[Index] - MouseTime) < std::abs(HistoryTime[Nearest] - MouseTime)) {
                        Nearest = Index;
                    }
                }
                const ImVec2 Top = ImPlot::PlotToPixels(HistoryTime[Nearest], 100);
                const ImVec2 Bottom = ImPlot::PlotToPixels(HistoryTime[Nearest], 25);
                ImPlot::GetPlotDrawList()->AddLine(Top, Bottom, FNFC_Theme::WithAlpha(NFC_Palette::Text, 0.25f), 1 * S);
                ImGui::SetTooltip("%.0f s ago\nCPU %.0f\xC2\xB0" "C  \xC2\xB7  fan %.0f%%\nGPU %.0f\xC2\xB0" "C  \xC2\xB7  fan %.0f%%",
                                  -HistoryTime[Nearest], HistoryCpu[Nearest], HistoryCpuFan[Nearest], HistoryGpu[Nearest], HistoryGpuFan[Nearest]);
            }
        }
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleVar();
    ImGui::EndChild();
}

void FNFC_Dashboard::DrawOverlays() {
    const float S = Scale;
    const ImGuiIO& Io = ImGui::GetIO();
    const double Now = ImGui::GetTime();

    // --- Toasts, newest at the bottom ---
    Toasts.erase(std::remove_if(Toasts.begin(), Toasts.end(), [Now](const FNFC_Toast& Toast) { return Now - Toast.PostedTime > ToastLifetimeSeconds; }), Toasts.end());
    ImDrawList* Foreground = ImGui::GetForegroundDrawList();
    float Bottom = Io.DisplaySize.y - 24 * S;
    for (auto Iterator = Toasts.rbegin(); Iterator != Toasts.rend(); ++Iterator) {
        const double Age = Now - Iterator->PostedTime;
        const float Opacity = static_cast<float>(std::min({1.0, Age * 5.0, (ToastLifetimeSeconds - Age) * 2.0}));
        const float Slide = (1.0f - std::min(1.0f, static_cast<float>(Age * 5.0))) * 20 * S;
        const float Width = 380 * S;
        const ImVec2 TextExtent = Fonts.Regular->CalcTextSizeA(14 * S, FLT_MAX, Width - 40 * S, Iterator->Text.c_str());
        const float Height = TextExtent.y + 26 * S;
        const ImVec2 Min(Io.DisplaySize.x - Width - 24 * S + Slide, Bottom - Height);
        const ImVec2 Max(Min.x + Width, Bottom);
        Foreground->AddRectFilled(Min + ImVec2(0, 6 * S), Max + ImVec2(0, 6 * S), FNFC_Theme::WithAlpha(IM_COL32_BLACK, 0.35f * Opacity), 12 * S);
        Foreground->AddRectFilled(Min, Max, FNFC_Theme::WithAlpha(NFC_Palette::CardRaised, 0.98f * Opacity), 12 * S);
        Foreground->AddRect(Min, Max, FNFC_Theme::WithAlpha(NFC_Palette::CardBorder, Opacity), 12 * S);
        Foreground->AddRectFilled(Min + ImVec2(10 * S, 12 * S), ImVec2(Min.x + 14 * S, Max.y - 12 * S), FNFC_Theme::WithAlpha(Iterator->Color, Opacity), 2 * S);
        Foreground->AddText(Fonts.Regular, 14 * S, Min + ImVec2(26 * S, 13 * S), FNFC_Theme::WithAlpha(NFC_Palette::Text, Opacity),
                            Iterator->Text.c_str(), nullptr, Width - 40 * S);
        Bottom = Min.y - 10 * S;
    }

    // --- Log popup ---
    if (bOpenLogPopup) {
        ImGui::OpenPopup("Log");
        bOpenLogPopup = false;
    }
    ImGui::SetNextWindowSize(ImVec2(Io.DisplaySize.x * 0.75f, Io.DisplaySize.y * 0.7f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(Io.DisplaySize * 0.5f, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, NFC_Palette::Card);
    if (ImGui::BeginPopupModal("Log", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
        std::vector<FNFC_LogLine> Lines;
        FNFC_Logger::GetRecentLines(Lines, 400);
        ImGui::BeginChild("##LogLines", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() - 4 * S), ImGuiChildFlags_Borders);
        ImGui::PushFont(nullptr, 13.5f);
        for (const FNFC_LogLine& Line : Lines) {
            ImU32 Color = NFC_Palette::TextDim;
            switch (Line.Verbosity) {
                case ENFC_LogVerbosity::Log:     Color = NFC_Palette::TextDim; break;
                case ENFC_LogVerbosity::Warning: Color = NFC_Palette::Warm;    break;
                case ENFC_LogVerbosity::Error:   Color = NFC_Palette::Hot;     break;
            }
            ImGui::PushStyleColor(ImGuiCol_Text, Color);
            ImGui::TextUnformatted(Line.Text.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4 * S) {
            ImGui::SetScrollHereY(1.0f);
        }
        ImGui::PopFont();
        ImGui::EndChild();
        if (ImGui::Button("Open log folder")) {
            const std::wstring Directory = FNFC_Settings::GetSettingsDirectory();
            ShellExecuteW(nullptr, L"open", Directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        ImGui::SameLine((ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x) - 90 * S);
        if (ImGui::Button("Close", ImVec2(90 * S, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
}

bool FNFC_Dashboard::SegmentedControl(const char* Id, const char* const* Labels, int Count, int& InOutSelected, float& InOutHighlight, float Width, const ImU32* Colors,
                                      float UnscaledHeight) {
    const float S = Scale;
    const float Height = UnscaledHeight * S;
    const float LabelSize = std::min(14.5f, UnscaledHeight * 0.42f) * S;
    const ImVec2 Position = ImGui::GetCursorScreenPos();
    const float SegmentWidth = Width / Count;
    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    const bool bDisabled = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;

    const bool bPressed = ImGui::InvisibleButton(Id, ImVec2(Width, Height));
    bool bChanged = false;
    if (bPressed) {
        const int Clicked = std::clamp(static_cast<int>((ImGui::GetIO().MousePos.x - Position.x) / SegmentWidth), 0, Count - 1);
        if (Clicked != InOutSelected) {
            InOutSelected = Clicked;
            bChanged = true;
        }
    }
    DrawList->AddRectFilled(Position, Position + ImVec2(Width, Height), NFC_Palette::Rgb(0x11141B), Height * 0.5f);
    DrawList->AddRect(Position, Position + ImVec2(Width, Height), NFC_Palette::CardBorder, Height * 0.5f, 1 * S);
    if (InOutSelected >= 0) {
        InOutHighlight += (static_cast<float>(InOutSelected) - InOutHighlight) * SmoothingAlpha(ImGui::GetIO().DeltaTime, 16.0f);
        const int Lower = std::clamp(static_cast<int>(std::floor(InOutHighlight)), 0, Count - 1);
        const int Upper = std::min(Lower + 1, Count - 1);
        ImU32 HighlightColor = FNFC_Theme::LerpColor(Colors[Lower], Colors[Upper], InOutHighlight - Lower);
        if (bDisabled) {
            HighlightColor = FNFC_Theme::WithAlpha(HighlightColor, 0.35f);
        }
        const ImVec2 HighlightMin = Position + ImVec2(InOutHighlight * SegmentWidth + 3 * S, 3 * S);
        const ImVec2 HighlightMax = HighlightMin + ImVec2(SegmentWidth - 6 * S, Height - 6 * S);
        DrawList->AddRectFilled(HighlightMin - ImVec2(2 * S, -3 * S), HighlightMax + ImVec2(2 * S, 5 * S), FNFC_Theme::WithAlpha(HighlightColor, 0.18f), Height * 0.5f);
        DrawList->AddRectFilled(HighlightMin, HighlightMax, HighlightColor, (Height - 6 * S) * 0.5f);
    }

    const bool bHovered = ImGui::IsItemHovered();
    const int HoveredIndex = bHovered ? std::clamp(static_cast<int>((ImGui::GetIO().MousePos.x - Position.x) / SegmentWidth), 0, Count - 1) : -1;
    for (int Index = 0; Index < Count; ++Index) {
        const ImVec2 Extent = Fonts.Semibold->CalcTextSizeA(LabelSize, FLT_MAX, 0.0f, Labels[Index]);
        const ImVec2 TextPosition = Position + ImVec2(SegmentWidth * Index + (SegmentWidth - Extent.x) * 0.5f, (Height - Extent.y) * 0.5f);
        const bool bSelected = Index == InOutSelected;
        const ImU32 TextColor = bSelected ? NFC_Palette::Text : (Index == HoveredIndex ? NFC_Palette::Text : NFC_Palette::TextDim);
        DrawList->AddText(Fonts.Semibold, LabelSize, TextPosition, bDisabled ? NFC_Palette::TextFaint : TextColor, Labels[Index]);
    }
    return bChanged;
}

bool FNFC_Dashboard::ToggleSwitch(const char* Label, bool& Value) {
    const float S = Scale;
    const float Width = ImGui::GetContentRegionAvail().x;
    const float Height = 26 * S;
    const ImVec2 Position = ImGui::GetCursorScreenPos();
    bool bChanged = false;
    if (ImGui::InvisibleButton(Label, ImVec2(Width, Height))) {
        Value = !Value;
        bChanged = true;
    }
    const bool bHovered = ImGui::IsItemHovered();

    // Knob position animates through per-widget storage, keyed by the item id.
    float* Knob = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetItemID(), Value ? 1.0f : 0.0f);
    *Knob += ((Value ? 1.0f : 0.0f) - *Knob) * SmoothingAlpha(ImGui::GetIO().DeltaTime, 18.0f);

    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    DrawList->AddText(Fonts.Regular, 14.5f * S, Position + ImVec2(0, (Height - 14.5f * S) * 0.5f - 1 * S), bHovered ? NFC_Palette::Text : NFC_Palette::Rgb(0xC9CEDA), Label);
    const float TrackWidth = 40 * S;
    const float TrackHeight = 22 * S;
    const ImVec2 TrackMin(Position.x + Width - TrackWidth, Position.y + (Height - TrackHeight) * 0.5f);
    const ImU32 TrackColor = FNFC_Theme::LerpColor(NFC_Palette::Track, NFC_Palette::AccentRed, *Knob);
    DrawList->AddRectFilled(TrackMin, TrackMin + ImVec2(TrackWidth, TrackHeight), TrackColor, TrackHeight * 0.5f);
    const float KnobRadius = TrackHeight * 0.5f - 3 * S;
    const ImVec2 KnobCenter(TrackMin.x + TrackHeight * 0.5f + (TrackWidth - TrackHeight) * *Knob, TrackMin.y + TrackHeight * 0.5f);
    DrawList->AddCircleFilled(KnobCenter + ImVec2(0, 1 * S), KnobRadius, FNFC_Theme::WithAlpha(IM_COL32_BLACK, 0.3f), 20);
    DrawList->AddCircleFilled(KnobCenter, KnobRadius, NFC_Palette::Text, 20);
    return bChanged;
}

bool FNFC_Dashboard::LabeledSlider(const char* Label, float& Value, float Min, float Max, const char* Format) {
    const float S = Scale;
    char ValueText[32];
    snprintf(ValueText, sizeof(ValueText), Format, Value);
    ImGui::PushStyleColor(ImGuiCol_Text, NFC_Palette::Rgb(0xC9CEDA));
    ImGui::TextUnformatted(Label);
    ImGui::PopStyleColor();
    ImGui::SameLine((ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x) - ImGui::CalcTextSize(ValueText).x);
    ImGui::TextUnformatted(ValueText);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 2 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 12 * S);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 6 * S);
    ImGui::SetNextItemWidth(-1);
    char Id[64];
    snprintf(Id, sizeof(Id), "##%s", Label);
    const bool bChanged = ImGui::SliderFloat(Id, &Value, Min, Max, "", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopStyleVar(3);
    ImGui::Dummy(ImVec2(0, 1 * S));
    return bChanged;
}

void FNFC_Dashboard::SectionCaption(const char* Text) {
    ImGui::Dummy(ImVec2(0, 4 * Scale));
    ImGui::PushFont(Fonts.Bold, 11.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, NFC_Palette::TextFaint);
    ImGui::TextUnformatted(Text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    const ImVec2 LineStart = ImGui::GetItemRectMax() + ImVec2(8 * Scale, -ImGui::GetItemRectSize().y * 0.5f);
    ImGui::GetWindowDrawList()->AddLine(LineStart, ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x - ImGui::GetStyle().WindowPadding.x, LineStart.y), NFC_Palette::CardBorder, 1 * Scale);
}

void FNFC_Dashboard::DrawFanGlyph(ImDrawList* DrawList, const ImVec2& Center, float Radius, float Angle, ImU32 Color, ImU32 HubColor) {
    // Five swept blades: an inner arc near the hub and an outer arc offset forward,
    // so each blade reads as a curved fan vane rather than a pie slice.
    constexpr int BladeCount = 5;
    constexpr int ArcSteps = 6;
    for (int Blade = 0; Blade < BladeCount; ++Blade) {
        const float Base = Angle + Blade * (2.0f * IM_PI / BladeCount);
        ImVec2 Outline[ArcSteps * 2];
        for (int Step = 0; Step < ArcSteps; ++Step) {
            const float T = static_cast<float>(Step) / (ArcSteps - 1);
            const float InnerAngle = Base + T * 0.55f;
            Outline[Step] = Center + ImVec2(std::cos(InnerAngle), std::sin(InnerAngle)) * (Radius * 0.30f);
            const float OuterAngle = Base + 0.30f + (1.0f - T) * 0.62f;
            Outline[ArcSteps + Step] = Center + ImVec2(std::cos(OuterAngle), std::sin(OuterAngle)) * (Radius * (0.92f + 0.08f * std::sin(T * IM_PI)));
        }
        DrawList->AddConcavePolyFilled(Outline, ArcSteps * 2, Color);
    }
    DrawList->AddCircleFilled(Center, Radius * 0.30f, Color, 24);
    DrawList->AddCircleFilled(Center, Radius * 0.14f, HubColor, 16);
}
