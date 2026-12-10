#include "Public/Config/NFC_Settings.h"
#include "Public/Core/NFC_Logging.h"
#include "Public/Diagnostics/NFC_HardwareProbe.h"
#include "Public/UI/NFC_Application.h"

#include <windows.h>
#include <shellapi.h>

#include <string>

namespace {
    /** The running application, reachable from the crash handler. */
    FNFC_Application* RunningApplication = nullptr;

    /**
     * Last-chance handler: if the process is about to die, give the fans back to the
     * EC first so they don't stay frozen at a low manual duty.
     */
    LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS*) {
        if (RunningApplication) {
            RunningApplication->EmergencyRestore();
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE, PWSTR, int) {
    // We run elevated: only ever load DLLs from System32, never from the app or current directory.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    int ArgumentCount = 0;
    LPWSTR* Arguments = CommandLineToArgvW(GetCommandLineW(), &ArgumentCount);
    std::wstring ProbeOutputPath;
    bool bStartMinimized = false;
    for (int Index = 1; Arguments && Index < ArgumentCount; ++Index) {
        if (lstrcmpiW(Arguments[Index], L"--probe") == 0 && Index + 1 < ArgumentCount) {
            ProbeOutputPath = Arguments[++Index];
        } else if (lstrcmpiW(Arguments[Index], L"--minimized") == 0) {
            bStartMinimized = true;
        } else if (lstrcmpiW(Arguments[Index], L"--quit") == 0 || lstrcmpiW(Arguments[Index], L"--show") == 0 || lstrcmpiW(Arguments[Index], L"--hide") == 0) {
            // Remote-control switches for the running instance; this process exits right away.
            const UINT Message = lstrcmpiW(Arguments[Index], L"--quit") == 0 ? FNFC_Application::QuitMessage
                               : lstrcmpiW(Arguments[Index], L"--show") == 0 ? FNFC_Application::ShowWindowMessage
                                                                             : FNFC_Application::HideWindowMessage;
            if (HWND Existing = FindWindowW(FNFC_Application::WindowClassName, nullptr)) {
                PostMessageW(Existing, Message, 0, 0);
            }
            LocalFree(Arguments);
            return 0;
        }
    }
    LocalFree(Arguments);

    if (!ProbeOutputPath.empty()) {
        FNFC_Logger::Initialize(FNFC_Settings::GetSettingsDirectory() + L"\\probe.log");
        const int ExitCode = FNFC_HardwareProbe::Run(ProbeOutputPath);
        FNFC_Logger::Shutdown();
        return ExitCode;
    }

    // One instance only: two controllers would fight over the EC.
    HANDLE InstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\NitroFanControl.Instance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND Existing = FindWindowW(FNFC_Application::WindowClassName, nullptr)) {
            PostMessageW(Existing, FNFC_Application::ShowWindowMessage, 0, 0);
        }
        CloseHandle(InstanceMutex);
        return 0;
    }

    FNFC_Application Application;
    RunningApplication = &Application;
    SetUnhandledExceptionFilter(OnUnhandledException);

    int ExitCode = 1;
    if (Application.Initialize(Instance, bStartMinimized)) {
        ExitCode = Application.Run();
    }
    Application.Shutdown();
    RunningApplication = nullptr;
    CloseHandle(InstanceMutex);
    return ExitCode;
}
