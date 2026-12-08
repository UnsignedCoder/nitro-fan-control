#pragma once

#include "imgui.h"

/** Version shown in the UI; keep in sync with VERSIONINFO in NFC_Resources.rc and the release tag. */
constexpr const char* NFC_AppVersion = "1.0.0";

/**
 * Color palette of the app: a dark graphite base with Nitro red/orange accents and
 * a cool-to-hot temperature ramp.
 *
 * Kept in one place so every widget, plot and the tray icon agree on colors.
 */
namespace NFC_Palette {
    constexpr ImU32 Rgb(unsigned int Hex, float Alpha = 1.0f) {
        return IM_COL32((Hex >> 16) & 0xFF, (Hex >> 8) & 0xFF, Hex & 0xFF, static_cast<int>(Alpha * 255.0f));
    }

    constexpr ImU32 BackgroundTop = Rgb(0x10131A);
    constexpr ImU32 BackgroundBottom = Rgb(0x090B0F);
    constexpr ImU32 Card = Rgb(0x141821);
    constexpr ImU32 CardRaised = Rgb(0x1A1F2A);
    constexpr ImU32 CardBorder = Rgb(0x252B38);
    constexpr ImU32 Track = Rgb(0x232836);
    constexpr ImU32 Text = Rgb(0xE8EBF2);
    constexpr ImU32 TextDim = Rgb(0x8C95A8);
    constexpr ImU32 TextFaint = Rgb(0x5A6275);

    constexpr ImU32 AccentRed = Rgb(0xFF3D57);
    constexpr ImU32 AccentOrange = Rgb(0xFF8A3D);
    constexpr ImU32 Cool = Rgb(0x3CC8E6);
    constexpr ImU32 Good = Rgb(0x3DDC97);
    constexpr ImU32 Warm = Rgb(0xFFB547);
    constexpr ImU32 Hot = Rgb(0xFF3D57);
}

/** Fonts loaded once at startup; sizes are chosen per draw call (dynamic fonts). */
struct FNFC_Fonts {
    /** Segoe UI regular: body text. */
    ImFont* Regular = nullptr;

    /** Segoe UI Semibold: labels, buttons, values. */
    ImFont* Semibold = nullptr;

    /** Segoe UI Bold: big temperature readouts and the title. */
    ImFont* Bold = nullptr;
};

/**
 * Applies the visual style to Dear ImGui and ImPlot and loads the fonts.
 *
 * @see NFC_Palette
 * @see FNFC_Dashboard
 */
class FNFC_Theme {
public:
    /**
     * Loads the Segoe UI family from the Windows font folder. Call once.
     * @return The loaded fonts (falls back to ImGui's built-in font when Segoe UI is missing).
     */
    static FNFC_Fonts LoadFonts();

    /**
     * Resets and applies every style color and metric for a DPI scale. Called at
     * startup and again whenever the window moves to a monitor with another scale.
     * @param DpiScale Monitor scale factor (1.0 at 100 %).
     */
    static void ApplyStyle(float DpiScale);

    /**
     * Color for a temperature on the cool -> good -> warm -> hot ramp.
     * @param Celsius Temperature to color.
     * @return Interpolated color.
     */
    static ImU32 TemperatureColor(float Celsius);

    /**
     * Linear blend of two packed colors.
     * @param From  Color at Alpha 0.
     * @param To    Color at Alpha 1.
     * @param Alpha Blend factor, clamped to 0-1.
     */
    static ImU32 LerpColor(ImU32 From, ImU32 To, float Alpha);

    /**
     * Same color with a different opacity.
     * @param Color   Source color.
     * @param Opacity New alpha, 0-1.
     */
    static ImU32 WithAlpha(ImU32 Color, float Opacity);
};
