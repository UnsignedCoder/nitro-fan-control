#include "Public/Diagnostics/NFC_HardwareProbe.h"

#include "Public/Hardware/NFC_EmbeddedController.h"
#include "Public/Hardware/NFC_NitroEcLayout.h"
#include "Public/Sensors/NFC_CpuMsrSensor.h"
#include "Public/Sensors/NFC_GpuNvmlSensor.h"

#include <windows.h>

#include <cstdio>
#include <string>

int FNFC_HardwareProbe::Run(const std::wstring& OutputPath) {
    namespace Ec = NFC_NitroEcLayout;
    std::string Report;
    char Line[256];

    Report += "Nitro Fan Control hardware probe (read-only)\n\n";
    snprintf(Line, sizeof(Line), "PawnIO driver installed: %s\n", FNFC_PawnIODriver::IsDriverInstalled() ? "yes" : "NO");
    Report += Line;

    FNFC_EmbeddedController EmbeddedController;
    const bool bEcAvailable = EmbeddedController.Initialize();
    snprintf(Line, sizeof(Line), "EC access: %s\n\n", bEcAvailable ? "ok" : "FAILED");
    Report += Line;

    if (bEcAvailable) {
        Report += "EC register dump\n     00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F\n";
        for (int Row = 0; Row < 16; ++Row) {
            snprintf(Line, sizeof(Line), "%02X: ", Row * 16);
            Report += Line;
            for (int Column = 0; Column < 16; ++Column) {
                uint8_t Value = 0;
                if (EmbeddedController.ReadRegister(static_cast<uint8_t>(Row * 16 + Column), Value)) {
                    snprintf(Line, sizeof(Line), "%02X ", Value);
                } else {
                    snprintf(Line, sizeof(Line), "?? ");
                }
                Report += Line;
            }
            Report += "\n";
        }

        auto ReadOrMinusOne = [&EmbeddedController](uint8_t Register) {
            uint8_t Value = 0;
            return EmbeddedController.ReadRegister(Register, Value) ? static_cast<int>(Value) : -1;
        };
        uint16_t CpuRpm = 0;
        uint16_t GpuRpm = 0;
        EmbeddedController.ReadWord(Ec::CpuFanRpmLowRegister, Ec::CpuFanRpmHighRegister, CpuRpm);
        EmbeddedController.ReadWord(Ec::GpuFanRpmLowRegister, Ec::GpuFanRpmHighRegister, GpuRpm);

        Report += "\nDecoded\n";
        snprintf(Line, sizeof(Line), "  0x03 unlock/mode   : 0x%02X (NitroSense bit %s)\n", ReadOrMinusOne(Ec::UnlockRegister), (ReadOrMinusOne(Ec::UnlockRegister) & Ec::UnlockBit) ? "set" : "clear");
        Report += Line;
        snprintf(Line, sizeof(Line), "  0x10 CoolBoost     : 0x%02X\n", ReadOrMinusOne(Ec::CoolBoostRegister));
        Report += Line;
        snprintf(Line, sizeof(Line), "  0x22 CPU fan mode  : 0x%02X (04 auto, 08 max, 0C manual)\n", ReadOrMinusOne(Ec::CpuFanModeRegister));
        Report += Line;
        snprintf(Line, sizeof(Line), "  0x21 GPU fan mode  : 0x%02X (10 auto, 20 max, 30 manual)\n", ReadOrMinusOne(Ec::GpuFanModeRegister));
        Report += Line;
        snprintf(Line, sizeof(Line), "  0x37 CPU fan duty  : %d %%\n  0x3A GPU fan duty  : %d %%\n", ReadOrMinusOne(Ec::CpuFanSpeedRegister), ReadOrMinusOne(Ec::GpuFanSpeedRegister));
        Report += Line;
        snprintf(Line, sizeof(Line), "  CPU fan RPM        : %u\n  GPU fan RPM        : %u\n", CpuRpm, GpuRpm);
        Report += Line;
        snprintf(Line, sizeof(Line), "  0xA7 CPU temp (EC) : %d C\n  0x32 GPU temp (EC) : %d C\n", ReadOrMinusOne(Ec::CpuTemperatureRegister), ReadOrMinusOne(Ec::GpuTemperatureRegister));
        Report += Line;
    }

    Report += "\nOther temperature sources\n";
    FNFC_CpuMsrSensor CpuSensor;
    FNFC_TemperatureReading Reading;
    if (CpuSensor.Initialize() && CpuSensor.ReadTemperature(Reading)) {
        snprintf(Line, sizeof(Line), "  CPU package (MSR)  : %.0f C, throttling %s, throttle point %.0f C\n",
                 Reading.Celsius, Reading.bThermalThrottling ? "YES" : "no", Reading.ThrottleCelsius);
    } else {
        snprintf(Line, sizeof(Line), "  CPU package (MSR)  : unavailable\n");
    }
    Report += Line;
    FNFC_GpuNvmlSensor GpuSensor;
    if (GpuSensor.Initialize() && GpuSensor.ReadTemperature(Reading)) {
        snprintf(Line, sizeof(Line), "  GPU (NVML)         : %.0f C, thermal slowdown %s\n", Reading.Celsius, Reading.bThermalThrottling ? "YES" : "no");
    } else {
        snprintf(Line, sizeof(Line), "  GPU (NVML)         : unavailable\n");
    }
    Report += Line;
    GpuSensor.Shutdown();
    CpuSensor.Shutdown();

    FILE* File = nullptr;
    if (_wfopen_s(&File, OutputPath.c_str(), L"wb") == 0 && File) {
        fwrite(Report.data(), 1, Report.size(), File);
        fclose(File);
    }
    return bEcAvailable ? 0 : 1;
}
