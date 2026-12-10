#pragma once

#include "Public/FanControl/NFC_FanCurve.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/** Who drives a fan. Chosen per fan, so e.g. the CPU fan can follow a curve while the GPU fan runs at Max. */
enum class ENFC_FanMode : uint8_t {
    /** Hand the fan back to the EC (Acer's own curve, same as without this app). */
    Auto,
    /** Follow the user's curve. */
    Curve,
    /** Pin the fan at 100 %. */
    Max
};

/** Which temperature a fan's curve follows. */
enum class ENFC_TemperatureSource : uint8_t {
    Cpu,
    Gpu,
    /** The hotter of CPU and GPU; useful because both share the heat pipes. */
    Hottest
};

/** Where the CPU temperature comes from. */
enum class ENFC_CpuSensorSource : uint8_t {
    /** Package temperature from Intel MSRs: precise, also reports throttling. */
    IntelMsr,
    /** The EC's own CPU temperature byte. */
    EmbeddedController
};

/** Where the GPU temperature comes from. */
enum class ENFC_GpuSensorSource : uint8_t {
    /** The EC's own GPU temperature byte: never wakes the dGPU. */
    EmbeddedController,
    /** NVIDIA NVML: precise, reports thermal slowdown, may keep the dGPU awake. */
    Nvml
};

/** Per-fan settings. */
struct FNFC_FanSettings {
    /** Temperature the curve follows. */
    ENFC_TemperatureSource Source = ENFC_TemperatureSource::Cpu;

    /** The user's curve for this fan. */
    FNFC_FanCurve Curve;
};

/**
 * A named snapshot of both fans' curves and temperature sources, saved by the user.
 *
 * Unlike the built-in presets (which reshape one fan's curve), a user preset
 * captures the whole fan setup so it can be switched back in with one click.
 *
 * @see FNFC_Settings::UserPresets
 */
struct FNFC_UserPreset {
    /** Display name chosen by the user (1-MaxNameLength characters, no ';' or line breaks). */
    std::string Name;

    /** Curve and source per fan, indexed by ENFC_FanId. */
    std::array<FNFC_FanSettings, NFC_FanCount> Fans;

    /** Longest accepted preset name. */
    static constexpr size_t MaxNameLength = 32;

    /** Most presets kept; saving beyond this is refused in the UI. */
    static constexpr size_t MaxPresets = 24;
};

/**
 * Every user-tunable value, persisted as a small key=value file in
 * %APPDATA%\NitroFanControl\settings.ini.
 *
 * Defaults here are the shipped tuning; the settings file only stores what the
 * user changed through the UI. Unknown keys are ignored and missing keys keep
 * their defaults, so old files keep loading after updates.
 *
 * @see FNFC_FanController::ApplySettings
 */
struct FNFC_Settings {
    // --- Control ---

    /** Control mode per fan, indexed by ENFC_FanId. Starts in Curve because that's why the app exists. */
    std::array<ENFC_FanMode, NFC_FanCount> FanModes = {ENFC_FanMode::Curve, ENFC_FanMode::Curve};

    /** Per-fan curve and source, indexed by ENFC_FanId. */
    std::array<FNFC_FanSettings, NFC_FanCount> Fans;

    /** The user's saved presets, in the order they were saved. */
    std::vector<FNFC_UserPreset> UserPresets;

    /** How often sensors are read and fans updated, in milliseconds (250-5000). */
    int PollIntervalMs = 1000;

    /** °C a temperature must fall below its last peak before the fan is allowed to slow down. */
    float HysteresisCelsius = 4.0f;

    /** Fastest the duty may rise, in percent per second. High so heat spikes are met immediately. */
    float RampUpPercentPerSecond = 40.0f;

    /** Fastest the duty may fall, in percent per second. Low so the fan noise fades instead of jumping. */
    float RampDownPercentPerSecond = 6.0f;

    // --- Safety ---

    /** At or above this temperature both fans go to 100 % regardless of mode or curve. */
    float CriticalTemperatureCelsius = 92.0f;

    /** Consecutive failed sensor reads before the fans are forced to 100 %. */
    int FailsafeAfterReadFailures = 3;

    /**
     * Force both fans to 100 % while the CPU or GPU reports thermal throttling,
     * whatever the curve says. Directly fixes NitroSense's habit of not maxing the
     * fans while the chip is already throttling.
     */
    bool bMaxFansWhenThrottling = true;

    /** Turn CoolBoost off while we control the fans, restored afterwards. */
    bool bDisableCoolBoostWhileManual = true;

    // --- Sensors ---

    ENFC_CpuSensorSource CpuSensor = ENFC_CpuSensorSource::IntelMsr;
    ENFC_GpuSensorSource GpuSensor = ENFC_GpuSensorSource::EmbeddedController;

    // --- Application ---

    /** Closing the window hides it to the tray instead of exiting (fan control keeps running). */
    bool bCloseToTray = true;

    /** Start hidden in the tray (used by the "start with Windows" task). */
    bool bStartMinimized = false;

    /** The keyboard's NitroSense key opens the window (or brings it to the front). */
    bool bNitroSenseKeyOpensApp = true;

    /** Play the animated intro whenever the window is brought up. */
    bool bShowSplashScreen = true;

    // --- Crash recovery ---

    /**
     * Value register 0x03 had before this app unlocked it, or -1 when the EC is not
     * currently unlocked by us. Persisted so a crash or power loss mid-session still
     * restores the right value on the next start.
     */
    int SavedUnlockRegisterValue = -1;

    /** CoolBoost value before we turned it off, or -1. Same crash-recovery purpose. */
    int SavedCoolBoostValue = -1;

    FNFC_Settings();

    /**
     * Checks whether both fans share one mode.
     * @param OutMode Receives the shared mode when there is one.
     * @return False when the fans are in different modes.
     */
    bool GetSharedMode(ENFC_FanMode& OutMode) const;

    /** @return True when at least one fan is in the given mode. */
    bool AnyFanInMode(ENFC_FanMode InMode) const;

    /**
     * Puts every fan in the same mode (header switch and tray menu).
     * @param InMode Mode for all fans.
     */
    void SetAllFanModes(ENFC_FanMode InMode);

    /**
     * Loads settings from disk over the defaults.
     * @param FilePath Settings file; a missing file leaves the defaults untouched.
     * @return True when a file was read.
     */
    bool Load(const std::wstring& FilePath);

    /**
     * Writes all settings to disk (atomically: temp file then rename).
     * @param FilePath Destination file.
     * @return True on success.
     */
    bool Save(const std::wstring& FilePath) const;

    /** @return %APPDATA%\NitroFanControl, created if missing. */
    static std::wstring GetSettingsDirectory();

private:
    /**
     * Parses "45:20,55:30,..." into a curve.
     * @param Text     Serialized points.
     * @param OutCurve Receives the normalized curve on success.
     * @return False when fewer than MinPoints valid points were found.
     */
    static bool ParseCurve(const std::string& Text, FNFC_FanCurve& OutCurve);

    /**
     * Serializes a curve as "45.0:20.0,55.0:30.0,...".
     * @param Curve Curve to write.
     */
    static std::string FormatCurve(const FNFC_FanCurve& Curve);
};
