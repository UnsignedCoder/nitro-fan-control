#include "Public/Hardware/NFC_PawnIODriver.h"

#include "Public/Core/NFC_Logging.h"

#include <windows.h>
#include <winioctl.h>

#include <cstring>

namespace {
    // Values from PawnIO/include/pawnio_um.h (github.com/namazso/PawnIO).
    constexpr DWORD PawnIODeviceType = 41394;
    constexpr DWORD IoctlLoadBinary = CTL_CODE(PawnIODeviceType, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS);
    constexpr DWORD IoctlExecuteFunction = CTL_CODE(PawnIODeviceType, 0x841, METHOD_BUFFERED, FILE_ANY_ACCESS);

    /** PawnIOLib pads the function name to this many bytes in front of the input cells. */
    constexpr size_t FunctionNameLength = 32;

    /** Largest input we ever send; the EC and MSR modules take at most 2 cells. */
    constexpr size_t MaxInputCells = 8;

    constexpr wchar_t DevicePath[] = L"\\\\?\\GLOBALROOT\\Device\\PawnIO";
    constexpr wchar_t ServiceName[] = L"PawnIO";
}

FNFC_PawnIODriver::~FNFC_PawnIODriver() {
    Close();
}

bool FNFC_PawnIODriver::IsDriverInstalled() {
    SC_HANDLE ServiceManager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!ServiceManager) {
        return false;
    }
    SC_HANDLE Service = OpenServiceW(ServiceManager, ServiceName, SERVICE_QUERY_STATUS);
    const bool bInstalled = Service != nullptr;
    if (Service) {
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(ServiceManager);
    return bInstalled;
}

bool FNFC_PawnIODriver::Open(int ModuleResourceId, const char* ModuleName) {
    if (DriverHandle) {
        return true;
    }

    HANDLE Handle = CreateFileW(DevicePath, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, 0, nullptr);
    if (Handle == INVALID_HANDLE_VALUE) {
        // The driver installs as a demand-start service; start it once and retry.
        SC_HANDLE ServiceManager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (!ServiceManager) {
            NFC_LOG(LogPawnIO, Error, "Cannot open the service manager (error %lu). Is the app running as administrator?", GetLastError());
            return false;
        }
        SC_HANDLE Service = OpenServiceW(ServiceManager, ServiceName, SERVICE_START | SERVICE_QUERY_STATUS);
        if (!Service) {
            NFC_LOG(LogPawnIO, Error, "PawnIO driver is not installed (error %lu). Install it from https://pawnio.eu", GetLastError());
            CloseServiceHandle(ServiceManager);
            return false;
        }
        if (!StartServiceW(Service, 0, nullptr) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING) {
            NFC_LOG(LogPawnIO, Error, "Starting the PawnIO driver failed (error %lu)", GetLastError());
        }
        CloseServiceHandle(Service);
        CloseServiceHandle(ServiceManager);

        Handle = CreateFileW(DevicePath, GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, 0, nullptr);
        if (Handle == INVALID_HANDLE_VALUE) {
            // Error 2 with the service running means the driver files exist but its Root\PawnIO
            // device node is gone (typically after uninstalling another tool that bundled it).
            NFC_LOG(LogPawnIO, Error, "Cannot open the PawnIO device (error %lu). Reinstall PawnIO from https://pawnio.eu", GetLastError());
            return false;
        }
    }

    HRSRC Resource = FindResourceW(nullptr, MAKEINTRESOURCEW(ModuleResourceId), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL ResourceData = Resource ? LoadResource(nullptr, Resource) : nullptr;
    const void* ModuleBlob = ResourceData ? LockResource(ResourceData) : nullptr;
    const DWORD ModuleSize = Resource ? SizeofResource(nullptr, Resource) : 0;
    if (!ModuleBlob || ModuleSize == 0) {
        NFC_LOG(LogPawnIO, Error, "Embedded PawnIO module %s (resource %d) is missing from the executable", ModuleName, ModuleResourceId);
        CloseHandle(Handle);
        return false;
    }

    DWORD BytesReturned = 0;
    if (!DeviceIoControl(Handle, IoctlLoadBinary, const_cast<void*>(ModuleBlob), ModuleSize, nullptr, 0, &BytesReturned, nullptr)) {
        // Most common cause: the module is not supported on this CPU (e.g. IntelMSR on AMD).
        NFC_LOG(LogPawnIO, Error, "PawnIO refused module %s (error %lu)", ModuleName, GetLastError());
        CloseHandle(Handle);
        return false;
    }

    DriverHandle = Handle;
    NFC_LOG(LogPawnIO, Log, "Loaded PawnIO module %s", ModuleName);
    return true;
}

void FNFC_PawnIODriver::Close() {
    if (DriverHandle) {
        CloseHandle(DriverHandle);
        DriverHandle = nullptr;
    }
}

bool FNFC_PawnIODriver::Execute(const char* FunctionName, const uint64_t* Inputs, size_t InputCount, uint64_t* OutOutputs, size_t OutputCount) {
    if (!DriverHandle) {
        return false;
    }
    if (InputCount > MaxInputCells || strlen(FunctionName) >= FunctionNameLength) {
        NFC_LOG(LogPawnIO, Error, "Invalid PawnIO call %s with %zu inputs", FunctionName, InputCount);
        return false;
    }

    // Wire format (same as PawnIOLib): 32-byte zero-padded name, then the input cells.
    unsigned char Request[FunctionNameLength + MaxInputCells * sizeof(uint64_t)] = {};
    memcpy(Request, FunctionName, strlen(FunctionName));
    if (InputCount > 0) {
        memcpy(Request + FunctionNameLength, Inputs, InputCount * sizeof(uint64_t));
    }

    DWORD BytesReturned = 0;
    const BOOL bSucceeded = DeviceIoControl(
        DriverHandle, IoctlExecuteFunction,
        Request, static_cast<DWORD>(FunctionNameLength + InputCount * sizeof(uint64_t)),
        OutOutputs, static_cast<DWORD>(OutputCount * sizeof(uint64_t)),
        &BytesReturned, nullptr);
    return bSucceeded && BytesReturned >= OutputCount * sizeof(uint64_t);
}
