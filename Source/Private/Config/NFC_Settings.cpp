#include "Public/Config/NFC_Settings.h"

#include "Public/Core/NFC_Logging.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

FNFC_Settings::FNFC_Settings() {
    Fans[static_cast<int>(ENFC_FanId::Cpu)].Source = ENFC_TemperatureSource::Cpu;
    Fans[static_cast<int>(ENFC_FanId::Cpu)].Curve = FNFC_FanCurve::MakePreset(ENFC_CurvePreset::Balanced, ENFC_FanId::Cpu);
    Fans[static_cast<int>(ENFC_FanId::Gpu)].Source = ENFC_TemperatureSource::Gpu;
    Fans[static_cast<int>(ENFC_FanId::Gpu)].Curve = FNFC_FanCurve::MakePreset(ENFC_CurvePreset::Balanced, ENFC_FanId::Gpu);
}

bool FNFC_Settings::GetSharedMode(ENFC_FanMode& OutMode) const {
    OutMode = FanModes[0];
    return std::all_of(FanModes.begin(), FanModes.end(), [&OutMode](ENFC_FanMode FanMode) { return FanMode == OutMode; });
}

bool FNFC_Settings::AnyFanInMode(ENFC_FanMode InMode) const {
    return std::find(FanModes.begin(), FanModes.end(), InMode) != FanModes.end();
}

void FNFC_Settings::SetAllFanModes(ENFC_FanMode InMode) {
    FanModes.fill(InMode);
}

std::wstring FNFC_Settings::GetSettingsDirectory() {
    PWSTR AppDataPath = nullptr;
    std::wstring Directory;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &AppDataPath))) {
        Directory = std::wstring(AppDataPath) + L"\\NitroFanControl";
        CoTaskMemFree(AppDataPath);
    } else {
        Directory = L".\\NitroFanControl";
    }
    CreateDirectoryW(Directory.c_str(), nullptr);
    return Directory;
}

bool FNFC_Settings::ParseCurve(const std::string& Text, FNFC_FanCurve& OutCurve) {
    FNFC_FanCurve Curve;
    std::stringstream Stream(Text);
    std::string Pair;
    while (std::getline(Stream, Pair, ',') && Curve.Points.size() < FNFC_FanCurve::MaxPoints) {
        float Temperature = 0.0f;
        float Percent = 0.0f;
        if (sscanf_s(Pair.c_str(), "%f:%f", &Temperature, &Percent) == 2) {
            Curve.Points.push_back({Temperature, Percent});
        }
    }
    if (Curve.Points.size() < FNFC_FanCurve::MinPoints) {
        return false;
    }
    Curve.Normalize();
    OutCurve = Curve;
    return true;
}

std::string FNFC_Settings::FormatCurve(const FNFC_FanCurve& Curve) {
    std::string Text;
    for (size_t PointIndex = 0; PointIndex < Curve.Points.size(); ++PointIndex) {
        char Buffer[48];
        snprintf(Buffer, sizeof(Buffer), "%s%.1f:%.1f", PointIndex ? "," : "", Curve.Points[PointIndex].TemperatureCelsius, Curve.Points[PointIndex].FanPercent);
        Text += Buffer;
    }
    return Text;
}

bool FNFC_Settings::Load(const std::wstring& FilePath) {
    std::ifstream File(FilePath);
    if (!File) {
        NFC_LOG(LogSettings, Log, "No settings file yet; using defaults");
        return false;
    }

    // Each key maps onto one field; values outside their valid range are clamped
    // rather than rejected so a hand-edited file degrades gracefully.
    std::string Line;
    int LineNumber = 0;
    while (std::getline(File, Line)) {
        ++LineNumber;
        if (Line.empty() || Line[0] == '#' || Line[0] == ';') {
            continue;
        }
        const size_t Separator = Line.find('=');
        if (Separator == std::string::npos) {
            NFC_LOG(LogSettings, Warning, "settings.ini line %d has no '=', ignored", LineNumber);
            continue;
        }
        const std::string Key = Line.substr(0, Separator);
        const std::string Value = Line.substr(Separator + 1);
        const int IntValue = atoi(Value.c_str());
        const float FloatValue = static_cast<float>(atof(Value.c_str()));

        if (Key == "Mode") {
            // v1.0/v1.1 stored one mode for both fans; per-fan keys written after it win.
            SetAllFanModes(static_cast<ENFC_FanMode>(std::clamp(IntValue, 0, 2)));
        } else if (Key == "CpuFanMode" || Key == "GpuFanMode") {
            FanModes[Key == "CpuFanMode" ? 0 : 1] = static_cast<ENFC_FanMode>(std::clamp(IntValue, 0, 2));
        } else if (Key == "PollIntervalMs") {
            PollIntervalMs = std::clamp(IntValue, 250, 5000);
        } else if (Key == "HysteresisCelsius") {
            HysteresisCelsius = std::clamp(FloatValue, 0.0f, 15.0f);
        } else if (Key == "RampUpPercentPerSecond") {
            RampUpPercentPerSecond = std::clamp(FloatValue, 1.0f, 100.0f);
        } else if (Key == "RampDownPercentPerSecond") {
            RampDownPercentPerSecond = std::clamp(FloatValue, 1.0f, 100.0f);
        } else if (Key == "CriticalTemperatureCelsius") {
            CriticalTemperatureCelsius = std::clamp(FloatValue, 70.0f, 100.0f);
        } else if (Key == "FailsafeAfterReadFailures") {
            FailsafeAfterReadFailures = std::clamp(IntValue, 1, 20);
        } else if (Key == "MaxFansWhenThrottling") {
            bMaxFansWhenThrottling = IntValue != 0;
        } else if (Key == "DisableCoolBoostWhileManual") {
            bDisableCoolBoostWhileManual = IntValue != 0;
        } else if (Key == "CpuSensor") {
            CpuSensor = static_cast<ENFC_CpuSensorSource>(std::clamp(IntValue, 0, 1));
        } else if (Key == "GpuSensor") {
            GpuSensor = static_cast<ENFC_GpuSensorSource>(std::clamp(IntValue, 0, 1));
        } else if (Key == "CloseToTray") {
            bCloseToTray = IntValue != 0;
        } else if (Key == "StartMinimized") {
            bStartMinimized = IntValue != 0;
        } else if (Key == "NitroSenseKeyOpensApp") {
            bNitroSenseKeyOpensApp = IntValue != 0;
        } else if (Key == "ShowSplashScreen") {
            bShowSplashScreen = IntValue != 0;
        } else if (Key == "SavedUnlockRegisterValue") {
            SavedUnlockRegisterValue = std::clamp(IntValue, -1, 255);
        } else if (Key == "SavedCoolBoostValue") {
            SavedCoolBoostValue = std::clamp(IntValue, -1, 255);
        } else if (Key == "CpuFanSource" || Key == "GpuFanSource") {
            const int FanIndex = Key == "CpuFanSource" ? 0 : 1;
            Fans[FanIndex].Source = static_cast<ENFC_TemperatureSource>(std::clamp(IntValue, 0, 2));
        } else if (Key == "CpuFanCurve" || Key == "GpuFanCurve") {
            // Format: "45:20,55:30,..." (temperature:percent pairs)
            const int FanIndex = Key == "CpuFanCurve" ? 0 : 1;
            if (!ParseCurve(Value, Fans[FanIndex].Curve)) {
                NFC_LOG(LogSettings, Warning, "%s has fewer than %zu valid points; keeping the default curve", Key.c_str(), FNFC_FanCurve::MinPoints);
            }
        } else if (Key == "UserPreset") {
            // Format: "Name;CpuSource;CpuCurve;GpuSource;GpuCurve" (one line per preset).
            std::vector<std::string> Fields;
            std::stringstream Stream(Value);
            std::string Field;
            while (std::getline(Stream, Field, ';')) {
                Fields.push_back(Field);
            }
            FNFC_UserPreset Preset;
            const bool bValid = Fields.size() == 5 && !Fields[0].empty() && Fields[0].size() <= FNFC_UserPreset::MaxNameLength
                             && ParseCurve(Fields[2], Preset.Fans[0].Curve) && ParseCurve(Fields[4], Preset.Fans[1].Curve);
            if (!bValid || UserPresets.size() >= FNFC_UserPreset::MaxPresets) {
                NFC_LOG(LogSettings, Warning, "settings.ini line %d: invalid user preset ignored", LineNumber);
                continue;
            }
            Preset.Name = Fields[0];
            Preset.Fans[0].Source = static_cast<ENFC_TemperatureSource>(std::clamp(atoi(Fields[1].c_str()), 0, 2));
            Preset.Fans[1].Source = static_cast<ENFC_TemperatureSource>(std::clamp(atoi(Fields[3].c_str()), 0, 2));
            UserPresets.push_back(Preset);
        } else {
            NFC_LOG(LogSettings, Warning, "Unknown settings key '%s' ignored", Key.c_str());
        }
    }
    NFC_LOG(LogSettings, Log, "Settings loaded");
    return true;
}

bool FNFC_Settings::Save(const std::wstring& FilePath) const {
    std::ostringstream Out;
    Out << "# Nitro Fan Control settings. Edited by the app; safe to hand-edit while it is closed.\n";
    Out << "CpuFanMode=" << static_cast<int>(FanModes[0]) << "\n";
    Out << "GpuFanMode=" << static_cast<int>(FanModes[1]) << "\n";
    Out << "PollIntervalMs=" << PollIntervalMs << "\n";
    Out << "HysteresisCelsius=" << HysteresisCelsius << "\n";
    Out << "RampUpPercentPerSecond=" << RampUpPercentPerSecond << "\n";
    Out << "RampDownPercentPerSecond=" << RampDownPercentPerSecond << "\n";
    Out << "CriticalTemperatureCelsius=" << CriticalTemperatureCelsius << "\n";
    Out << "FailsafeAfterReadFailures=" << FailsafeAfterReadFailures << "\n";
    Out << "MaxFansWhenThrottling=" << (bMaxFansWhenThrottling ? 1 : 0) << "\n";
    Out << "DisableCoolBoostWhileManual=" << (bDisableCoolBoostWhileManual ? 1 : 0) << "\n";
    Out << "CpuSensor=" << static_cast<int>(CpuSensor) << "\n";
    Out << "GpuSensor=" << static_cast<int>(GpuSensor) << "\n";
    Out << "CloseToTray=" << (bCloseToTray ? 1 : 0) << "\n";
    Out << "StartMinimized=" << (bStartMinimized ? 1 : 0) << "\n";
    Out << "NitroSenseKeyOpensApp=" << (bNitroSenseKeyOpensApp ? 1 : 0) << "\n";
    Out << "ShowSplashScreen=" << (bShowSplashScreen ? 1 : 0) << "\n";
    Out << "SavedUnlockRegisterValue=" << SavedUnlockRegisterValue << "\n";
    Out << "SavedCoolBoostValue=" << SavedCoolBoostValue << "\n";
    for (int FanIndex = 0; FanIndex < NFC_FanCount; ++FanIndex) {
        const char* Prefix = FanIndex == 0 ? "CpuFan" : "GpuFan";
        Out << Prefix << "Source=" << static_cast<int>(Fans[FanIndex].Source) << "\n";
        Out << Prefix << "Curve=" << FormatCurve(Fans[FanIndex].Curve) << "\n";
    }
    for (const FNFC_UserPreset& Preset : UserPresets) {
        Out << "UserPreset=" << Preset.Name
            << ";" << static_cast<int>(Preset.Fans[0].Source) << ";" << FormatCurve(Preset.Fans[0].Curve)
            << ";" << static_cast<int>(Preset.Fans[1].Source) << ";" << FormatCurve(Preset.Fans[1].Curve) << "\n";
    }

    // Write-then-rename so a crash mid-save never leaves a truncated settings file.
    const std::wstring TempPath = FilePath + L".tmp";
    {
        std::ofstream File(TempPath, std::ios::trunc);
        if (!File) {
            NFC_LOG(LogSettings, Error, "Cannot write settings file");
            return false;
        }
        File << Out.str();
    }
    if (!MoveFileExW(TempPath.c_str(), FilePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        NFC_LOG(LogSettings, Error, "Cannot replace settings file (error %lu)", GetLastError());
        return false;
    }
    return true;
}
