#pragma once

#include "Public/Sensors/NFC_TemperatureSensor.h"

struct HINSTANCE__;

/**
 * NVIDIA GPU core temperature through NVML (nvml.dll, shipped with the driver).
 *
 * NVML is loaded at runtime from System32 only, so no NVIDIA SDK is needed to build
 * and a planted nvml.dll elsewhere is never picked up. The clock-throttle reasons
 * bitmask is used to flag thermal slowdown.
 *
 * @warning On Optimus laptops NVML queries can keep the dGPU from entering its
 *          low-power state, costing battery life. FNFC_EcTemperatureSensor reads the
 *          EC's copy of the GPU temperature without touching the GPU; the user picks
 *          the source in Settings.
 * @see FNFC_EcTemperatureSensor
 */
class FNFC_GpuNvmlSensor : public INFC_TemperatureSensor {
public:
    bool Initialize() override;
    void Shutdown() override;
    bool ReadTemperature(FNFC_TemperatureReading& OutReading) override;
    const char* GetDisplayName() const override { return "NVIDIA NVML"; }

private:
    /** nvml.dll module handle; null while not loaded. */
    HINSTANCE__* NvmlLibrary = nullptr;

    /** NVML device handle of GPU 0 (opaque nvmlDevice_t). */
    void* Device = nullptr;

    // --- NVML entry points, resolved with GetProcAddress ---

    int (*NvmlShutdown)() = nullptr;
    int (*NvmlDeviceGetTemperature)(void* Device, int SensorType, unsigned int* OutTemperature) = nullptr;
    int (*NvmlDeviceGetThrottleReasons)(void* Device, unsigned long long* OutReasons) = nullptr;
};
