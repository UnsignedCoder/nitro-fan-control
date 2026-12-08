#include "Public/Sensors/NFC_EcTemperatureSensor.h"

#include "Public/Hardware/NFC_EmbeddedController.h"

FNFC_EcTemperatureSensor::FNFC_EcTemperatureSensor(FNFC_EmbeddedController& InEmbeddedController, uint8_t InRegister, const char* InDisplayName)
    : EmbeddedController(InEmbeddedController), Register(InRegister), DisplayName(InDisplayName) {
}

bool FNFC_EcTemperatureSensor::Initialize() {
    return EmbeddedController.IsAvailable();
}

bool FNFC_EcTemperatureSensor::ReadTemperature(FNFC_TemperatureReading& OutReading) {
    uint8_t Value = 0;
    if (!EmbeddedController.ReadRegister(Register, Value)) {
        return false;
    }
    // 0 and 0xFF are what an EC returns for an unpopulated/idle sensor; treat as a failed read.
    if (Value == 0 || Value >= 0x80) {
        return false;
    }
    OutReading.Celsius = static_cast<float>(Value);
    OutReading.bThermalThrottling = false;
    return true;
}
