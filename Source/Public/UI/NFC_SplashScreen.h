#pragma once

#include "Public/UI/NFC_Theme.h"

/**
 * Animated intro shown over the dashboard every time the window is brought up.
 *
 * The logo fan pops in and spins down, a red pulse ring sweeps outward, the title and
 * the Unsigned Hub credit slide in and a loading line fills; then the whole card zooms
 * slightly and fades away to reveal the live dashboard underneath. A click or any key
 * skips straight to the fade.
 *
 * Drawn inside the same Dear ImGui frame as the dashboard (on the foreground draw list),
 * so there's no second window, and an invisible full-window catcher keeps clicks from
 * reaching the dashboard while the splash is opaque.
 *
 * @note Play() only arms the animation; the start time is taken from the first frame drawn
 *       afterwards, because ImGui's clock jumps forward by however long the window was hidden.
 * @see FNFC_Application calls Play() from ShowMainWindow and Draw() after the dashboard.
 * @see FNFC_Dashboard::DrawFanGlyph draws the logo rotor.
 */
class FNFC_SplashScreen {
public:
    /**
     * @param InFonts Fonts loaded by FNFC_Theme.
     * @param InScale DPI scale used for all metrics.
     */
    void Initialize(const FNFC_Fonts& InFonts, float InScale);

    /**
     * Updates the DPI scale after the window moved to another monitor.
     * @param InScale New scale factor.
     */
    void SetScale(float InScale) { Scale = InScale; }

    /** Restarts the splash from the beginning on the next frame. */
    void Play();

    /** @return True while any part of the splash is still on screen. */
    bool IsActive() const { return bArmed || bPlaying; }

    /** Draws the splash for the current frame (call after the dashboard, inside the ImGui frame). */
    void Draw();

    // --- Timing (seconds) ---

    /** Time at which the fade-out starts when the splash isn't skipped. */
    static constexpr float HoldSeconds = 1.25f;

    /** Length of the closing zoom and fade. */
    static constexpr float FadeSeconds = 0.42f;

private:
    FNFC_Fonts Fonts;
    float Scale = 1.0f;

    /** Play() was called; the clock starts on the next Draw. */
    bool bArmed = false;

    /** Animation is running. */
    bool bPlaying = false;

    /** ImGui time at which the current playback started. */
    double StartTime = 0.0;
};
