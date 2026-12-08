#pragma once

// Resource IDs shared between NFC_Resources.rc and the C++ code.
// The PawnIO modules are signed by their author and embedded unchanged as RCDATA;
// the PawnIO driver refuses to load any module whose signature does not verify.

/** PawnIO LpcACPIEC module: raw port I/O restricted to the ACPI EC ports 0x62/0x66. */
#define NFC_IDR_PAWNIO_LPCACPIEC 101

/** PawnIO IntelMSR module: read access to Intel model-specific registers (temperatures). */
#define NFC_IDR_PAWNIO_INTELMSR 102
