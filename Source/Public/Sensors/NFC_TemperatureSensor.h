#pragma once

/** One temperature sample plus whether the chip reports it is thermally throttling. */
struct FNFC_TemperatureReading {
    /** Temperature in degrees Celsius. */
    float Celsius = 0.0f;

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
