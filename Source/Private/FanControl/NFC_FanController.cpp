#include "Public/FanControl/NFC_FanController.h"

#include "Public/Core/NFC_Logging.h"
#include "Public/Hardware/NFC_NitroEcLayout.h"
#include "Public/Sensors/NFC_CpuMsrSensor.h"
#include "Public/Sensors/NFC_EcTemperatureSensor.h"
#include "Public/Sensors/NFC_GpuNvmlSensor.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {
    /**
     * After throttling or a critical temperature ends, keep that chip's fan at 100 % this
     * long so the chip actually gets back below its limit instead of bouncing on and off it.
     */
    constexpr double SafetyHoldSeconds = 15.0;

    /** Minimum gap between "EC dropped manual mode" notifications, so a fight with NitroSense can't spam. */
    constexpr double RecoveryNotifyIntervalSeconds = 60.0;

    using FClock = std::chrono::steady_clock;
}

FNFC_FanController::~FNFC_FanController() {
    Stop();
}

void FNFC_FanController::Start(const FNFC_Settings& InitialSettings, const std::wstring& InSettingsPath) {
    if (ControlThread.joinable()) {
        return;
    }
    SettingsPath = InSettingsPath;
    {
        std::lock_guard Lock(StateMutex);
        Settings = InitialSettings;
        Snapshot.bDriverInstalled = FNFC_PawnIODriver::IsDriverInstalled();
    }

    EmbeddedController.Initialize();
    CpuMsrSensor = std::make_unique<FNFC_CpuMsrSensor>();
    CpuEcSensor = std::make_unique<FNFC_EcTemperatureSensor>(EmbeddedController, NFC_NitroEcLayout::CpuTemperatureRegister, "Embedded controller");
    GpuNvmlSensor = std::make_unique<FNFC_GpuNvmlSensor>();
    GpuEcSensor = std::make_unique<FNFC_EcTemperatureSensor>(EmbeddedController, NFC_NitroEcLayout::GpuTemperatureRegister, "Embedded controller");

    bStopRequested = false;
    ControlThread = std::thread([this]() { ControlLoop(); });
    NFC_LOG(LogFanControl, Log, "Fan controller started");
}

void FNFC_FanController::Stop() {
    if (!ControlThread.joinable()) {
        return;
    }
    bStopRequested = true;
    RequestImmediateUpdate();
    ControlThread.join();

    CpuMsrSensor->Shutdown();
    GpuNvmlSensor->Shutdown();
    EmbeddedController.Shutdown();
    NFC_LOG(LogFanControl, Log, "Fan controller stopped; fans handed back to the EC");
}

void FNFC_FanController::EmergencyRestore() {
    if (!bHoldingManualControl || !EmbeddedController.IsAvailable()) {
        return;
    }
    // Mode registers first: that alone gives the EC its own curve back, which is
    // what matters for thermals. 0x03 and CoolBoost are restored on the next start
    // from the persisted values.
    EmbeddedController.WriteRegister(NFC_NitroEcLayout::CpuFanModeRegister, NFC_NitroEcLayout::CpuFanModeAuto);
    EmbeddedController.WriteRegister(NFC_NitroEcLayout::GpuFanModeRegister, NFC_NitroEcLayout::GpuFanModeAuto);
    bHoldingManualControl = false;
}

void FNFC_FanController::ApplySettings(const FNFC_Settings& NewSettings, bool bPersist) {
    FNFC_Settings Copy;
    {
        std::lock_guard Lock(StateMutex);
        // The crash-recovery fields are owned by the control thread; never let a UI copy overwrite them.
        const int SavedUnlock = Settings.SavedUnlockRegisterValue;
        const int SavedCoolBoost = Settings.SavedCoolBoostValue;
        Settings = NewSettings;
        Settings.SavedUnlockRegisterValue = SavedUnlock;
        Settings.SavedCoolBoostValue = SavedCoolBoost;
        bSettingsDirty = true;
        Copy = Settings;
    }
    if (bPersist) {
        PersistSettings(Copy);
    }
    RequestImmediateUpdate();
}

FNFC_Settings FNFC_FanController::GetSettings() const {
    std::lock_guard Lock(StateMutex);
    return Settings;
}

FNFC_ControllerSnapshot FNFC_FanController::GetSnapshot() const {
    std::lock_guard Lock(StateMutex);
    return Snapshot;
}

void FNFC_FanController::GetHistory(std::vector<FNFC_HistorySample>& OutSamples) const {
    std::lock_guard Lock(StateMutex);
    OutSamples.assign(History.begin(), History.end());
}

void FNFC_FanController::RequestImmediateUpdate() {
    {
        std::lock_guard Lock(WakeMutex);
        bWakeRequested = true;
    }
    WakeCondition.notify_all();
}

void FNFC_FanController::PersistSettings(const FNFC_Settings& SettingsToSave) {
    std::lock_guard Lock(SettingsFileMutex);
    SettingsToSave.Save(SettingsPath);
}

bool FNFC_FanController::TakeManualControl(FNFC_Settings& ActiveSettings, const std::array<bool, NFC_FanCount>& ManualFans) {
    namespace Ec = NFC_NitroEcLayout;
    bool bAllWritesSucceeded = true;
    bool bRestoreValuesChanged = false;

    uint8_t UnlockValue = 0;
    if (!EmbeddedController.ReadRegister(Ec::UnlockRegister, UnlockValue)) {
        return false;
    }
    if (ActiveSettings.SavedUnlockRegisterValue < 0) {
        // First takeover this session (or ever): remember what to put back.
        ActiveSettings.SavedUnlockRegisterValue = UnlockValue;
        bRestoreValuesChanged = true;
    }
    if ((UnlockValue & Ec::UnlockBit) == 0) {
        bAllWritesSucceeded &= EmbeddedController.WriteRegister(Ec::UnlockRegister, static_cast<uint8_t>(UnlockValue | Ec::UnlockBit));
    }

    // CoolBoost only shapes Acer's automatic curve. Turn it off only while no fan is
    // on that curve; a fan left on Auto keeps whatever boost the user had set.
    const bool bAnyFanOnAuto = std::find(ManualFans.begin(), ManualFans.end(), false) != ManualFans.end();
    uint8_t CoolBoost = 0;
    if (ActiveSettings.bDisableCoolBoostWhileManual && !bAnyFanOnAuto) {
        if (EmbeddedController.ReadRegister(Ec::CoolBoostRegister, CoolBoost)) {
            if (ActiveSettings.SavedCoolBoostValue < 0) {
                ActiveSettings.SavedCoolBoostValue = CoolBoost;
                bRestoreValuesChanged = true;
            }
            if (CoolBoost != 0) {
                bAllWritesSucceeded &= EmbeddedController.WriteRegister(Ec::CoolBoostRegister, 0);
            }
        }
    } else if (ActiveSettings.SavedCoolBoostValue >= 0 && EmbeddedController.ReadRegister(Ec::CoolBoostRegister, CoolBoost)
               && CoolBoost != static_cast<uint8_t>(ActiveSettings.SavedCoolBoostValue)) {
        bAllWritesSucceeded &= EmbeddedController.WriteRegister(Ec::CoolBoostRegister, static_cast<uint8_t>(ActiveSettings.SavedCoolBoostValue));
    }

    bAllWritesSucceeded &= EmbeddedController.WriteRegister(Ec::CpuFanModeRegister, ManualFans[0] ? Ec::CpuFanModeManual : Ec::CpuFanModeAuto);
    bAllWritesSucceeded &= EmbeddedController.WriteRegister(Ec::GpuFanModeRegister, ManualFans[1] ? Ec::GpuFanModeManual : Ec::GpuFanModeAuto);

    if (bRestoreValuesChanged) {
        // Persist before anything else can go wrong, so a crash still restores correctly next start.
        {
            std::lock_guard Lock(StateMutex);
            Settings.SavedUnlockRegisterValue = ActiveSettings.SavedUnlockRegisterValue;
            Settings.SavedCoolBoostValue = ActiveSettings.SavedCoolBoostValue;
        }
        PersistSettings(ActiveSettings);
    }
    bHoldingManualControl = true;
    return bAllWritesSucceeded;
}

void FNFC_FanController::ReleaseManualControl(FNFC_Settings& ActiveSettings) {
    namespace Ec = NFC_NitroEcLayout;
    const bool bHadRestoreValues = ActiveSettings.SavedUnlockRegisterValue >= 0 || ActiveSettings.SavedCoolBoostValue >= 0;
    if (!bHoldingManualControl && !bHadRestoreValues) {
        return;
    }
    if (!EmbeddedController.IsAvailable()) {
        return;
    }

    EmbeddedController.WriteRegister(Ec::CpuFanModeRegister, Ec::CpuFanModeAuto);
    EmbeddedController.WriteRegister(Ec::GpuFanModeRegister, Ec::GpuFanModeAuto);
    if (ActiveSettings.SavedCoolBoostValue >= 0) {
        EmbeddedController.WriteRegister(Ec::CoolBoostRegister, static_cast<uint8_t>(ActiveSettings.SavedCoolBoostValue));
    }
    if (ActiveSettings.SavedUnlockRegisterValue >= 0) {
        EmbeddedController.WriteRegister(Ec::UnlockRegister, static_cast<uint8_t>(ActiveSettings.SavedUnlockRegisterValue));
    }
    bHoldingManualControl = false;
    NFC_LOG(LogFanControl, Log, "Fans returned to EC auto mode (0x03 restored to 0x%02X)", ActiveSettings.SavedUnlockRegisterValue);

    ActiveSettings.SavedUnlockRegisterValue = -1;
    ActiveSettings.SavedCoolBoostValue = -1;
    {
        std::lock_guard Lock(StateMutex);
        Settings.SavedUnlockRegisterValue = -1;
        Settings.SavedCoolBoostValue = -1;
    }
    PersistSettings(ActiveSettings);
}

void FNFC_FanController::ControlLoop() {
    namespace Ec = NFC_NitroEcLayout;

    const FClock::time_point StartTime = FClock::now();
    FClock::time_point LastTickTime = StartTime;
    // Per chip, indexed like the fans: [0] CPU, [1] GPU. Throttling maxes only the throttling chip's fan.
    std::array<FClock::time_point, NFC_FanCount> LastThrottleTimes = {StartTime - std::chrono::hours(1), StartTime - std::chrono::hours(1)};
    std::array<FClock::time_point, NFC_FanCount> LastCriticalTimes = LastThrottleTimes;
    FClock::time_point LastRecoveryNotifyTime = StartTime - std::chrono::hours(1);

    FNFC_Settings ActiveSettings = GetSettings();
    ENFC_CpuSensorSource InitializedCpuSource = ActiveSettings.CpuSensor;
    ENFC_GpuSensorSource InitializedGpuSource = ActiveSettings.GpuSensor;
    bool bCpuPrimaryReady = InitializedCpuSource == ENFC_CpuSensorSource::IntelMsr ? CpuMsrSensor->Initialize() : false;
    bool bGpuPrimaryReady = InitializedGpuSource == ENFC_GpuSensorSource::Nvml ? GpuNvmlSensor->Initialize() : false;

    int ConsecutiveReadFailures = 0;
    std::string LastFailsafeText;
    std::array<float, NFC_FanCount> HysteresisTemperature = {-1.0f, -1.0f};
    std::array<float, NFC_FanCount> AppliedPercent = {0.0f, 0.0f};
    // Per fan: was it driven from here last tick? A fan leaving Auto starts its ramp from its current speed.
    std::array<bool, NFC_FanCount> bFanWasManual = {false, false};
    // Which fans were driven from here on the previous tick, to tell a user mode change from the EC dropping control.
    std::array<bool, NFC_FanCount> LastManualFans = {false, false};

    // A previous session that crashed in manual mode left restore values behind.
    // If the user is in Auto now, put the EC back the way it was right away.
    ENFC_FanMode StartupMode = ENFC_FanMode::Curve;
    if (ActiveSettings.GetSharedMode(StartupMode) && StartupMode == ENFC_FanMode::Auto && ActiveSettings.SavedUnlockRegisterValue >= 0) {
        NFC_LOG(LogFanControl, Warning, "Previous session did not exit cleanly; restoring EC registers");
        ReleaseManualControl(ActiveSettings);
    }

    while (true) {
        const bool bStopping = bStopRequested;
        const FClock::time_point Now = FClock::now();
        const float DeltaSeconds = std::clamp(std::chrono::duration<float>(Now - LastTickTime).count(), 0.05f, 5.0f);
        LastTickTime = Now;

        // --- Settings ---
        {
            std::lock_guard Lock(StateMutex);
            if (bSettingsDirty) {
                ActiveSettings = Settings;
                bSettingsDirty = false;
            }
        }
        if (bStopping) {
            ReleaseManualControl(ActiveSettings);
            return;
        }

        // Swap sensor sources only when the user changed them, so NVML is never
        // touched (and the dGPU never woken) unless it is the selected source.
        if (ActiveSettings.CpuSensor != InitializedCpuSource) {
            CpuMsrSensor->Shutdown();
            InitializedCpuSource = ActiveSettings.CpuSensor;
            bCpuPrimaryReady = InitializedCpuSource == ENFC_CpuSensorSource::IntelMsr ? CpuMsrSensor->Initialize() : false;
        }
        if (ActiveSettings.GpuSensor != InitializedGpuSource) {
            GpuNvmlSensor->Shutdown();
            InitializedGpuSource = ActiveSettings.GpuSensor;
            bGpuPrimaryReady = InitializedGpuSource == ENFC_GpuSensorSource::Nvml ? GpuNvmlSensor->Initialize() : false;
        }

        // --- Sensors ---
        FNFC_ControllerSnapshot NewSnapshot;
        NewSnapshot.bDriverInstalled = Snapshot.bDriverInstalled;
        NewSnapshot.bEcAvailable = EmbeddedController.IsAvailable();

        if (bCpuPrimaryReady && CpuMsrSensor->ReadTemperature(NewSnapshot.Cpu)) {
            NewSnapshot.bCpuValid = true;
            NewSnapshot.CpuSensorName = CpuMsrSensor->GetDisplayName();
        } else if (CpuEcSensor->ReadTemperature(NewSnapshot.Cpu)) {
            NewSnapshot.bCpuValid = true;
            NewSnapshot.CpuSensorName = CpuEcSensor->GetDisplayName();
        }
        if (bGpuPrimaryReady && GpuNvmlSensor->ReadTemperature(NewSnapshot.Gpu)) {
            NewSnapshot.bGpuValid = true;
            NewSnapshot.GpuSensorName = GpuNvmlSensor->GetDisplayName();
        } else if (GpuEcSensor->ReadTemperature(NewSnapshot.Gpu)) {
            NewSnapshot.bGpuValid = true;
            NewSnapshot.GpuSensorName = GpuEcSensor->GetDisplayName();
        }
        // The CPU is the one that throttles first on this chassis; losing it is what
        // matters. A missing GPU reading alone still counts so a dead EC is caught.
        if (NewSnapshot.bCpuValid && NewSnapshot.bGpuValid) {
            ConsecutiveReadFailures = 0;
        } else {
            ++ConsecutiveReadFailures;
            NFC_LOG(LogSensors, Warning, "Temperature read failed (CPU %s, GPU %s), %d in a row",
                    NewSnapshot.bCpuValid ? "ok" : "failed", NewSnapshot.bGpuValid ? "ok" : "failed", ConsecutiveReadFailures);
        }

        // --- Fan tachometers ---
        uint16_t Rpm = 0;
        NewSnapshot.Fans[0].bRpmValid = EmbeddedController.ReadWord(Ec::CpuFanRpmLowRegister, Ec::CpuFanRpmHighRegister, Rpm);
        NewSnapshot.Fans[0].Rpm = Rpm;
        NewSnapshot.Fans[1].bRpmValid = EmbeddedController.ReadWord(Ec::GpuFanRpmLowRegister, Ec::GpuFanRpmHighRegister, Rpm);
        NewSnapshot.Fans[1].Rpm = Rpm;

        // --- Safety overrides ---
        // Peak, not average: the CPU curve follows the core average, but safety must see the hottest spot.
        const std::array<float, NFC_FanCount> PeakCelsius = {NewSnapshot.bCpuValid ? NewSnapshot.Cpu.GetPeakCelsius() : 0.0f,
                                                             NewSnapshot.bGpuValid ? NewSnapshot.Gpu.GetPeakCelsius() : 0.0f};
        const std::array<bool, NFC_FanCount> bThrottlingNow = {NewSnapshot.bCpuValid && NewSnapshot.Cpu.bThermalThrottling,
                                                               NewSnapshot.bGpuValid && NewSnapshot.Gpu.bThermalThrottling};
        std::array<bool, NFC_FanCount> bThrottleHold = {};
        std::array<bool, NFC_FanCount> bCriticalHold = {};
        for (int ChipIndex = 0; ChipIndex < NFC_FanCount; ++ChipIndex) {
            if (bThrottlingNow[ChipIndex]) {
                LastThrottleTimes[ChipIndex] = Now;
            }
            if (PeakCelsius[ChipIndex] >= ActiveSettings.CriticalTemperatureCelsius) {
                LastCriticalTimes[ChipIndex] = Now;
            }
            bThrottleHold[ChipIndex] = ActiveSettings.bMaxFansWhenThrottling
                                    && std::chrono::duration<double>(Now - LastThrottleTimes[ChipIndex]).count() < SafetyHoldSeconds;
            bCriticalHold[ChipIndex] = std::chrono::duration<double>(Now - LastCriticalTimes[ChipIndex]).count() < SafetyHoldSeconds;
        }

        // Throttling and critical temperature force only the fan of the chip that is too hot:
        // fan 0 cools the CPU, fan 1 the GPU. Only sensor loss forces both, since a missing
        // reading leaves nothing to judge by.
        std::string FailsafeReason;
        std::array<bool, NFC_FanCount> bForcedMax = {};
        if (ConsecutiveReadFailures >= ActiveSettings.FailsafeAfterReadFailures) {
            FailsafeReason = "Temperature sensor lost";
            bForcedMax = {true, true};
        } else {
            // Per chip, critical wins over throttling for the label; both holds last 15 s,
            // so the text stays put instead of flipping every tick near the limit.
            constexpr const char* ChipNames[NFC_FanCount] = {"CPU", "GPU"};
            std::array<const char*, NFC_FanCount> ChipReasons = {};
            for (int ChipIndex = 0; ChipIndex < NFC_FanCount; ++ChipIndex) {
                bForcedMax[ChipIndex] = bCriticalHold[ChipIndex] || bThrottleHold[ChipIndex];
                ChipReasons[ChipIndex] = bCriticalHold[ChipIndex] ? "critical temperature"
                                       : bThrottleHold[ChipIndex] ? "thermal throttling"
                                                                  : nullptr;
            }
            if (ChipReasons[0] && ChipReasons[1] && std::string(ChipReasons[0]) == ChipReasons[1]) {
                FailsafeReason = std::string("CPU and GPU ") + ChipReasons[0];
            } else {
                for (int ChipIndex = 0; ChipIndex < NFC_FanCount; ++ChipIndex) {
                    if (ChipReasons[ChipIndex]) {
                        FailsafeReason += (FailsafeReason.empty() ? "" : ", ") + std::string(ChipNames[ChipIndex]) + " " + ChipReasons[ChipIndex];
                    }
                }
            }
        }
        const bool bFailsafeActive = !FailsafeReason.empty();
        NewSnapshot.bFailsafeActive = bFailsafeActive;
        NewSnapshot.FailsafeReason = FailsafeReason;
        for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
            NewSnapshot.Fans[FanIndex].bForcedMax = bForcedMax[FanIndex];
        }
        // Announce on every change of reason or affected fans, e.g. the GPU joining a CPU throttle.
        const std::string FailsafeText = bFailsafeActive ? FailsafeReason + ", " + NewSnapshot.GetForcedFansLabel() + " at 100%" : std::string();
        if (FailsafeText != LastFailsafeText) {
            if (bFailsafeActive) {
                NFC_LOG(LogFanControl, Warning, "Safety override: %s", FailsafeText.c_str());
            } else {
                NFC_LOG(LogFanControl, Log, "Safety override cleared");
            }
            OnFailsafeChanged.Broadcast(bFailsafeActive, FailsafeText);
            LastFailsafeText = FailsafeText;
        }

        // --- Target duty per fan ---
        // A safety override takes manual control even in Auto mode: Acer's own curve
        // is exactly what fails to max the fans under throttling.
        // Each fan has its own mode register, so one fan can stay on Acer's curve while
        // the other is driven from here.
        std::array<bool, NFC_FanCount> ManualFans = {};
        for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
            ManualFans[FanIndex] = NewSnapshot.bEcAvailable && (ActiveSettings.FanModes[FanIndex] != ENFC_FanMode::Auto || bForcedMax[FanIndex]);
        }
        const bool bWantManual = std::find(ManualFans.begin(), ManualFans.end(), true) != ManualFans.end();
        for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
            FNFC_FanState& Fan = NewSnapshot.Fans[FanIndex];
            const FNFC_FanSettings& FanSettings = ActiveSettings.Fans[FanIndex];
            Fan.Mode = ActiveSettings.FanModes[FanIndex];

            // Curve inputs use the steady reading (CPU core average), not the safety peak.
            const float HottestCurveCelsius = std::max(NewSnapshot.bCpuValid ? NewSnapshot.Cpu.Celsius : 0.0f,
                                                       NewSnapshot.bGpuValid ? NewSnapshot.Gpu.Celsius : 0.0f);
            float SourceCelsius = 0.0f;
            switch (FanSettings.Source) {
                case ENFC_TemperatureSource::Cpu:
                    SourceCelsius = NewSnapshot.bCpuValid ? NewSnapshot.Cpu.Celsius : HottestCurveCelsius;
                    break;
                case ENFC_TemperatureSource::Gpu:
                    SourceCelsius = NewSnapshot.bGpuValid ? NewSnapshot.Gpu.Celsius : HottestCurveCelsius;
                    break;
                case ENFC_TemperatureSource::Hottest:
                    SourceCelsius = HottestCurveCelsius;
                    break;
            }
            Fan.SourceTemperatureCelsius = SourceCelsius;

            // Hysteresis: follow rises immediately, but only follow a fall once it
            // exceeds the band, so small wobbles around a curve point don't make
            // the fan hunt up and down.
            float& EffectiveCelsius = HysteresisTemperature[FanIndex];
            if (EffectiveCelsius < 0.0f || SourceCelsius > EffectiveCelsius) {
                EffectiveCelsius = SourceCelsius;
            } else if (SourceCelsius < EffectiveCelsius - ActiveSettings.HysteresisCelsius) {
                EffectiveCelsius = SourceCelsius + ActiveSettings.HysteresisCelsius;
            }

            float TargetPercent = 0.0f;
            switch (Fan.Mode) {
                case ENFC_FanMode::Auto:  TargetPercent = 0.0f;                                         break;
                case ENFC_FanMode::Curve: TargetPercent = FanSettings.Curve.Evaluate(EffectiveCelsius); break;
                case ENFC_FanMode::Max:   TargetPercent = 100.0f;                                       break;
            }
            if (Fan.bForcedMax) {
                TargetPercent = 100.0f;
            }
            Fan.TargetPercent = TargetPercent;

            if (!ManualFans[FanIndex]) {
                // EC is driving; we don't know its duty, the UI estimates it from RPM.
                Fan.AppliedPercent = -1.0f;
                bFanWasManual[FanIndex] = false;
                continue;
            }
            float& Applied = AppliedPercent[FanIndex];
            if (!bHoldingManualControl || !bFanWasManual[FanIndex]) {
                bFanWasManual[FanIndex] = true;
                // Fresh takeover: start the ramp from the fan's current speed (~7000 RPM at
                // 100 %), so taking control never drops a spinning fan to 0 and back up.
                Applied = std::clamp(Fan.Rpm / 70.0f, 0.0f, 100.0f);
            }
            if (Fan.bForcedMax) {
                Applied = 100.0f;
            } else if (TargetPercent > Applied) {
                Applied = std::min(TargetPercent, Applied + ActiveSettings.RampUpPercentPerSecond * DeltaSeconds);
            } else {
                Applied = std::max(TargetPercent, Applied - ActiveSettings.RampDownPercentPerSecond * DeltaSeconds);
            }
            Fan.AppliedPercent = Applied;
        }

        // --- Embedded controller ---
        if (bWantManual) {
            uint8_t UnlockValue = 0;
            uint8_t CpuMode = 0;
            uint8_t GpuMode = 0;
            const bool bStateRead = EmbeddedController.ReadRegister(Ec::UnlockRegister, UnlockValue)
                                 && EmbeddedController.ReadRegister(Ec::CpuFanModeRegister, CpuMode)
                                 && EmbeddedController.ReadRegister(Ec::GpuFanModeRegister, GpuMode);
            NewSnapshot.UnlockRegisterValue = bStateRead ? UnlockValue : -1;
            const uint8_t WantedCpuMode = ManualFans[0] ? Ec::CpuFanModeManual : Ec::CpuFanModeAuto;
            const uint8_t WantedGpuMode = ManualFans[1] ? Ec::GpuFanModeManual : Ec::GpuFanModeAuto;
            const bool bEcInManual = bStateRead && (UnlockValue & Ec::UnlockBit) != 0
                                  && CpuMode == WantedCpuMode && GpuMode == WantedGpuMode;
            // A mode change by the user is expected; only an unprompted drop is worth a warning.
            const bool bModesChanged = ManualFans != LastManualFans;
            LastManualFans = ManualFans;
            if (!bEcInManual) {
                const bool bWasHolding = bHoldingManualControl && !bModesChanged;
                if (TakeManualControl(ActiveSettings, ManualFans) && bWasHolding) {
                    // We already had control and the EC dropped it: resume from sleep or NitroSense interfering.
                    NFC_LOG(LogFanControl, Warning, "EC left manual mode (0x03=0x%02X, CPU 0x%02X, GPU 0x%02X); re-applied", UnlockValue, CpuMode, GpuMode);
                    if (std::chrono::duration<double>(Now - LastRecoveryNotifyTime).count() > RecoveryNotifyIntervalSeconds) {
                        LastRecoveryNotifyTime = Now;
                        OnControlRecovered.Broadcast("The laptop reset its fan mode (sleep or NitroSense). Custom control was re-applied.");
                    }
                } else if (!bWasHolding) {
                    NFC_LOG(LogFanControl, Log, "Took fan control (0x03 was 0x%02X): CPU fan %s, GPU fan %s", UnlockValue,
                            ManualFans[0] ? "manual" : "Acer auto", ManualFans[1] ? "manual" : "Acer auto");
                }
            }
            // Written every tick, not only on change: the EC silently reverts duty
            // after some events and rewriting is cheap. A fan left on Auto is not touched.
            if (ManualFans[0]) {
                EmbeddedController.WriteRegister(Ec::CpuFanSpeedRegister, static_cast<uint8_t>(std::lround(AppliedPercent[0])));
            }
            if (ManualFans[1]) {
                EmbeddedController.WriteRegister(Ec::GpuFanSpeedRegister, static_cast<uint8_t>(std::lround(AppliedPercent[1])));
            }
            NewSnapshot.bManualControlActive = true;
        } else {
            LastManualFans = ManualFans;
            ReleaseManualControl(ActiveSettings);
            uint8_t UnlockValue = 0;
            NewSnapshot.UnlockRegisterValue = EmbeddedController.ReadRegister(Ec::UnlockRegister, UnlockValue) ? UnlockValue : -1;
        }

        // --- Publish ---
        {
            std::lock_guard Lock(StateMutex);
            NewSnapshot.TickCount = Snapshot.TickCount + 1;
            Snapshot = NewSnapshot;
            FNFC_HistorySample Sample;
            Sample.TimeSeconds = std::chrono::duration<double>(Now - StartTime).count();
            Sample.CpuCelsius = NewSnapshot.bCpuValid ? NewSnapshot.Cpu.Celsius : 0.0f;
            Sample.GpuCelsius = NewSnapshot.bGpuValid ? NewSnapshot.Gpu.Celsius : 0.0f;
            // In auto mode we don't know the EC's duty; approximate it from RPM (≈7000 RPM at 100 %).
            Sample.CpuFanPercent = NewSnapshot.bManualControlActive ? NewSnapshot.Fans[0].AppliedPercent : std::clamp(NewSnapshot.Fans[0].Rpm / 70.0f, 0.0f, 100.0f);
            Sample.GpuFanPercent = NewSnapshot.bManualControlActive ? NewSnapshot.Fans[1].AppliedPercent : std::clamp(NewSnapshot.Fans[1].Rpm / 70.0f, 0.0f, 100.0f);
            History.push_back(Sample);
            if (History.size() > MaxHistorySamples) {
                History.pop_front();
            }
        }

        // --- Wait for next tick (or an early wake from settings/resume/stop) ---
        std::unique_lock WakeLock(WakeMutex);
        WakeCondition.wait_for(WakeLock, std::chrono::milliseconds(ActiveSettings.PollIntervalMs), [this]() { return bWakeRequested; });
        bWakeRequested = false;
    }
}
