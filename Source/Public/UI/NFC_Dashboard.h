#pragma once

#include "Public/Config/NFC_Settings.h"
#include "Public/Core/NFC_Delegate.h"
#include "Public/FanControl/NFC_FanController.h"
#include "Public/UI/NFC_Theme.h"

#include <array>
#include <string>
#include <vector>

/** Facts about the system the dashboard shows but does not own; filled by the application each frame. */
struct FNFC_DashboardContext {
    /** The logon task that starts the app with Windows exists. */
    bool bAutostartEnabled = false;

    /** Acer's NitroSense service (PSSvc) is running and may fight over fan modes. */
    bool bNitroSenseServiceRunning = false;
};

/** A transient notification shown in the bottom-right corner. */
struct FNFC_Toast {
    /** Message text. */
    std::string Text;

    /** Accent color of the left bar. */
    ImU32 Color = 0;

    /** ImGui time at which the toast was posted. */
    double PostedTime = 0.0;
};

/**
 * The single-screen UI: mode switch, live CPU/GPU cards, the fan curve editor,
 * the tuning panel and the history graph.
 *
 * The dashboard never touches hardware. It reads FNFC_FanController snapshots,
 * edits a local copy of the settings and pushes it back with ApplySettings —
 * live while dragging, persisted once the drag or slider edit settles, so the
 * settings file isn't rewritten 60 times per second.
 *
 * @see FNFC_Application owns the window and calls Draw() every frame.
 * @see FNFC_FanController
 */
class FNFC_Dashboard {
public:
    /**
     * @param InFonts Fonts loaded by FNFC_Theme::Apply.
     * @param InScale DPI scale used for all hand-drawn metrics.
     */
    void Initialize(const FNFC_Fonts& InFonts, float InScale);

    /**
     * Updates the DPI scale after the window moved to another monitor.
     * @param InScale New scale factor.
     */
    void SetScale(float InScale) { Scale = InScale; }

    /**
     * Draws the whole UI for one frame.
     * @param Controller Source of state and destination of settings changes.
     * @param Context    System facts owned by the application.
     */
    void Draw(FNFC_FanController& Controller, const FNFC_DashboardContext& Context);

    /**
     * Queues a toast notification (UI thread only).
     * @param Text  Message.
     * @param Color Accent color.
     */
    void PushToast(const std::string& Text, ImU32 Color);

    /**
     * Draws a stylized fan rotor (also used for the splash screen logo).
     * @param DrawList Target draw list.
     * @param Center   Rotor center.
     * @param Radius   Blade tip radius.
     * @param Angle    Rotation in radians.
     * @param Color    Blade color.
     * @param HubColor Color of the hole in the hub; pass a faded card color when fading the rotor out.
     */
    static void DrawFanGlyph(ImDrawList* DrawList, const ImVec2& Center, float Radius, float Angle, ImU32 Color, ImU32 HubColor = NFC_Palette::Card);

    // --- Events ---

    /** User flipped "Start with Windows". Payload: requested state. */
    TNFC_MulticastDelegate<bool> OnAutostartToggled;

    /** User asked to stop Acer's NitroSense service. */
    TNFC_MulticastDelegate<> OnStopNitroSenseRequested;

private:
    // --- Sections ---

    /** Title, mode switch and status chips. */
    void DrawHeader(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const FNFC_DashboardContext& Context);

    /**
     * One live card (gauge, fan, RPM, duty bar).
     * @param FanId Which chip and fan the card shows.
     */
    void DrawSensorCard(ENFC_FanId FanId, const FNFC_ControllerSnapshot& State, const ImVec2& Size);

    /** Curve editor with presets, draggable points and the live operating point. */
    void DrawCurveEditor(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const ImVec2& Size);

    /** Sliders and toggles for everything else in FNFC_Settings. */
    void DrawTuningPanel(FNFC_FanController& Controller, const FNFC_ControllerSnapshot& State, const FNFC_DashboardContext& Context, const ImVec2& Size);

    /** Rolling temperature and fan-duty history. */
    void DrawHistory(FNFC_FanController& Controller, const ImVec2& Size);

    /** Toast stack and the log popup. */
    void DrawOverlays();

    // --- Reusable widgets ---

    /**
     * Pill-shaped segmented control with an animated highlight.
     * @param Id             Unique id.
     * @param Labels         Segment labels.
     * @param Count          Number of segments.
     * @param InOutSelected  Selected index, or -1 for none (no highlight drawn); updated on click.
     * @param InOutHighlight Animated highlight position (segment units), owned by the caller.
     * @param Width          Total width in pixels.
     * @param Colors         Highlight color per segment.
     * @param Height         Height in unscaled pixels.
     * @return True when the selection changed this frame.
     */
    bool SegmentedControl(const char* Id, const char* const* Labels, int Count, int& InOutSelected, float& InOutHighlight, float Width, const ImU32* Colors,
                          float Height = 38.0f);

    /**
     * iOS-style toggle switch with its label on the left.
     * @param Label Text shown left of the switch; also the id.
     * @param Value Toggled on click.
     * @return True when Value changed.
     */
    bool ToggleSwitch(const char* Label, bool& Value);

    /**
     * Full-width slider with the label above-left and the value above-right.
     * @param Label  Caption; also the id.
     * @param Value  Edited value.
     * @param Min    Lower bound.
     * @param Max    Upper bound.
     * @param Format printf format of the value readout.
     * @return True when Value changed.
     */
    bool LabeledSlider(const char* Label, float& Value, float Min, float Max, const char* Format);

    /**
     * Section caption in small dim capitals.
     * @param Text Caption.
     */
    void SectionCaption(const char* Text);

    /** Marks the edited settings for a debounced save. */
    void MarkSettingsChanged(FNFC_FanController& Controller);

    // --- State ---

    FNFC_Fonts Fonts;
    float Scale = 1.0f;

    /** Local working copy of the settings the widgets edit. */
    FNFC_Settings EditedSettings;
    bool bHasEditedSettings = false;

    /** Settings changed and not yet written to disk. */
    bool bPersistPending = false;

    /** ImGui time of the last edit; the save happens once edits pause. */
    double LastEditTime = 0.0;

    /** Which fan's curve the editor shows (ENFC_FanId as int). */
    int SelectedCurveFan = 0;

    /** Animated highlight positions for the segmented controls. */
    float ModeHighlight = 1.0f;
    float CurveTabHighlight = 0.0f;
    std::array<float, NFC_FanCount> FanModeHighlight = {1.0f, 1.0f};

    /** Smoothed values shown on the cards so numbers glide instead of jumping. */
    std::array<float, NFC_FanCount> DisplayedTemperature = {0.0f, 0.0f};
    std::array<float, NFC_FanCount> DisplayedDuty = {0.0f, 0.0f};

    /** Fan glyph rotation per fan, advanced by measured RPM. */
    std::array<float, NFC_FanCount> FanRotation = {0.0f, 0.0f};

    /** Reused history buffers (avoid per-frame allocation). */
    std::vector<FNFC_HistorySample> HistorySamples;
    std::vector<float> HistoryTime;
    std::vector<float> HistoryCpu;
    std::vector<float> HistoryGpu;
    std::vector<float> HistoryCpuFan;
    std::vector<float> HistoryGpuFan;

    /** Active toasts, oldest first. */
    std::vector<FNFC_Toast> Toasts;

    /** Log popup requested this frame. */
    bool bOpenLogPopup = false;

    /** Text field of the "save preset" box in the My presets popup. */
    char PresetNameBuffer[64] = {};
};
