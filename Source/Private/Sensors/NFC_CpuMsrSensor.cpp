#include "Public/Sensors/NFC_CpuMsrSensor.h"

#include "Public/Core/NFC_Logging.h"
#include "NFC_ResourceIds.h"

namespace {
    constexpr uint64_t MsrTemperatureTarget = 0x1A2;
    constexpr uint64_t MsrPackageThermStatus = 0x1B1;
}

bool FNFC_CpuMsrSensor::Initialize() {
    if (!Driver.Open(NFC_IDR_PAWNIO_INTELMSR, "IntelMSR")) {
        return false;
    }
    uint64_t Msr = MsrTemperatureTarget;
    uint64_t Value = 0;
    if (!Driver.Execute("ioctl_read_msr", &Msr, 1, &Value, 1)) {
        NFC_LOG(LogSensors, Warning, "Reading IA32_TEMPERATURE_TARGET failed; assuming TjMax = 100 C");
        return true;
    }
    const uint32_t TjMax = static_cast<uint32_t>((Value >> 16) & 0xFF);
    // Guard against firmware reporting nonsense; every Intel mobile part is in this range.
    if (TjMax >= 70 && TjMax <= 115) {
        TjMaxCelsius = static_cast<float>(TjMax);
    }
    const uint32_t TccOffset = static_cast<uint32_t>((Value >> 24) & 0x3F);
    ThrottleCelsius = TjMaxCelsius - static_cast<float>(TccOffset);
    NFC_LOG(LogSensors, Log, "CPU TjMax is %.0f C, TCC offset %u C: throttling starts at %.0f C (IA32_TEMPERATURE_TARGET = 0x%08llX)",
            TjMaxCelsius, TccOffset, ThrottleCelsius, static_cast<unsigned long long>(Value));
    return true;
}

void FNFC_CpuMsrSensor::Shutdown() {
    Driver.Close();
}

bool FNFC_CpuMsrSensor::ReadTemperature(FNFC_TemperatureReading& OutReading) {
    uint64_t Msr = MsrPackageThermStatus;
    uint64_t Value = 0;
    if (!Driver.Execute("ioctl_read_msr", &Msr, 1, &Value, 1)) {
        return false;
    }
    const uint32_t DegreesBelowTjMax = static_cast<uint32_t>((Value >> 16) & 0x7F);
    OutReading.Celsius = TjMaxCelsius - static_cast<float>(DegreesBelowTjMax);
    OutReading.bThermalThrottling = (Value & 0x1) != 0;
    OutReading.ThrottleCelsius = ThrottleCelsius;
    return true;
}
