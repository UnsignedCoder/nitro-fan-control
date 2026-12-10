#pragma once

#include "Public/Hardware/NFC_PawnIODriver.h"
#include "Public/Sensors/NFC_TemperatureSensor.h"

#include <cstdint>
#include <vector>

/**
 * CPU temperature straight from the Intel thermal MSRs.
 *
 * Reads TjMax from IA32_TEMPERATURE_TARGET (0x1A2) once. Each sample then reads
 * IA32_THERM_STATUS (0x19C) on every physical core and averages them for the curve,
 * because the package reading follows the single hottest core and jumps by 10 °C or
 * more on short bursts, which makes the fans surge up and down. The package reading
 * (IA32_PACKAGE_THERM_STATUS, 0x1B1) is still taken as the peak for safety checks,
 * and its bit 0 reports active thermal throttling.
 *
 * @note IA32_THERM_STATUS is core-scoped: the reading comes from whichever core runs
 *       the RDMSR, so the calling thread is pinned to each core in turn and restored after.
 * @see FNFC_EcTemperatureSensor for the EC fallback.
 */
class FNFC_CpuMsrSensor : public INFC_TemperatureSensor {
public:
    bool Initialize() override;
    void Shutdown() override;
    bool ReadTemperature(FNFC_TemperatureReading& OutReading) override;
    const char* GetDisplayName() const override { return CoreAffinities.empty() ? "Intel MSR (package)" : "Intel MSR (core average)"; }

private:
    /** One processor group and single-CPU mask that pins a thread to one physical core. */
    struct FNFC_CoreAffinity {
        uint16_t Group = 0;
        uint64_t Mask = 0;
    };

    /** Finds the first logical processor of every physical core (hyperthreads share a sensor). */
    void EnumeratePhysicalCores();

    /**
     * Averages IA32_THERM_STATUS across all physical cores.
     * @param OutAverageCelsius Receives the average on success.
     * @return False when no core gave a valid reading.
     */
    bool ReadCoreAverage(float& OutAverageCelsius);

    /** PawnIO session with the IntelMSR module loaded. */
    FNFC_PawnIODriver Driver;

    /** One entry per physical core; empty when enumeration failed (package-only mode). */
    std::vector<FNFC_CoreAffinity> CoreAffinities;

    /** Junction temperature limit in °C (100 on the i7-11800H), read at Initialize. */
    float TjMaxCelsius = 100.0f;

    /**
     * Where thermal throttling (TCC activation) actually starts: TjMax minus the TCC
     * offset the BIOS programs into IA32_TEMPERATURE_TARGET bits 29:24.
     */
    float ThrottleCelsius = 100.0f;

    /** Set once a per-core failure has been logged, so a broken read doesn't flood the log. */
    bool bLoggedCoreReadFailure = false;
};
