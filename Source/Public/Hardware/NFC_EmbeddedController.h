#pragma once

#include "Public/Hardware/NFC_PawnIODriver.h"

#include <cstdint>
#include <mutex>

/**
 * Reads and writes embedded-controller registers over the standard ACPI EC
 * interface (status/command port 0x66, data port 0x62).
 *
 * PawnIO's LpcACPIEC module only exposes raw byte I/O on those two ports, so the
 * ACPI handshake (wait for input-buffer-empty, send 0x80/0x81, send the address,
 * wait for output-buffer-full) lives here, the same way NBFC's ec-probe does it.
 * Every transaction holds the system-wide "Global\Access_EC" mutex, the convention
 * shared with LibreHardwareMonitor, FanControl and others so two tools never
 * interleave half-finished EC transactions.
 *
 * Thread-safe; both the control thread and the probe use it.
 *
 * @warning Windows' own ACPI driver does not take Access_EC, so a transaction can
 *          still collide with firmware traffic. Reads therefore retry, and the fan
 *          controller re-verifies every register it depends on each tick.
 * @see NFC_NitroEcLayout
 * @see FNFC_FanController
 */
class FNFC_EmbeddedController {
public:
    FNFC_EmbeddedController() = default;
    ~FNFC_EmbeddedController();

    /**
     * Loads the PawnIO EC module and opens the shared Access_EC mutex.
     * @return True when register access is available.
     */
    bool Initialize();

    /** Releases the driver session and the mutex handle. */
    void Shutdown();

    /** @return True when Initialize() succeeded. */
    bool IsAvailable() const { return Driver.IsOpen(); }

    /**
     * Reads one EC register, retrying a few times on handshake timeouts.
     * @param Register  EC address (0x00-0xFF).
     * @param OutValue  Receives the register's value on success.
     * @return True on success.
     */
    bool ReadRegister(uint8_t Register, uint8_t& OutValue);

    /**
     * Writes one EC register, retrying a few times on handshake timeouts.
     * @param Register EC address (0x00-0xFF).
     * @param Value    Byte to store.
     * @return True on success.
     */
    bool WriteRegister(uint8_t Register, uint8_t Value);

    /**
     * Reads a little-endian 16-bit value split across two registers (fan RPM).
     * @param LowRegister  Address of the low byte.
     * @param HighRegister Address of the high byte.
     * @param OutValue     Receives the combined value.
     * @return True when both bytes were read.
     */
    bool ReadWord(uint8_t LowRegister, uint8_t HighRegister, uint16_t& OutValue);

private:
    /** PawnIO session with the LpcACPIEC module loaded. */
    FNFC_PawnIODriver Driver;

    /** Handle to the cross-process "Global\Access_EC" mutex. */
    HANDLE AccessEcMutex = nullptr;

    /** Serializes our own threads before taking the cross-process mutex. */
    std::timed_mutex LocalMutex;
};
