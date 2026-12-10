#define IMGUI_DEFINE_MATH_OPERATORS
#include "Public/UI/NFC_SplashScreen.h"

#include "Public/UI/NFC_Dashboard.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
    float Clamp01(float Value) {
        return std::clamp(Value, 0.0f, 1.0f);
    }

    /** Fast start, gentle landing. */
    float EaseOutCubic(float Progress) {
        const float Inverse = 1.0f - Clamp01(Progress);
        return 1.0f - Inverse * Inverse * Inverse;
    }

    /** Overshoots slightly past 1 before settling, for the logo "pop". */
    float EaseOutBack(float Progress) {
        constexpr float Overshoot = 1.7f;
        const float Shifted = Clamp01(Progress) - 1.0f;
        return 1.0f + (Overshoot + 1.0f) * Shifted * Shifted * Shifted + Overshoot * Shifted * Shifted;
    }

    float EaseInOutCubic(float Progress) {
        const float Value = Clamp01(Progress);
        return Value < 0.5f ? 4.0f * Value * Value * Value : 1.0f - std::pow(-2.0f * Value + 2.0f, 3.0f) * 0.5f;
    }
}

void FNFC_SplashScreen::Initialize(const FNFC_Fonts& InFonts, float InScale) {
    Fonts = InFonts;
    Scale = InScale;
}

void FNFC_SplashScreen::Play() {
    bArmed = true;
}

void FNFC_SplashScreen::Draw() {
    const ImGuiIO& Io = ImGui::GetIO();
    if (bArmed) {
        StartTime = ImGui::GetTime();
        bArmed = false;
        bPlaying = true;
    }
    if (!bPlaying) {
        return;
    }
    const float S = Scale;
    float Time = static_cast<float>(ImGui::GetTime() - StartTime);

    // --- Input catcher: keeps clicks off the dashboard and lets the user skip ---
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(Io.DisplaySize);
    ImGui::Begin("##Splash", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::SetCursorScreenPos(ImVec2(0, 0));
    ImGui::InvisibleButton("##SplashCatcher", ImVec2(std::max(Io.DisplaySize.x, 1.0f), std::max(Io.DisplaySize.y, 1.0f)));
    bool bSkipRequested = ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right);
    // Any keyboard key skips (gamepad and mouse entries of the key table are excluded).
    for (int KeyIndex = ImGuiKey_NamedKey_BEGIN; KeyIndex < ImGuiKey_GamepadStart && !bSkipRequested; ++KeyIndex) {
        bSkipRequested = ImGui::IsKeyPressed(static_cast<ImGuiKey>(KeyIndex), false);
    }
    ImGui::End();
    if (bSkipRequested && Time < HoldSeconds) {
        StartTime = ImGui::GetTime() - HoldSeconds;
        Time = HoldSeconds;
    }
    if (Time >= HoldSeconds + FadeSeconds) {
        bPlaying = false;
        return;
    }

    const float FadeOut = EaseInOutCubic((Time - HoldSeconds) / FadeSeconds);
    const float Opacity = 1.0f - FadeOut;
    const float Zoom = 1.0f + 0.07f * FadeOut;
    ImDrawList* DrawList = ImGui::GetForegroundDrawList();

    // --- Backdrop: the app's graphite gradient with a red bloom behind the logo ---
    DrawList->AddRectFilledMultiColor(ImVec2(0, 0), Io.DisplaySize, FNFC_Theme::WithAlpha(NFC_Palette::BackgroundTop, Opacity),
                                      FNFC_Theme::WithAlpha(NFC_Palette::BackgroundTop, Opacity), FNFC_Theme::WithAlpha(NFC_Palette::BackgroundBottom, Opacity),
                                      FNFC_Theme::WithAlpha(NFC_Palette::BackgroundBottom, Opacity));
    const ImVec2 Center = Io.DisplaySize * 0.5f - ImVec2(0, 46 * S);
    const float BloomIn = EaseOutCubic(Time / 0.8f);
    for (int Ring = 0; Ring < 18; ++Ring) {
        const float Fraction = 1.0f - Ring / 18.0f;
        DrawList->AddCircleFilled(Center, 430 * S * Fraction * (0.75f + 0.25f * BloomIn) * Zoom, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.016f * BloomIn * Opacity), 96);
    }

    // --- Logo: disc, rotor that pops in and spins down, loading arc ---
    const float LogoRadius = 54 * S;
    const float DiscRadius = LogoRadius * 1.34f;
    const float LogoIn = Clamp01(Time / 0.22f) * Opacity;
    const float Pop = EaseOutBack(Time / 0.55f);
    const float RotorRadius = LogoRadius * (0.55f + 0.45f * Pop) * Zoom;
    const float DiscNow = DiscRadius * (0.7f + 0.3f * Pop) * Zoom;

    DrawList->AddCircleFilled(Center + ImVec2(0, 8 * S), DiscNow + 6 * S, FNFC_Theme::WithAlpha(IM_COL32_BLACK, 0.35f * LogoIn), 96);
    DrawList->AddCircleFilled(Center, DiscNow, FNFC_Theme::WithAlpha(NFC_Palette::Card, LogoIn), 96);
    DrawList->AddCircle(Center, DiscNow, FNFC_Theme::WithAlpha(NFC_Palette::CardBorder, LogoIn), 96, 1.5f * S);
    DrawList->AddCircleFilled(Center, DiscNow * 0.86f, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.07f * LogoIn), 96);

    // Spins fast on arrival and settles into a slow idle turn.
    const float SpinTurns = 2.4f * EaseOutCubic(Time / 1.3f) + Time * 0.18f;
    FNFC_Dashboard::DrawFanGlyph(DrawList, Center, RotorRadius, SpinTurns * 2.0f * IM_PI, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, LogoIn),
                                 FNFC_Theme::WithAlpha(NFC_Palette::Card, LogoIn));

    const float Loading = EaseInOutCubic((Time - 0.08f) / (HoldSeconds - 0.18f));
    const float ArcRadius = DiscNow + 9 * S;
    DrawList->AddCircle(Center, ArcRadius, FNFC_Theme::WithAlpha(NFC_Palette::Track, 0.8f * LogoIn), 96, 3 * S);
    if (Loading > 0.001f) {
        const float ArcStart = -IM_PI * 0.5f;
        DrawList->PathArcTo(Center, ArcRadius, ArcStart, ArcStart + 2.0f * IM_PI * Loading, 96);
        DrawList->PathStroke(FNFC_Theme::WithAlpha(FNFC_Theme::LerpColor(NFC_Palette::AccentRed, NFC_Palette::AccentOrange, Loading), LogoIn), 3 * S);
        const float TipAngle = ArcStart + 2.0f * IM_PI * Loading;
        const ImVec2 Tip = Center + ImVec2(std::cos(TipAngle), std::sin(TipAngle)) * ArcRadius;
        DrawList->AddCircleFilled(Tip, 6 * S, FNFC_Theme::WithAlpha(NFC_Palette::AccentOrange, 0.25f * LogoIn), 24);
        DrawList->AddCircleFilled(Tip, 3 * S, FNFC_Theme::WithAlpha(NFC_Palette::Text, LogoIn), 24);
    }

    // Two pulse rings radiating out from the disc.
    for (int Pulse = 0; Pulse < 2; ++Pulse) {
        const float PulseProgress = (Time - 0.12f - Pulse * 0.32f) / 0.95f;
        if (PulseProgress <= 0.0f || PulseProgress >= 1.0f) {
            continue;
        }
        const float Eased = EaseOutCubic(PulseProgress);
        const float Fade = (1.0f - PulseProgress) * (1.0f - PulseProgress);
        DrawList->AddCircle(Center, (DiscRadius + 10 * S + Eased * 150 * S) * Zoom, FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.55f * Fade * Opacity), 128,
                            (2.5f - 1.5f * PulseProgress) * S);
    }

    // --- Title, tagline and studio credit ---
    const float TitleIn = EaseOutCubic((Time - 0.18f) / 0.45f) * Opacity;
    const float TitleSize = 34 * S * Zoom;
    const float TitleGap = 10 * S * Zoom;
    const float NitroWidth = Fonts.Bold->CalcTextSizeA(TitleSize, FLT_MAX, 0.0f, "NITRO").x;
    const float FanWidth = Fonts.Semibold->CalcTextSizeA(TitleSize, FLT_MAX, 0.0f, "FAN CONTROL").x;
    const float TitleY = Center.y + (DiscRadius + 40 * S) * Zoom + (1.0f - TitleIn) * 16 * S;
    const float TitleX = Center.x - (NitroWidth + TitleGap + FanWidth) * 0.5f;
    DrawList->AddText(Fonts.Bold, TitleSize, ImVec2(TitleX, TitleY), FNFC_Theme::WithAlpha(NFC_Palette::Text, TitleIn), "NITRO");
    DrawList->AddText(Fonts.Semibold, TitleSize, ImVec2(TitleX + NitroWidth + TitleGap, TitleY), FNFC_Theme::WithAlpha(NFC_Palette::TextDim, TitleIn), "FAN CONTROL");

    const float TaglineIn = EaseOutCubic((Time - 0.3f) / 0.45f) * Opacity;
    const char* Tagline = "Acer Nitro AN515-57  \xC2\xB7  custom fan curves";
    const float TaglineSize = 15 * S * Zoom;
    const float TaglineWidth = Fonts.Regular->CalcTextSizeA(TaglineSize, FLT_MAX, 0.0f, Tagline).x;
    DrawList->AddText(Fonts.Regular, TaglineSize, ImVec2(Center.x - TaglineWidth * 0.5f, TitleY + TitleSize + 6 * S + (1.0f - TaglineIn) * 10 * S),
                      FNFC_Theme::WithAlpha(NFC_Palette::TextFaint, TaglineIn), Tagline);

    // Studio credit in spaced capitals near the bottom edge.
    const float CreditIn = EaseOutCubic((Time - 0.42f) / 0.5f) * Opacity;
    const char* Credit = "UNSIGNED HUB";
    const float CreditSize = 12.5f * S;
    const float Tracking = 3.5f * S;
    float CreditWidth = 0.0f;
    const size_t CreditLength = std::strlen(Credit);
    for (size_t Index = 0; Index < CreditLength; ++Index) {
        CreditWidth += Fonts.Bold->CalcTextSizeA(CreditSize, FLT_MAX, 0.0f, Credit + Index, Credit + Index + 1).x + Tracking;
    }
    CreditWidth -= Tracking;
    const float CreditY = Io.DisplaySize.y - 56 * S;
    float CreditX = Io.DisplaySize.x * 0.5f - CreditWidth * 0.5f;
    DrawList->AddLine(ImVec2(CreditX - 46 * S, CreditY + CreditSize * 0.55f), ImVec2(CreditX - 14 * S, CreditY + CreditSize * 0.55f),
                      FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.7f * CreditIn), 1.5f * S);
    DrawList->AddLine(ImVec2(CreditX + CreditWidth + 14 * S, CreditY + CreditSize * 0.55f), ImVec2(CreditX + CreditWidth + 46 * S, CreditY + CreditSize * 0.55f),
                      FNFC_Theme::WithAlpha(NFC_Palette::AccentRed, 0.7f * CreditIn), 1.5f * S);
    for (size_t Index = 0; Index < CreditLength; ++Index) {
        DrawList->AddText(Fonts.Bold, CreditSize, ImVec2(CreditX, CreditY), FNFC_Theme::WithAlpha(NFC_Palette::TextDim, CreditIn), Credit + Index, Credit + Index + 1);
        CreditX += Fonts.Bold->CalcTextSizeA(CreditSize, FLT_MAX, 0.0f, Credit + Index, Credit + Index + 1).x + Tracking;
    }
    char VersionText[32];
    snprintf(VersionText, sizeof(VersionText), "v%s", NFC_AppVersion);
    const float VersionWidth = Fonts.Regular->CalcTextSizeA(12 * S, FLT_MAX, 0.0f, VersionText).x;
    DrawList->AddText(Fonts.Regular, 12 * S, ImVec2(Io.DisplaySize.x * 0.5f - VersionWidth * 0.5f, CreditY + 20 * S),
                      FNFC_Theme::WithAlpha(NFC_Palette::TextFaint, CreditIn), VersionText);
}
