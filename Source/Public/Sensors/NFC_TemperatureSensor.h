#pragma once

/** One temperature sample plus whether the chip reports it is thermally throttling. */
struct FNFC_TemperatureReading {
    /**
     * Temperature in degrees Celsius that drives the fan curve and the UI. For the CPU
     * this is the average across physical cores, which moves far less than the hottest core.
     */
    float Celsius = 0.0f;

    /**
     * Hottest point on the chip in °C, or 0 when the source only has one reading.
     * Safety checks (critical temperature) use this so averaging never hides a hot spot.
     */
    float PeakCelsius = 0.0f;

    /** @return The hottest reading available: PeakCelsius when set, else Celsius. */
    float GetPeakCelsius() const { return PeakCelsius > Celsius ? PeakCelsius : Celsius; }

    /** True while the hardware says it is reducing clocks because of heat. */
    bool bThermalThrottling = false;

    /**
     * Temperature at which the chip starts throttling, or 0 when the source can't tell.
     * On Intel this is TjMax minus the firmware's TCC offset, often well below TjMax on laptops.
     */
    float ThrottleCelsius = 0.0f;
};

/**
 * Contract every temperature source implements, so the fan controller can switch
 * between sources (precise MSR/NVML readings vs. the EC's own readings) without
 * knowing which one it is talking to.
 *
 * @see FNFC_CpuMsrSensor
 * @see FNFC_GpuNvmlSensor
 * @see FNFC_EcTemperatureSensor
 */
class INFC_TemperatureSensor {
public:
    virtual ~INFC_TemperatureSensor() = default;

    /**
     * Acquires whatever the sensor needs (driver session, DLL).
     * @return False when the source is unavailable on this machine.
     */
    virtual bool Initialize() = 0;

    /** Releases everything Initialize() acquired. */
    virtual void Shutdown() = 0;

    /**
     * Takes one sample.
     * @param OutReading Receives the sample on success.
     * @return False on a failed read; the controller counts these toward its failsafe.
     */
    virtual bool ReadTemperature(FNFC_TemperatureReading& OutReading) = 0;

    /** @return Short label shown in the UI, e.g. "Intel MSR (package)". */
    virtual const char* GetDisplayName() const = 0;
};
