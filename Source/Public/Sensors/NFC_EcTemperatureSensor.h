#pragma once

#include "Public/Sensors/NFC_TemperatureSensor.h"

#include <cstdint>

class FNFC_EmbeddedController;

/**
 * Temperature the embedded controller itself tracks, read from one EC register.
 *
 * These are the values Acer's firmware drives its own fan curve from. They are a
 * coarser but always-available fallback, and for the GPU they avoid waking the dGPU
 * the way NVML can.
 *
 * @note Does not report throttling; the EC exposes no such flag at a known address.
 * @see NFC_NitroEcLayout::CpuTemperatureRegister
 * @see NFC_NitroEcLayout::GpuTemperatureRegister
 */
class FNFC_EcTemperatureSensor : public INFC_TemperatureSensor {
public:
    /**
     * @param InEmbeddedController Shared EC accessor; must outlive this sensor.
     * @param InRegister           EC register holding the temperature in °C.
     * @param InDisplayName        Label shown in the UI.
     */
    FNFC_EcTemperatureSensor(FNFC_EmbeddedController& InEmbeddedController, uint8_t InRegister, const char* InDisplayName);

    bool Initialize() override;
    void Shutdown() override {}
    bool ReadTemperature(FNFC_TemperatureReading& OutReading) override;
    const char* GetDisplayName() const override { return DisplayName; }

private:
    /** Shared EC accessor owned by the fan controller. */
    FNFC_EmbeddedController& EmbeddedController;

    /** EC address of the temperature byte. */
    uint8_t Register;

    /** UI label. */
    const char* DisplayName;
};
