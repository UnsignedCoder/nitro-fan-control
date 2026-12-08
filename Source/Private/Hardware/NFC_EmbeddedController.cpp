#include "Public/Hardware/NFC_EmbeddedController.h"

#include "Public/Core/NFC_Logging.h"
#include "NFC_ResourceIds.h"

#include <windows.h>

namespace {
    // Standard ACPI EC interface (ACPI spec 12.2).
    constexpr uint64_t EcDataPort = 0x62;
    constexpr uint64_t EcCommandPort = 0x66;
    constexpr uint64_t EcCommandRead = 0x80;
    constexpr uint64_t EcCommandWrite = 0x81;
    constexpr uint8_t EcStatusOutputBufferFull = 0x01;
    constexpr uint8_t EcStatusInputBufferFull = 0x02;

    /** Status polls before a handshake step is treated as timed out (each poll is one ioctl, ~10-30 Âµs). */
    constexpr int MaxStatusPolls = 2000;

    /** Whole-transaction retries; collisions with firmware EC traffic are occasional, not persistent. */
    constexpr int MaxTransactionAttempts = 3;

    /** How long to wait for another tool holding Access_EC before giving up on this tick. */
    constexpr DWORD AccessEcTimeoutMs = 250;
}

FNFC_EmbeddedController::~FNFC_EmbeddedController() {
    Shutdown();
}

bool FNFC_EmbeddedController::Initialize() {
    if (Driver.IsOpen()) {
        return true;
    }
    if (!Driver.Open(NFC_IDR_PAWNIO_LPCACPIEC, "LpcACPIEC")) {
        NFC_LOG(LogEmbeddedController, Error, "Embedded controller access unavailable; fan control is disabled");
        return false;
    }
    AccessEcMutex = CreateMutexW(nullptr, FALSE, L"Global\\Access_EC");
    if (!AccessEcMutex) {
        // Still usable, we just can't coordinate with other EC tools.
        NFC_LOG(LogEmbeddedController, Warning, "Could not open Global\\Access_EC (error %lu); EC access is not coordinated with other tools", GetLastError());
    }
    return true;
}

void FNFC_EmbeddedController::Shutdown() {
    Driver.Close();
    if (AccessEcMutex) {
        CloseHandle(AccessEcMutex);
        AccessEcMutex = nullptr;
    }
}

bool FNFC_EmbeddedController::ReadRegister(uint8_t Register, uint8_t& OutValue) {
    if (!Driver.IsOpen()) {
        return false;
    }
    // Timed so the crash handler can never hang on a lock held by the crashing thread.
    std::unique_lock LocalLock(LocalMutex, std::chrono::milliseconds(500));
    if (!LocalLock.owns_lock()) {
        return false;
    }

    if (AccessEcMutex) {
        const DWORD WaitResult = WaitForSingleObject(AccessEcMutex, AccessEcTimeoutMs);
        if (WaitResult != WAIT_OBJECT_0 && WaitResult != WAIT_ABANDONED) {
            NFC_LOG(LogEmbeddedController, Warning, "Access_EC busy; skipped read of 0x%02X", Register);
            return false;
        }
    }

    // Polls the status port until (Status & Mask) == Expected, or times out.
    auto WaitForStatus = [this](uint8_t Mask, uint8_t Expected) {
        for (int Poll = 0; Poll < MaxStatusPolls; ++Poll) {
            uint64_t Port = EcCommandPort;
            uint64_t Status = 0;
            if (!Driver.Execute("ioctl_pio_read", &Port, 1, &Status, 1)) {
                return false;
            }
            if ((static_cast<uint8_t>(Status) & Mask) == Expected) {
                return true;
            }
            YieldProcessor();
        }
        return false;
    };

    bool bSucceeded = false;
    for (int Attempt = 0; Attempt < MaxTransactionAttempts && !bSucceeded; ++Attempt) {
        const uint64_t ReadCommand[2] = {EcCommandPort, EcCommandRead};
        const uint64_t AddressWrite[2] = {EcDataPort, Register};
        uint64_t DataPort = EcDataPort;
        uint64_t Value = 0;
        bSucceeded = WaitForStatus(EcStatusInputBufferFull, 0)
                  && Driver.Execute("ioctl_pio_write", ReadCommand, 2, nullptr, 0)
                  && WaitForStatus(EcStatusInputBufferFull, 0)
                  && Driver.Execute("ioctl_pio_write", AddressWrite, 2, nullptr, 0)
                  && WaitForStatus(EcStatusOutputBufferFull, EcStatusOutputBufferFull)
                  && Driver.Execute("ioctl_pio_read", &DataPort, 1, &Value, 1);
        if (bSucceeded) {
            OutValue = static_cast<uint8_t>(Value);
        }
    }

    if (AccessEcMutex) {
        ReleaseMutex(AccessEcMutex);
    }
    if (!bSucceeded) {
        NFC_LOG(LogEmbeddedController, Warning, "EC read of register 0x%02X timed out", Register);
    }
    return bSucceeded;
}

bool FNFC_EmbeddedController::WriteRegister(uint8_t Register, uint8_t Value) {
    if (!Driver.IsOpen()) {
        return false;
    }
    // Timed so the crash handler can never hang on a lock held by the crashing thread.
    std::unique_lock LocalLock(LocalMutex, std::chrono::milliseconds(500));
    if (!LocalLock.owns_lock()) {
        return false;
    }

    if (AccessEcMutex) {
        const DWORD WaitResult = WaitForSingleObject(AccessEcMutex, AccessEcTimeoutMs);
        if (WaitResult != WAIT_OBJECT_0 && WaitResult != WAIT_ABANDONED) {
            NFC_LOG(LogEmbeddedController, Warning, "Access_EC busy; skipped write of 0x%02X", Register);
            return false;
        }
    }

    auto WaitForInputBufferEmpty = [this]() {
        for (int Poll = 0; Poll < MaxStatusPolls; ++Poll) {
            uint64_t Port = EcCommandPort;
            uint64_t Status = 0;
            if (!Driver.Execute("ioctl_pio_read", &Port, 1, &Status, 1)) {
                return false;
            }
            if ((static_cast<uint8_t>(Status) & EcStatusInputBufferFull) == 0) {
                return true;
            }
            YieldProcessor();
        }
        return false;
    };

    bool bSucceeded = false;
    for (int Attempt = 0; Attempt < MaxTransactionAttempts && !bSucceeded; ++Attempt) {
        const uint64_t WriteCommand[2] = {EcCommandPort, EcCommandWrite};
        const uint64_t AddressWrite[2] = {EcDataPort, Register};
        const uint64_t ValueWrite[2] = {EcDataPort, Value};
        bSucceeded = WaitForInputBufferEmpty()
                  && Driver.Execute("ioctl_pio_write", WriteCommand, 2, nullptr, 0)
                  && WaitForInputBufferEmpty()
                  && Driver.Execute("ioctl_pio_write", AddressWrite, 2, nullptr, 0)
                  && WaitForInputBufferEmpty()
                  && Driver.Execute("ioctl_pio_write", ValueWrite, 2, nullptr, 0)
                  && WaitForInputBufferEmpty();
    }

    if (AccessEcMutex) {
        ReleaseMutex(AccessEcMutex);
    }
    if (!bSucceeded) {
        NFC_LOG(LogEmbeddedController, Error, "EC write of 0x%02X to register 0x%02X failed", Value, Register);
    }
    return bSucceeded;
}

bool FNFC_EmbeddedController::ReadWord(uint8_t LowRegister, uint8_t HighRegister, uint16_t& OutValue) {
    uint8_t Low = 0;
    uint8_t High = 0;
    if (!ReadRegister(LowRegister, Low) || !ReadRegister(HighRegister, High)) {
        return false;
    }
    OutValue = static_cast<uint16_t>((High << 8) | Low);
    return true;
}
