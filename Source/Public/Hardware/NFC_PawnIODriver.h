#pragma once

#include <cstdint>

typedef void* HANDLE;

/**
 * One open session with the PawnIO kernel driver, with one signed module loaded.
 *
 * PawnIO is a signed, open-source driver that runs small verified "modules" in the
 * kernel; each module exposes a narrow set of ioctl functions (the ACPI EC module
 * can only touch ports 0x62/0x66, the MSR module can only read thermal/perf MSRs).
 * This replaces the WinRing0 driver older tools used, which Windows blocks as
 * vulnerable. The driver binds one module per handle, so each hardware feature owns
 * its own FNFC_PawnIODriver.
 *
 * This talks to \Device\PawnIO directly with DeviceIoControl, reproducing the two
 * calls PawnIOLib.dll makes, so no extra DLL ships with the app.
 *
 * @note Requires administrator rights and the PawnIO driver to be installed
 *       (pawnio.eu / PawnIO.Setup). The driver service is demand-start; Open()
 *       starts it when needed.
 * @see FNFC_EmbeddedController
 * @see FNFC_CpuMsrSensor
 */
class FNFC_PawnIODriver {
public:
    FNFC_PawnIODriver() = default;
    ~FNFC_PawnIODriver();

    FNFC_PawnIODriver(const FNFC_PawnIODriver&) = delete;
    FNFC_PawnIODriver& operator=(const FNFC_PawnIODriver&) = delete;

    /**
     * Opens the driver (starting its service if it is stopped) and loads a module
     * embedded in this executable's resources.
     * @param ModuleResourceId RCDATA id of the signed module blob (NFC_IDR_PAWNIO_*).
     * @param ModuleName       Human-readable name used in log lines.
     * @return True when the module is loaded and Execute() can be called.
     */
    bool Open(int ModuleResourceId, const char* ModuleName);

    /** Releases the driver handle and with it the loaded module. */
    void Close();

    /** @return True while a module is loaded. */
    bool IsOpen() const { return DriverHandle != nullptr; }

    /**
     * Calls one ioctl function exported by the loaded module.
     * @param FunctionName Exported name, e.g. "ioctl_pio_read" (max 31 characters).
     * @param Inputs       Input cells passed to the function.
     * @param InputCount   Number of input cells.
     * @param OutOutputs   Receives the function's output cells.
     * @param OutputCount  Number of output cells expected.
     * @return True on success; failures are not logged here because the EC layer
     *         retries and logs at a higher level.
     */
    bool Execute(const char* FunctionName, const uint64_t* Inputs, size_t InputCount, uint64_t* OutOutputs, size_t OutputCount);

    /**
     * Reports whether the PawnIO driver service is installed on this machine.
     * @return False when the driver was never installed (the UI then links to pawnio.eu).
     */
    static bool IsDriverInstalled();

private:
    /** Handle to \Device\PawnIO; null while closed. */
    HANDLE DriverHandle = nullptr;
};
