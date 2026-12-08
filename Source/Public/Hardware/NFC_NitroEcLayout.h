#pragma once

#include <cstdint>

/**
 * Embedded-controller register map of the Acer Nitro AN515-57.
 *
 * Collected by AN515-57 owners in nbfc-linux issue #65 and confirmed working on the
 * user's own unit with ec-probe. All fan writes are ignored by the EC until the
 * "NitroSense mode" bit (0x10) is set in UnlockRegister; that missing step is why
 * the user's NBFC config never took effect.
 *
 * @note Battery-health mode lives in bit 0x40 of UnlockRegister. Unlocking ORs in
 *       UnlockBit and keeps the other bits, so battery-health stays as the user set it.
 * @warning These addresses are specific to this model/BIOS family. Writing them on
 *          other laptops can do something completely different.
 * @see https://github.com/nbfc-linux/nbfc-linux/issues/65
 * @see FNFC_FanController
 */
namespace NFC_NitroEcLayout {
    // --- Unlock ---

    /** Mode register; fan writes only work while UnlockBit is set. */
    constexpr uint8_t UnlockRegister = 0x03;

    /** "NitroSense mode" bit inside UnlockRegister (boot 0x01 -> 0x11, 0x41 -> 0x51). */
    constexpr uint8_t UnlockBit = 0x10;

    /** CoolBoost toggle (0 = off, 1 = on). Only affects the EC's automatic curve. */
    constexpr uint8_t CoolBoostRegister = 0x10;

    // --- Fan modes ---

    /** GPU fan mode: GpuFanModeAuto / GpuFanModeMax / GpuFanModeManual. */
    constexpr uint8_t GpuFanModeRegister = 0x21;
    constexpr uint8_t GpuFanModeAuto = 0x10;
    constexpr uint8_t GpuFanModeMax = 0x20;
    constexpr uint8_t GpuFanModeManual = 0x30;

    /** CPU fan mode: CpuFanModeAuto / CpuFanModeMax / CpuFanModeManual. */
    constexpr uint8_t CpuFanModeRegister = 0x22;
    constexpr uint8_t CpuFanModeAuto = 0x04;
    constexpr uint8_t CpuFanModeMax = 0x08;
    constexpr uint8_t CpuFanModeManual = 0x0C;

    // --- Fan speed (manual mode, 0-100 percent) ---

    constexpr uint8_t CpuFanSpeedRegister = 0x37;
    constexpr uint8_t GpuFanSpeedRegister = 0x3A;

    // --- Fan tachometers (16-bit little-endian RPM) ---

    constexpr uint8_t CpuFanRpmLowRegister = 0x13;
    constexpr uint8_t CpuFanRpmHighRegister = 0x14;
    constexpr uint8_t GpuFanRpmLowRegister = 0x15;
    constexpr uint8_t GpuFanRpmHighRegister = 0x16;

    // --- Temperatures (degrees Celsius, one byte) ---

    /** EC's own CPU temperature reading. Used as a fallback when MSR access fails. */
    constexpr uint8_t CpuTemperatureRegister = 0xA7;

    /** EC's own GPU temperature reading. Lets us read the GPU without waking it. */
    constexpr uint8_t GpuTemperatureRegister = 0x32;
}
