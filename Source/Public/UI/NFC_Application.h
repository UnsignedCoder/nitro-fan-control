#pragma once

#include "Public/Config/NFC_Settings.h"
#include "Public/FanControl/NFC_FanController.h"
#include "Public/Input/NFC_NitroSenseKey.h"
#include "Public/UI/NFC_Dashboard.h"
#include "Public/UI/NFC_SplashScreen.h"

#include <windows.h>

#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3D11RenderTargetView;

/**
 * Owns the process: the Win32 window and tray icon, the Direct3D 11 swap chain
 * Dear ImGui renders into, the fan controller, and system integration (logon task,
 * sleep/resume, shutdown, NitroSense service).
 *
 * The window can be hidden to the tray while the controller keeps running; while
 * hidden nothing is rendered and the UI thread blocks on messages, so the app
 * costs almost nothing in the background.
 *
 * @note Rendering uses the default adapter (the Intel iGPU on Optimus laptops) and
 *       deliberately does not export NvOptimusEnablement, so the UI never wakes the
 *       NVIDIA GPU.
 * @see FNFC_Dashboard
 * @see FNFC_FanController
 */
class FNFC_Application {
public:
    /**
     * Creates the window, graphics and controller.
     * @param Instance        Process instance handle.
     * @param bStartMinimized Start hidden in the tray (logon task passes --minimized).
     * @return False if initialization failed; the process should exit.
     */
    bool Initialize(HINSTANCE Instance, bool bStartMinimized);

    /**
     * Runs the message/render loop until the user exits.
     * @return Process exit code.
     */
    int Run();

    /** Stops the controller (restoring EC auto mode) and releases everything. */
    void Shutdown();

    /** Crash-handler entry point: hands the fans back to the EC as fast as possible. */
    void EmergencyRestore();

    /** Window class name, also used by a second instance to find and show this one. */
    static constexpr const wchar_t* WindowClassName = L"NitroFanControl.Window";

    /** Posted by a second instance to bring this one to the front. */
    static constexpr UINT ShowWindowMessage = WM_APP + 10;

    /**
     * Posted by `NitroFanControl.exe --quit` (or scripts) to exit cleanly.
     * @note Accepted from non-elevated processes on purpose: the only effect is handing
     *       the fans back to Acer's automatic control, which is always safe.
     */
    static constexpr UINT QuitMessage = WM_APP + 11;

    /**
     * Posted by `NitroFanControl.exe --hide` to send the window to the tray.
     * @note Accepted from non-elevated processes; hiding the window never changes fan control.
     */
    static constexpr UINT HideWindowMessage = WM_APP + 12;

private:
    /** Static trampoline into HandleMessage. */
    static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);

    /** Window message handling (tray, power, DPI, close-to-tray, controller events). */
    LRESULT HandleMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);

    /** Builds one ImGui frame and presents it. */
    void RenderFrame();

    // --- Graphics ---

    bool CreateDeviceD3D();
    void CleanupDeviceD3D();
    void CreateRenderTarget();
    void CleanupRenderTarget();

    // --- Tray ---

    /** Adds or refreshes the tray icon and its tooltip (temperatures). */
    void UpdateTrayIcon(bool bAdd);

    /** Shows the tray context menu at the cursor. */
    void ShowTrayMenu();

    /**
     * Restores and focuses the main window, playing the splash screen when the window
     * wasn't already the one in front (and the intro is enabled).
     * @note Windows normally refuses to let a background app take focus; when the request
     *       comes from the NitroSense key or a second instance, the window briefly joins the
     *       input of the app in front so the switch is allowed.
     */
    void ShowMainWindow();

    /** Hides the window to the tray (first time also explains it with a balloon). */
    void HideToTray();

    /**
     * Draws the app icon (red fan on a graphite disc) at a given pixel size.
     * @param Size Icon edge length in pixels.
     */
    static HICON CreateAppIcon(int Size);

    // --- System integration ---

    /**
     * Creates or deletes the elevated logon task.
     * @param bEnable True to create, false to delete.
     */
    void SetAutostart(bool bEnable);

    /** @return True when the logon task exists. */
    static bool IsAutostartEnabled();

    /** Refreshes bNitroSenseRunning from the service manager (called on a timer). */
    void RefreshNitroSenseState();

    /** Stops Acer's PSSvc service on the user's request. */
    void StopNitroSenseService();

    /**
     * Runs a console program without a window and waits for it.
     * @param CommandLine Full command line (absolute program path first).
     * @return The program's exit code, or -1 if it couldn't start.
     */
    static int RunHidden(const std::wstring& CommandLine);

    // --- State ---

    HINSTANCE Instance = nullptr;
    HWND Window = nullptr;
    HICON LargeIcon = nullptr;
    HICON SmallIcon = nullptr;
    bool bRunning = true;
    bool bWindowVisible = true;
    bool bTrayBalloonShown = false;
    float DpiScale = 1.0f;

    ID3D11Device* Device = nullptr;
    ID3D11DeviceContext* DeviceContext = nullptr;
    IDXGISwapChain* SwapChain = nullptr;
    ID3D11RenderTargetView* RenderTargetView = nullptr;
    UINT PendingResizeWidth = 0;
    UINT PendingResizeHeight = 0;
    bool bSwapChainOccluded = false;

    FNFC_FanController Controller;
    FNFC_Dashboard Dashboard;
    FNFC_DashboardContext DashboardContext;

    /** Intro animation played over the dashboard whenever the window comes up. */
    FNFC_SplashScreen SplashScreen;

    /** Background listener for the keyboard's NitroSense key. */
    FNFC_NitroSenseKey NitroSenseKey;
    std::wstring SettingsPath;
};
