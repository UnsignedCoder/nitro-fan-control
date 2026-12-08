#pragma once

#include "Public/Hardware/NFC_PawnIODriver.h"
#include "Public/Sensors/NFC_TemperatureSensor.h"

/**
 * CPU package temperature straight from the Intel thermal MSRs.
 *
 * Reads TjMax from IA32_TEMPERATURE_TARGET (0x1A2) once, then each sample reads
 * IA32_PACKAGE_THERM_STATUS (0x1B1): temperature = TjMax - digital readout. This is
 * the same value the CPU throttles on, which makes it the right input for the
 * curve. Bit 0 of the same register reports active thermal throttling.
 *
 * @note Package-scoped MSRs read the same on every core, so no thread pinning is
 *       needed (unlike per-core IA32_THERM_STATUS).
 * @see FNFC_EcTemperatureSensor for the EC fallback.
 */
class FNFC_CpuMsrSensor : public INFC_TemperatureSensor {
public:
    bool Initialize() override;
    void Shutdown() override;
    bool ReadTemperature(FNFC_TemperatureReading& OutReading) override;
    const char* GetDisplayName() const override { return "Intel MSR (package)"; }

private:
    /** PawnIO session with the IntelMSR module loaded. */
    FNFC_PawnIODriver Driver;

    /** Junction temperature limit in °C (100 on the i7-11800H), read at Initialize. */
    float TjMaxCelsius = 100.0f;

    /**
     * Where thermal throttling (TCC activation) actually starts: TjMax minus the TCC
     * offset the BIOS programs into IA32_TEMPERATURE_TARGET bits 29:24.
     */
    float ThrottleCelsius = 100.0f;
};
