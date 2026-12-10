#pragma once

#include "Public/Config/NFC_Settings.h"
#include "Public/Core/NFC_Delegate.h"
#include "Public/Hardware/NFC_EmbeddedController.h"
#include "Public/Sensors/NFC_TemperatureSensor.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/** Live state of one fan, published every control tick. */
struct FNFC_FanState {
    /** Mode this fan is in this tick (before any safety override). */
    ENFC_FanMode Mode = ENFC_FanMode::Auto;

    /** Temperature the fan's curve is following this tick (after source selection). */
    float SourceTemperatureCelsius = 0.0f;

    /** Duty the curve/failsafe asks for, before ramp limiting. */
    float TargetPercent = 0.0f;

    /** Duty actually written to the EC this tick. */
    float AppliedPercent = 0.0f;

    /** Measured fan speed. */
    int Rpm = 0;

    /** False when the tachometer could not be read this tick. */
    bool bRpmValid = false;

    /** A safety override forces this fan to 100 % this tick, whatever its mode. */
    bool bForcedMax = false;
};

/** Everything the UI shows, copied out of the control thread once per tick. */
struct FNFC_ControllerSnapshot {
    // --- Hardware availability ---

    /** PawnIO is installed on this machine. */
    bool bDriverInstalled = false;

    /** EC register access works; without it the app can only display temperatures. */
    bool bEcAvailable = false;

    // --- Temperatures ---

    FNFC_TemperatureReading Cpu;
    FNFC_TemperatureReading Gpu;
    bool bCpuValid = false;
    bool bGpuValid = false;

    /** Name of the sensor that produced Cpu/Gpu this tick (falls back to the EC on errors). */
    std::string CpuSensorName;
    std::string GpuSensorName;

    // --- Fans ---

    std::array<FNFC_FanState, NFC_FanCount> Fans;

    /** True while we hold the EC in manual mode. */
    bool bManualControlActive = false;

    /**
     * True while a safety override forces at least one fan to 100 %.
     * Sensor loss and critical temperature force both fans; throttling forces only
     * the fan of the chip that throttles. See FNFC_FanState::bForcedMax per fan.
     */
    bool bFailsafeActive = false;

    /** Human-readable reason for bFailsafeActive. */
    std::string FailsafeReason;

    /** Last value read from the EC unlock register (0x03), or -1. */
    int UnlockRegisterValue = -1;

    /** Increments every tick; lets the UI tell fresh data from stale. */
    uint64_t TickCount = 0;

    /** "both fans", "CPU fan" or "GPU fan": which fans the safety override forces to 100 %. */
    const char* GetForcedFansLabel() const {
        if (Fans[0].bForcedMax && Fans[1].bForcedMax) {
            return "both fans";
        }
        return Fans[0].bForcedMax ? "CPU fan" : "GPU fan";
    }
};

/** One point of the rolling history graph. */
struct FNFC_HistorySample {
    /** Seconds since the controller started. */
    double TimeSeconds = 0.0;
    float CpuCelsius = 0.0f;
    float GpuCelsius = 0.0f;
    float CpuFanPercent = 0.0f;
    float GpuFanPercent = 0.0f;
};

/**
 * Owns the hardware and runs the fan control loop on its own thread.
 *
 * Every PollIntervalMs the loop reads both temperatures (falling back to the EC's
 * own sensors when the precise source fails), evaluates each fan's curve with
 * hysteresis, applies ramp limits, enforces the safety overrides, and writes the
 * duty to the EC. In manual modes it also re-verifies the unlock and mode registers
 * every tick and re-applies them if the EC dropped them (sleep/resume, NitroSense).
 *
 * Releasing control (Auto mode, Stop(), crash handler) puts both fans back in EC
 * auto mode and restores register 0x03 and CoolBoost to the values found before
 * takeover. Those values are persisted, so even a hard crash is repaired on the
 * next start.
 *
 * Timer-driven (condition-variable wait), not tied to the UI frame rate, and the UI
 * never touches hardware directly; it only reads snapshots and pushes settings.
 *
 * @warning If the process is killed while in manual mode the fans stay at the last
 *          written duty until the next start or reboot. The app never writes below
 *          what the curve asks for, but a frozen low duty under load is possible.
 * @see NFC_NitroEcLayout
 * @see FNFC_Settings
 */
class FNFC_FanController {
public:
    FNFC_FanController() = default;
    ~FNFC_FanController();

    /**
     * Initializes hardware access and starts the control thread.
     * @param InitialSettings Settings loaded from disk.
     * @param InSettingsPath  Where settings are persisted (the controller is the only writer).
     */
    void Start(const FNFC_Settings& InitialSettings, const std::wstring& InSettingsPath);

    /** Stops the control thread and hands the fans back to the EC. Safe to call twice. */
    void Stop();

    /**
     * Last-resort restore for the crash handler: puts both fans back in EC auto mode
     * with short timeouts so it cannot hang a crashing process.
     */
    void EmergencyRestore();

    // --- Settings ---

    /**
     * Replaces the active settings; takes effect on the next tick (which is triggered now).
     * @param NewSettings Settings edited in the UI. The crash-recovery fields are ignored;
     *                    the controller owns those.
     * @param bPersist    Also write the settings file.
     */
    void ApplySettings(const FNFC_Settings& NewSettings, bool bPersist);

    /** @return A copy of the settings currently in effect. */
    FNFC_Settings GetSettings() const;

    // --- State ---

    /** @return A copy of the latest published state. */
    FNFC_ControllerSnapshot GetSnapshot() const;

    /**
     * Copies the rolling history.
     * @param OutSamples Receives samples, oldest first.
     */
    void GetHistory(std::vector<FNFC_HistorySample>& OutSamples) const;

    /** Wakes the control thread for an immediate tick (used after resume from sleep). */
    void RequestImmediateUpdate();

    // --- Events ---

    /** Broadcast (from the control thread) when a safety override turns on or off. Payload: active, reason. */
    TNFC_MulticastDelegate<bool, std::string> OnFailsafeChanged;

    /** Broadcast (from the control thread) when the EC dropped manual mode and it was re-applied. */
    TNFC_MulticastDelegate<std::string> OnControlRecovered;

private:
    /** Body of the control thread: sensor reads, curve evaluation, EC writes, publishing. */
    void ControlLoop();

    /**
     * Unlocks the EC and puts each fan in manual or automatic mode, saving the values
     * to restore later. Used on entering Curve/Max and to re-assert after the EC drops it.
     * @param Settings   Active settings; the saved restore values are written into it.
     * @param ManualFans Per fan: true to drive it from this app, false to leave it on Acer's curve.
     * @return True when every register write succeeded.
     */
    bool TakeManualControl(FNFC_Settings& Settings, const std::array<bool, NFC_FanCount>& ManualFans);

    /**
     * Returns both fans to EC auto mode and restores 0x03 and CoolBoost.
     * @param Settings Active settings; the saved restore values are cleared in it.
     */
    void ReleaseManualControl(FNFC_Settings& Settings);

    /** Writes Settings to SettingsPath under SettingsFileMutex. */
    void PersistSettings(const FNFC_Settings& Settings);

    // --- Hardware (only touched by the control thread after Start) ---

    /** Shared EC accessor used for fan control and the EC temperature sensors. */
    FNFC_EmbeddedController EmbeddedController;

    /** Precise CPU source (Intel MSR). */
    std::unique_ptr<INFC_TemperatureSensor> CpuMsrSensor;

    /** EC's CPU temperature byte; fallback for CpuMsrSensor. */
    std::unique_ptr<INFC_TemperatureSensor> CpuEcSensor;

    /** NVML GPU source; only initialized while selected so it never wakes the dGPU otherwise. */
    std::unique_ptr<INFC_TemperatureSensor> GpuNvmlSensor;

    /** EC's GPU temperature byte; default GPU source and fallback for NVML. */
    std::unique_ptr<INFC_TemperatureSensor> GpuEcSensor;

    // --- Shared state ---

    /** Guards Settings, Snapshot and History. */
    mutable std::mutex StateMutex;

    /** Settings in effect; the control thread works on a copy each tick. */
    FNFC_Settings Settings;

    /** True when the UI pushed new settings since the last tick. */
    bool bSettingsDirty = false;

    /** Latest published state. */
    FNFC_ControllerSnapshot Snapshot;

    /** Rolling history for the graph, bounded by MaxHistorySamples. */
    std::deque<FNFC_HistorySample> History;

    /** Ten minutes at the default 1 s poll interval. */
    static constexpr size_t MaxHistorySamples = 600;

    /** Settings file path. */
    std::wstring SettingsPath;

    /** Serializes settings-file writes. */
    std::mutex SettingsFileMutex;

    // --- Thread ---

    std::thread ControlThread;
    std::condition_variable WakeCondition;
    std::mutex WakeMutex;
    bool bWakeRequested = false;
    std::atomic<bool> bStopRequested = false;

    /** True while the EC is in manual mode because of us (read by EmergencyRestore). */
    std::atomic<bool> bHoldingManualControl = false;
};
