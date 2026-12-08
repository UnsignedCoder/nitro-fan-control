#include "Public/Sensors/NFC_GpuNvmlSensor.h"

#include "Public/Core/NFC_Logging.h"

#include <windows.h>

namespace {
    // Values from nvml.h (NVIDIA Management Library).
    constexpr int NvmlSuccess = 0;
    constexpr int NvmlTemperatureGpu = 0;
    constexpr unsigned long long NvmlThrottleSwThermalSlowdown = 0x20ull;
    constexpr unsigned long long NvmlThrottleHwThermalSlowdown = 0x40ull;
}

bool FNFC_GpuNvmlSensor::Initialize() {
    if (NvmlLibrary) {
        return true;
    }
    NvmlLibrary = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!NvmlLibrary) {
        NFC_LOG(LogSensors, Warning, "nvml.dll not found in System32; NVIDIA GPU temperature via NVML unavailable");
        return false;
    }

    using FNvmlInit = int (*)();
    using FNvmlGetHandleByIndex = int (*)(unsigned int, void**);
    const auto NvmlInit = reinterpret_cast<FNvmlInit>(GetProcAddress(NvmlLibrary, "nvmlInit_v2"));
    const auto NvmlGetHandleByIndex = reinterpret_cast<FNvmlGetHandleByIndex>(GetProcAddress(NvmlLibrary, "nvmlDeviceGetHandleByIndex_v2"));
    NvmlShutdown = reinterpret_cast<int (*)()>(GetProcAddress(NvmlLibrary, "nvmlShutdown"));
    NvmlDeviceGetTemperature = reinterpret_cast<int (*)(void*, int, unsigned int*)>(GetProcAddress(NvmlLibrary, "nvmlDeviceGetTemperature"));
    // Optional: older name of the clocks-event reasons query, still exported by current drivers.
    NvmlDeviceGetThrottleReasons = reinterpret_cast<int (*)(void*, unsigned long long*)>(GetProcAddress(NvmlLibrary, "nvmlDeviceGetCurrentClocksThrottleReasons"));

    if (!NvmlInit || !NvmlGetHandleByIndex || !NvmlShutdown || !NvmlDeviceGetTemperature) {
        NFC_LOG(LogSensors, Error, "nvml.dll is missing required exports");
        FreeLibrary(NvmlLibrary);
        NvmlLibrary = nullptr;
        return false;
    }
    const int InitResult = NvmlInit();
    if (InitResult != NvmlSuccess) {
        NFC_LOG(LogSensors, Warning, "nvmlInit failed (%d)", InitResult);
        FreeLibrary(NvmlLibrary);
        NvmlLibrary = nullptr;
        return false;
    }
    const int HandleResult = NvmlGetHandleByIndex(0, &Device);
    if (HandleResult != NvmlSuccess) {
        NFC_LOG(LogSensors, Warning, "No NVIDIA GPU found by NVML (%d)", HandleResult);
        Shutdown();
        return false;
    }
    NFC_LOG(LogSensors, Log, "NVML ready for GPU temperature");
    return true;
}

void FNFC_GpuNvmlSensor::Shutdown() {
    if (!NvmlLibrary) {
        return;
    }
    if (NvmlShutdown) {
        NvmlShutdown();
    }
    FreeLibrary(NvmlLibrary);
    NvmlLibrary = nullptr;
    Device = nullptr;
}

bool FNFC_GpuNvmlSensor::ReadTemperature(FNFC_TemperatureReading& OutReading) {
    if (!Device) {
        return false;
    }
    unsigned int Temperature = 0;
    if (NvmlDeviceGetTemperature(Device, NvmlTemperatureGpu, &Temperature) != NvmlSuccess) {
        return false;
    }
    OutReading.Celsius = static_cast<float>(Temperature);
    OutReading.bThermalThrottling = false;
    unsigned long long Reasons = 0;
    if (NvmlDeviceGetThrottleReasons && NvmlDeviceGetThrottleReasons(Device, &Reasons) == NvmlSuccess) {
        OutReading.bThermalThrottling = (Reasons & (NvmlThrottleSwThermalSlowdown | NvmlThrottleHwThermalSlowdown)) != 0;
    }
    return true;
}
