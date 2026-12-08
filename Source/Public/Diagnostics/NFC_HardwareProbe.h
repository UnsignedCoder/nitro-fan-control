#pragma once

#include <string>

/**
 * Read-only hardware report, run with `NitroFanControl.exe --probe <file>`.
 *
 * Dumps all 256 EC registers, decodes the ones the fan controller depends on, and
 * reads every temperature source side by side. It never writes to the EC, so it
 * is the safe first thing to run on a new machine or after a BIOS update to check
 * the register map still matches.
 *
 * @see NFC_NitroEcLayout
 */
class FNFC_HardwareProbe {
public:
    /**
     * Collects the report and writes it as UTF-8 text.
     * @param OutputPath File to write.
     * @return Process exit code: 0 when the EC was readable, 1 otherwise.
     */
    static int Run(const std::wstring& OutputPath);
};
