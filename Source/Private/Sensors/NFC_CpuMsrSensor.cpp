#include "Public/Sensors/NFC_CpuMsrSensor.h"

#include "Public/Core/NFC_Logging.h"
#include "NFC_ResourceIds.h"

#include <windows.h>

#include <string>

namespace {
    constexpr uint64_t MsrThermStatus = 0x19C;
    constexpr uint64_t MsrTemperatureTarget = 0x1A2;
    constexpr uint64_t MsrPackageThermStatus = 0x1B1;

    /** IA32_THERM_STATUS bit 31: the digital readout in bits 22:16 is valid. */
    constexpr uint64_t ThermStatusReadingValid = 1ull << 31;
}

bool FNFC_CpuMsrSensor::Initialize() {
    if (!Driver.Open(NFC_IDR_PAWNIO_INTELMSR, "IntelMSR")) {
        return false;
    }
    uint64_t Msr = MsrTemperatureTarget;
    uint64_t Value = 0;
    if (Driver.Execute("ioctl_read_msr", &Msr, 1, &Value, 1)) {
        const uint32_t TjMax = static_cast<uint32_t>((Value >> 16) & 0xFF);
        // Guard against firmware reporting nonsense; every Intel mobile part is in this range.
        if (TjMax >= 70 && TjMax <= 115) {
            TjMaxCelsius = static_cast<float>(TjMax);
        }
        const uint32_t TccOffset = static_cast<uint32_t>((Value >> 24) & 0x3F);
        ThrottleCelsius = TjMaxCelsius - static_cast<float>(TccOffset);
        NFC_LOG(LogSensors, Log, "CPU TjMax is %.0f C, TCC offset %u C: throttling starts at %.0f C (IA32_TEMPERATURE_TARGET = 0x%08llX)",
                TjMaxCelsius, TccOffset, ThrottleCelsius, static_cast<unsigned long long>(Value));
    } else {
        NFC_LOG(LogSensors, Warning, "Reading IA32_TEMPERATURE_TARGET failed; assuming TjMax = 100 C");
    }

    EnumeratePhysicalCores();
    float AverageCelsius = 0.0f;
    if (!CoreAffinities.empty() && ReadCoreAverage(AverageCelsius)) {
        NFC_LOG(LogSensors, Log, "CPU curve input: average of %zu physical cores (now %.1f C)", CoreAffinities.size(), AverageCelsius);
    } else {
        NFC_LOG(LogSensors, Warning, "Per-core CPU temperatures unavailable; the curve follows the package temperature");
        CoreAffinities.clear();
    }
    return true;
}

void FNFC_CpuMsrSensor::Shutdown() {
    Driver.Close();
}

void FNFC_CpuMsrSensor::EnumeratePhysicalCores() {
    CoreAffinities.clear();
    DWORD BufferSize = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &BufferSize);
    if (BufferSize == 0) {
        return;
    }
    std::vector<uint8_t> Buffer(BufferSize);
    auto* const First = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(Buffer.data());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, First, &BufferSize)) {
        NFC_LOG(LogSensors, Warning, "GetLogicalProcessorInformationEx failed (error %lu)", GetLastError());
        return;
    }
    for (DWORD Offset = 0; Offset < BufferSize;) {
        const auto* const Info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(Buffer.data() + Offset);
        if (Info->Relationship == RelationProcessorCore && Info->Processor.GroupCount > 0) {
            const GROUP_AFFINITY& Group = Info->Processor.GroupMask[0];
            const uint64_t Mask = static_cast<uint64_t>(Group.Mask);
            if (Mask != 0) {
                // Lowest set bit: the core's first logical processor.
                CoreAffinities.push_back({Group.Group, Mask & (~Mask + 1)});
            }
        }
        Offset += Info->Size;
    }
}

bool FNFC_CpuMsrSensor::ReadCoreAverage(float& OutAverageCelsius) {
    GROUP_AFFINITY Previous = {};
    bool bHavePrevious = false;
    float Sum = 0.0f;
    int ValidCount = 0;
    std::string FailedCores;

    for (size_t CoreIndex = 0; CoreIndex < CoreAffinities.size(); ++CoreIndex) {
        GROUP_AFFINITY Pin = {};
        Pin.Group = CoreAffinities[CoreIndex].Group;
        Pin.Mask = static_cast<KAFFINITY>(CoreAffinities[CoreIndex].Mask);
        GROUP_AFFINITY Old = {};
        if (!SetThreadGroupAffinity(GetCurrentThread(), &Pin, &Old)) {
            FailedCores += " " + std::to_string(CoreIndex);
            continue;
        }
        if (!bHavePrevious) {
            Previous = Old;
            bHavePrevious = true;
        }
        uint64_t Msr = MsrThermStatus;
        uint64_t Value = 0;
        if (Driver.Execute("ioctl_read_msr", &Msr, 1, &Value, 1) && (Value & ThermStatusReadingValid) != 0) {
            Sum += TjMaxCelsius - static_cast<float>((Value >> 16) & 0x7F);
            ++ValidCount;
        } else {
            FailedCores += " " + std::to_string(CoreIndex);
        }
    }
    if (bHavePrevious) {
        SetThreadGroupAffinity(GetCurrentThread(), &Previous, nullptr);
    }

    if (!FailedCores.empty() && !bLoggedCoreReadFailure) {
        NFC_LOG(LogSensors, Warning, "Per-core temperature read failed on core(s)%s; averaging the rest", FailedCores.c_str());
        bLoggedCoreReadFailure = true;
    }
    if (ValidCount == 0) {
        return false;
    }
    OutAverageCelsius = Sum / static_cast<float>(ValidCount);
    return true;
}

bool FNFC_CpuMsrSensor::ReadTemperature(FNFC_TemperatureReading& OutReading) {
    uint64_t Msr = MsrPackageThermStatus;
    uint64_t Value = 0;
    if (!Driver.Execute("ioctl_read_msr", &Msr, 1, &Value, 1)) {
        return false;
    }
    const float PackageCelsius = TjMaxCelsius - static_cast<float>((Value >> 16) & 0x7F);
    float AverageCelsius = PackageCelsius;
    if (!CoreAffinities.empty()) {
        ReadCoreAverage(AverageCelsius);
    }
    OutReading.Celsius = AverageCelsius;
    OutReading.PeakCelsius = PackageCelsius;
    OutReading.bThermalThrottling = (Value & 0x1) != 0;
    OutReading.ThrottleCelsius = ThrottleCelsius;
    return true;
}
