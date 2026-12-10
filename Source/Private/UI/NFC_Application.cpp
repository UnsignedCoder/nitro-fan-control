#include "Public/UI/NFC_Application.h"

#include "Public/Core/NFC_Logging.h"
#include "Public/UI/NFC_Theme.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "implot.h"

#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#define SECURITY_WIN32
#include <security.h>

#include <cmath>
#include <cstdio>
#include <fstream>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);

namespace {
    constexpr UINT TrayCallbackMessage = WM_APP + 1;
    constexpr UINT FailsafeMessage = WM_APP + 2;
    constexpr UINT RecoveredMessage = WM_APP + 3;
    constexpr UINT TrayIconId = 1;
    constexpr UINT_PTR TrayRefreshTimer = 1;
    constexpr UINT_PTR NitroSenseCheckTimer = 2;

    enum ETrayCommand : UINT {
        TrayCommandShow = 1,
        TrayCommandAuto,
        TrayCommandCurve,
        TrayCommandMax,
        TrayCommandExit
    };

    /** Name of the scheduled task used for "Start with Windows". */
    constexpr wchar_t AutostartTaskName[] = L"NitroFanControl";

    /** Acer's NitroSense/Predator service, which can switch the fans back to Acer's mode. */
    constexpr wchar_t NitroSenseServiceName[] = L"PSSvc";

    /** Default window size in DIPs; scaled by DPI and clamped to the work area. */
    constexpr int DefaultWindowWidth = 1260;
    constexpr int DefaultWindowHeight = 880;

    /** Payload for controller events marshalled to the UI thread. */
    struct FNFC_PostedEvent {
        bool bActive = false;
        std::string Text;
    };

    std::wstring SystemProgramPath(const wchar_t* ProgramName) {
        wchar_t SystemDirectory[MAX_PATH] = {};
        GetSystemDirectoryW(SystemDirectory, MAX_PATH);
        return std::wstring(L"\"") + SystemDirectory + L"\\" + ProgramName + L"\"";
    }

    std::wstring EscapeXml(const std::wstring& Text) {
        std::wstring Escaped;
        for (const wchar_t Character : Text) {
            switch (Character) {
                case L'&':  Escaped += L"&amp;";  break;
                case L'<':  Escaped += L"&lt;";   break;
                case L'>':  Escaped += L"&gt;";   break;
                case L'"':  Escaped += L"&quot;"; break;
                default:    Escaped += Character; break;
            }
        }
        return Escaped;
    }
}

bool FNFC_Application::Initialize(HINSTANCE InInstance, bool bStartMinimized) {
    Instance = InInstance;
    ImGui_ImplWin32_EnableDpiAwareness();

    const std::wstring SettingsDirectory = FNFC_Settings::GetSettingsDirectory();
    SettingsPath = SettingsDirectory + L"\\settings.ini";
    FNFC_Logger::Initialize(SettingsDirectory + L"\\NitroFanControl.log");
    NFC_LOG(LogNitroFan, Log, "Nitro Fan Control starting");

    FNFC_Settings Settings;
    Settings.Load(SettingsPath);
    bStartMinimized = bStartMinimized || Settings.bStartMinimized;

    // --- Window ---
    LargeIcon = CreateAppIcon(GetSystemMetrics(SM_CXICON) * 2);
    SmallIcon = CreateAppIcon(GetSystemMetrics(SM_CXSMICON));
    WNDCLASSEXW WindowClass = {sizeof(WindowClass)};
    WindowClass.style = CS_CLASSDC;
    WindowClass.lpfnWndProc = WindowProc;
    WindowClass.hInstance = Instance;
    WindowClass.hIcon = LargeIcon;
    WindowClass.hIconSm = SmallIcon;
    WindowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    WindowClass.lpszClassName = WindowClassName;
    RegisterClassExW(&WindowClass);

    const POINT Origin = {0, 0};
    HMONITOR Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    DpiScale = ImGui_ImplWin32_GetDpiScaleForMonitor(Monitor);
    MONITORINFO MonitorInfo = {sizeof(MonitorInfo)};
    GetMonitorInfoW(Monitor, &MonitorInfo);
    const RECT WorkArea = MonitorInfo.rcWork;
    const int WorkWidth = WorkArea.right - WorkArea.left;
    const int WorkHeight = WorkArea.bottom - WorkArea.top;
    const int Width = std::min(static_cast<int>(DefaultWindowWidth * DpiScale), static_cast<int>(WorkWidth * 0.94f));
    const int Height = std::min(static_cast<int>(DefaultWindowHeight * DpiScale), static_cast<int>(WorkHeight * 0.94f));

    Window = CreateWindowExW(0, WindowClassName, L"Nitro Fan Control", WS_OVERLAPPEDWINDOW,
                             WorkArea.left + (WorkWidth - Width) / 2, WorkArea.top + (WorkHeight - Height) / 2, Width, Height,
                             nullptr, nullptr, Instance, this);
    if (!Window) {
        NFC_LOG(LogUserInterface, Error, "CreateWindow failed (error %lu)", GetLastError());
        return false;
    }

    // Let non-elevated processes ask us to show or quit (UIPI blocks them otherwise).
    ChangeWindowMessageFilterEx(Window, ShowWindowMessage, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(Window, QuitMessage, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(Window, HideWindowMessage, MSGFLT_ALLOW, nullptr);

    // Dark title bar tinted to match the app background.
    const BOOL bDarkMode = TRUE;
    DwmSetWindowAttribute(Window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &bDarkMode, sizeof(bDarkMode));
    const COLORREF CaptionColor = RGB(0x10, 0x13, 0x1A);
    DwmSetWindowAttribute(Window, 35 /* DWMWA_CAPTION_COLOR */, &CaptionColor, sizeof(CaptionColor));
    DwmSetWindowAttribute(Window, 34 /* DWMWA_BORDER_COLOR */, &CaptionColor, sizeof(CaptionColor));

    if (!CreateDeviceD3D()) {
        NFC_LOG(LogUserInterface, Error, "Direct3D 11 initialization failed");
        CleanupDeviceD3D();
        return false;
    }

    // --- Dear ImGui ---
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& Io = ImGui::GetIO();
    Io.IniFilename = nullptr;
    Io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    const FNFC_Fonts Fonts = FNFC_Theme::LoadFonts();
    FNFC_Theme::ApplyStyle(DpiScale);
    ImGui_ImplWin32_Init(Window);
    ImGui_ImplDX11_Init(Device, DeviceContext);
    Dashboard.Initialize(Fonts, DpiScale);
    SplashScreen.Initialize(Fonts, DpiScale);

    // --- Controller and its events (marshalled to the UI thread) ---
    HWND TargetWindow = Window;
    Controller.OnFailsafeChanged.Add([TargetWindow](bool bActive, std::string Reason) {
        PostMessageW(TargetWindow, FailsafeMessage, 0, reinterpret_cast<LPARAM>(new FNFC_PostedEvent{bActive, Reason}));
    });
    Controller.OnControlRecovered.Add([TargetWindow](std::string Text) {
        PostMessageW(TargetWindow, RecoveredMessage, 0, reinterpret_cast<LPARAM>(new FNFC_PostedEvent{true, Text}));
    });
    Dashboard.OnAutostartToggled.Add([this](bool bEnable) { SetAutostart(bEnable); });
    Dashboard.OnStopNitroSenseRequested.Add([this]() { StopNitroSenseService(); });
    Controller.Start(Settings, SettingsPath);

    // --- NitroSense key: always listened for, the setting decides whether it acts ---
    NitroSenseKey.OnPressed.Add([this]() {
        if (Controller.GetSettings().bNitroSenseKeyOpensApp) {
            ShowMainWindow();
        }
    });
    NitroSenseKey.Register(Window);

    DashboardContext.bAutostartEnabled = IsAutostartEnabled();
    RefreshNitroSenseState();
    SetTimer(Window, TrayRefreshTimer, 2000, nullptr);
    SetTimer(Window, NitroSenseCheckTimer, 5000, nullptr);
    UpdateTrayIcon(true);

    if (bStartMinimized) {
        bWindowVisible = false;
        bTrayBalloonShown = true;
    } else {
        if (Settings.bShowSplashScreen) {
            SplashScreen.Play();
        }
        ShowWindow(Window, SW_SHOWDEFAULT);
        UpdateWindow(Window);
    }
    return true;
}

int FNFC_Application::Run() {
    while (bRunning) {
        if (!bWindowVisible) {
            // Hidden in the tray: block until something happens; nothing to draw.
            MSG Message;
            if (GetMessageW(&Message, nullptr, 0, 0) <= 0) {
                bRunning = false;
                break;
            }
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
            continue;
        }

        MSG Message;
        while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE)) {
            if (Message.message == WM_QUIT) {
                bRunning = false;
            }
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
        if (!bRunning || !bWindowVisible) {
            continue;
        }
        if (bSwapChainOccluded && SwapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
            continue;
        }
        bSwapChainOccluded = false;
        if (IsIconic(Window)) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 250, QS_ALLINPUT);
            continue;
        }
        RenderFrame();
        // Unfocused: ~20 fps is plenty for gauges that update once a second.
        if (GetForegroundWindow() != Window) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 45, QS_ALLINPUT);
        }
    }
    return 0;
}

void FNFC_Application::RenderFrame() {
    if (PendingResizeWidth != 0 && PendingResizeHeight != 0) {
        CleanupRenderTarget();
        SwapChain->ResizeBuffers(0, PendingResizeWidth, PendingResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
        PendingResizeWidth = PendingResizeHeight = 0;
        CreateRenderTarget();
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    Dashboard.Draw(Controller, DashboardContext);
    SplashScreen.Draw();
    ImGui::Render();

    const float ClearColor[4] = {0x10 / 255.0f, 0x13 / 255.0f, 0x1A / 255.0f, 1.0f};
    DeviceContext->OMSetRenderTargets(1, &RenderTargetView, nullptr);
    DeviceContext->ClearRenderTargetView(RenderTargetView, ClearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    const HRESULT PresentResult = SwapChain->Present(1, 0);
    bSwapChainOccluded = PresentResult == DXGI_STATUS_OCCLUDED;
}

void FNFC_Application::Shutdown() {
    KillTimer(Window, TrayRefreshTimer);
    KillTimer(Window, NitroSenseCheckTimer);
    NitroSenseKey.Unregister();
    Controller.Stop();
    UpdateTrayIcon(false);

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    if (Window) {
        DestroyWindow(Window);
        Window = nullptr;
    }
    UnregisterClassW(WindowClassName, Instance);
    DestroyIcon(LargeIcon);
    DestroyIcon(SmallIcon);
    NFC_LOG(LogNitroFan, Log, "Nitro Fan Control exited");
    FNFC_Logger::Shutdown();
}

void FNFC_Application::EmergencyRestore() {
    Controller.EmergencyRestore();
}

LRESULT CALLBACK FNFC_Application::WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) {
    if (Message == WM_NCCREATE) {
        const CREATESTRUCTW* Create = reinterpret_cast<CREATESTRUCTW*>(LParam);
        SetWindowLongPtrW(Window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(Create->lpCreateParams));
    }
    FNFC_Application* Application = reinterpret_cast<FNFC_Application*>(GetWindowLongPtrW(Window, GWLP_USERDATA));
    if (Application) {
        return Application->HandleMessage(Window, Message, WParam, LParam);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

LRESULT FNFC_Application::HandleMessage(HWND InWindow, UINT Message, WPARAM WParam, LPARAM LParam) {
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(InWindow, Message, WParam, LParam)) {
        return true;
    }

    switch (Message) {
        case WM_SIZE:
            if (WParam != SIZE_MINIMIZED) {
                PendingResizeWidth = LOWORD(LParam);
                PendingResizeHeight = HIWORD(LParam);
            }
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO* Limits = reinterpret_cast<MINMAXINFO*>(LParam);
            Limits->ptMinTrackSize.x = static_cast<LONG>(980 * DpiScale);
            Limits->ptMinTrackSize.y = static_cast<LONG>(640 * DpiScale);
            return 0;
        }

        case WM_DPICHANGED: {
            DpiScale = HIWORD(WParam) / 96.0f;
            FNFC_Theme::ApplyStyle(DpiScale);
            Dashboard.SetScale(DpiScale);
            SplashScreen.SetScale(DpiScale);
            const RECT* Suggested = reinterpret_cast<RECT*>(LParam);
            SetWindowPos(InWindow, nullptr, Suggested->left, Suggested->top, Suggested->right - Suggested->left,
                         Suggested->bottom - Suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }

        case WM_CLOSE:
            if (Controller.GetSettings().bCloseToTray) {
                HideToTray();
            } else {
                bRunning = false;
                PostQuitMessage(0);
            }
            return 0;

        case WM_TIMER:
            if (WParam == TrayRefreshTimer) {
                UpdateTrayIcon(false);
            } else if (WParam == NitroSenseCheckTimer) {
                RefreshNitroSenseState();
            }
            return 0;

        case WM_POWERBROADCAST:
            if (WParam == PBT_APMRESUMEAUTOMATIC || WParam == PBT_APMRESUMESUSPEND) {
                // The EC resets fan modes across sleep; re-assert right away instead of waiting a tick.
                NFC_LOG(LogFanControl, Log, "Resumed from sleep; re-applying fan control");
                Controller.RequestImmediateUpdate();
            }
            return TRUE;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (WParam) {
                // Windows is shutting down or logging off: give the fans back to the EC now,
                // there may be no chance later.
                Controller.Stop();
            }
            return 0;

        case TrayCallbackMessage:
            switch (LOWORD(LParam)) {
                case WM_LBUTTONUP:
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    ShowMainWindow();
                    break;
                case WM_RBUTTONUP:
                case WM_CONTEXTMENU:
                    ShowTrayMenu();
                    break;
            }
            return 0;

        case FailsafeMessage:
        case RecoveredMessage: {
            FNFC_PostedEvent* Event = reinterpret_cast<FNFC_PostedEvent*>(LParam);
            if (Message == FailsafeMessage) {
                Dashboard.PushToast(Event->bActive ? "Safety override: " + Event->Text + "." : "Safety override cleared.",
                                    Event->bActive ? NFC_Palette::Hot : NFC_Palette::Good);
            } else {
                Dashboard.PushToast(Event->Text, NFC_Palette::Warm);
            }
            if (!bWindowVisible && Message == FailsafeMessage && Event->bActive) {
                NOTIFYICONDATAW Balloon = {sizeof(Balloon)};
                Balloon.hWnd = Window;
                Balloon.uID = TrayIconId;
                Balloon.uFlags = NIF_INFO;
                Balloon.dwInfoFlags = NIIF_WARNING;
                wcscpy_s(Balloon.szInfoTitle, L"Fan safety override");
                MultiByteToWideChar(CP_UTF8, 0, Event->Text.c_str(), -1, Balloon.szInfo, ARRAYSIZE(Balloon.szInfo));
                Shell_NotifyIconW(NIM_MODIFY, &Balloon);
            }
            delete Event;
            return 0;
        }

        case WM_INPUT:
            NitroSenseKey.HandleRawInput(LParam);
            // DefWindowProc must still see WM_INPUT so Windows can free the input data.
            return DefWindowProcW(InWindow, Message, WParam, LParam);

        case ShowWindowMessage:
            ShowMainWindow();
            return 0;

        case HideWindowMessage:
            HideToTray();
            return 0;

        case QuitMessage:
            NFC_LOG(LogNitroFan, Log, "Quit requested by another process");
            bRunning = false;
            PostQuitMessage(0);
            return 0;

        case WM_DESTROY:
            return 0;
    }

    // Explorer restarted: the tray icon is gone and must be re-added.
    static const UINT TaskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");
    if (Message == TaskbarCreatedMessage) {
        UpdateTrayIcon(true);
        return 0;
    }
    return DefWindowProcW(InWindow, Message, WParam, LParam);
}

bool FNFC_Application::CreateDeviceD3D() {
    DXGI_SWAP_CHAIN_DESC Description = {};
    Description.BufferCount = 2;
    Description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Description.OutputWindow = Window;
    Description.SampleDesc.Count = 1;
    Description.Windowed = TRUE;
    Description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    const D3D_FEATURE_LEVEL FeatureLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL ObtainedLevel;
    HRESULT Result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, FeatureLevels, 2, D3D11_SDK_VERSION,
                                                   &Description, &SwapChain, &Device, &ObtainedLevel, &DeviceContext);
    if (Result == DXGI_ERROR_UNSUPPORTED) {
        // No usable GPU driver (e.g. remote session): fall back to the WARP software rasterizer.
        Result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, FeatureLevels, 2, D3D11_SDK_VERSION,
                                               &Description, &SwapChain, &Device, &ObtainedLevel, &DeviceContext);
    }
    if (FAILED(Result)) {
        return false;
    }
    CreateRenderTarget();
    return true;
}

void FNFC_Application::CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (SwapChain) { SwapChain->Release(); SwapChain = nullptr; }
    if (DeviceContext) { DeviceContext->Release(); DeviceContext = nullptr; }
    if (Device) { Device->Release(); Device = nullptr; }
}

void FNFC_Application::CreateRenderTarget() {
    ID3D11Texture2D* BackBuffer = nullptr;
    SwapChain->GetBuffer(0, IID_PPV_ARGS(&BackBuffer));
    if (BackBuffer) {
        Device->CreateRenderTargetView(BackBuffer, nullptr, &RenderTargetView);
        BackBuffer->Release();
    }
}

void FNFC_Application::CleanupRenderTarget() {
    if (RenderTargetView) {
        RenderTargetView->Release();
        RenderTargetView = nullptr;
    }
}

void FNFC_Application::UpdateTrayIcon(bool bAdd) {
    NOTIFYICONDATAW IconData = {sizeof(IconData)};
    IconData.hWnd = Window;
    IconData.uID = TrayIconId;
    if (!bAdd && !bRunning) {
        Shell_NotifyIconW(NIM_DELETE, &IconData);
        return;
    }
    IconData.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    IconData.uCallbackMessage = TrayCallbackMessage;
    IconData.hIcon = SmallIcon;

    const FNFC_ControllerSnapshot State = Controller.GetSnapshot();
    static const wchar_t* const ModeNames[] = {L"Auto", L"Custom", L"Max"};
    wchar_t Cpu[16] = L"--";
    wchar_t Gpu[16] = L"--";
    if (State.bCpuValid) {
        swprintf_s(Cpu, L"%.0f°C", State.Cpu.Celsius);
    }
    if (State.bGpuValid) {
        swprintf_s(Gpu, L"%.0f°C", State.Gpu.Celsius);
    }
    // szTip holds 128 characters; this stays well under it.
    // A fan forced by a safety override shows that instead of its mode.
    auto FanLabel = [&State](int FanIndex) {
        return State.Fans[FanIndex].bForcedMax ? L"Safety 100%" : ModeNames[static_cast<int>(State.Fans[FanIndex].Mode)];
    };
    swprintf_s(IconData.szTip, L"Nitro Fan Control\nCPU %s · %d RPM · %s\nGPU %s · %d RPM · %s",
               Cpu, State.Fans[0].Rpm, FanLabel(0),
               Gpu, State.Fans[1].Rpm, FanLabel(1));

    static bool bIconAdded = false;
    if (bAdd || !bIconAdded) {
        Shell_NotifyIconW(NIM_DELETE, &IconData);
        bIconAdded = Shell_NotifyIconW(NIM_ADD, &IconData) != FALSE;
        IconData.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &IconData);
    } else {
        Shell_NotifyIconW(NIM_MODIFY, &IconData);
    }
}

void FNFC_Application::ShowTrayMenu() {
    // The tray switches both fans together; with mixed modes no entry is checked.
    ENFC_FanMode Mode = ENFC_FanMode::Curve;
    const bool bShared = Controller.GetSettings().GetSharedMode(Mode);
    auto CheckFlag = [bShared, Mode](ENFC_FanMode Entry) { return bShared && Mode == Entry ? MF_CHECKED : 0u; };
    HMENU Menu = CreatePopupMenu();
    AppendMenuW(Menu, MF_STRING, TrayCommandShow, L"Open Nitro Fan Control");
    AppendMenuW(Menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(Menu, MF_STRING | CheckFlag(ENFC_FanMode::Auto), TrayCommandAuto, L"Both fans: Auto (Acer)");
    AppendMenuW(Menu, MF_STRING | CheckFlag(ENFC_FanMode::Curve), TrayCommandCurve, L"Both fans: Custom curve");
    AppendMenuW(Menu, MF_STRING | CheckFlag(ENFC_FanMode::Max), TrayCommandMax, L"Both fans: Max");
    AppendMenuW(Menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(Menu, MF_STRING, TrayCommandExit, L"Exit (fans back to Acer auto)");
    SetMenuDefaultItem(Menu, TrayCommandShow, FALSE);

    POINT Cursor;
    GetCursorPos(&Cursor);
    // Required so the menu closes when the user clicks elsewhere.
    SetForegroundWindow(Window);
    const UINT Command = TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, Cursor.x, Cursor.y, 0, Window, nullptr);
    DestroyMenu(Menu);

    switch (Command) {
        case TrayCommandShow:
            ShowMainWindow();
            break;
        case TrayCommandAuto:
        case TrayCommandCurve:
        case TrayCommandMax: {
            FNFC_Settings Settings = Controller.GetSettings();
            Settings.SetAllFanModes(Command == TrayCommandAuto ? ENFC_FanMode::Auto : (Command == TrayCommandCurve ? ENFC_FanMode::Curve : ENFC_FanMode::Max));
            Controller.ApplySettings(Settings, true);
            break;
        }
        case TrayCommandExit:
            bRunning = false;
            PostQuitMessage(0);
            break;
        default:
            break;
    }
}

void FNFC_Application::ShowMainWindow() {
    const bool bWasHidden = !bWindowVisible;
    const HWND PreviousForeground = GetForegroundWindow();
    if (Controller.GetSettings().bShowSplashScreen && (bWasHidden || IsIconic(Window) || PreviousForeground != Window)) {
        SplashScreen.Play();
    }
    bWindowVisible = true;
    if (bWasHidden) {
        // Render the splash's first frame before showing, so the stale dashboard frame
        // from when the window was hidden never flashes on screen.
        RenderFrame();
    }
    ShowWindow(Window, IsIconic(Window) ? SW_RESTORE : SW_SHOW);

    // Windows only lets the process that produced the latest input take the foreground.
    // An empty mouse event (no movement, no buttons) makes that us without the user
    // noticing anything; the same trick Microsoft PowerToys uses.
    INPUT EmptyMouseInput = {};
    EmptyMouseInput.type = INPUT_MOUSE;
    SendInput(1, &EmptyMouseInput, sizeof(EmptyMouseInput));
    if (!SetForegroundWindow(Window)) {
        // Fallback: join the input queue of the app in front for a moment, so our request
        // counts as coming from it; detach right after.
        const DWORD ForegroundThread = PreviousForeground ? GetWindowThreadProcessId(PreviousForeground, nullptr) : 0;
        const DWORD OwnThread = GetCurrentThreadId();
        const bool bAttached = ForegroundThread != 0 && ForegroundThread != OwnThread && AttachThreadInput(ForegroundThread, OwnThread, TRUE);
        BringWindowToTop(Window);
        SetForegroundWindow(Window);
        if (bAttached) {
            AttachThreadInput(ForegroundThread, OwnThread, FALSE);
        }
    }
    if (GetForegroundWindow() != Window) {
        NFC_LOG(LogUserInterface, Warning, "Windows didn't let the window come to the front");
    }
}

void FNFC_Application::HideToTray() {
    ShowWindow(Window, SW_HIDE);
    bWindowVisible = false;
    if (!bTrayBalloonShown) {
        bTrayBalloonShown = true;
        NOTIFYICONDATAW Balloon = {sizeof(Balloon)};
        Balloon.hWnd = Window;
        Balloon.uID = TrayIconId;
        Balloon.uFlags = NIF_INFO;
        Balloon.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
        wcscpy_s(Balloon.szInfoTitle, L"Still controlling your fans");
        wcscpy_s(Balloon.szInfo, L"Nitro Fan Control keeps running in the tray. Right-click the icon to exit.");
        Shell_NotifyIconW(NIM_MODIFY, &Balloon);
    }
}

HICON FNFC_Application::CreateAppIcon(int Size) {
    BITMAPV5HEADER Header = {};
    Header.bV5Size = sizeof(Header);
    Header.bV5Width = Size;
    Header.bV5Height = -Size;
    Header.bV5Planes = 1;
    Header.bV5BitCount = 32;
    Header.bV5Compression = BI_BITFIELDS;
    Header.bV5RedMask = 0x00FF0000;
    Header.bV5GreenMask = 0x0000FF00;
    Header.bV5BlueMask = 0x000000FF;
    Header.bV5AlphaMask = 0xFF000000;
    void* Bits = nullptr;
    HDC ScreenDc = GetDC(nullptr);
    HBITMAP Color = CreateDIBSection(ScreenDc, reinterpret_cast<BITMAPINFO*>(&Header), DIB_RGB_COLORS, &Bits, nullptr, 0);
    ReleaseDC(nullptr, ScreenDc);
    if (!Color || !Bits) {
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    // Rasterize with 4x4 supersampling: a graphite disc with five swept red blades.
    uint32_t* Pixels = static_cast<uint32_t*>(Bits);
    const float Center = Size * 0.5f;
    const float DiscRadius = Size * 0.5f;
    const float BladeRadius = Size * 0.44f;
    const float HubRadius = Size * 0.13f;
    for (int PixelY = 0; PixelY < Size; ++PixelY) {
        for (int PixelX = 0; PixelX < Size; ++PixelX) {
            float DiscCoverage = 0.0f;
            float BladeCoverage = 0.0f;
            for (int SampleIndex = 0; SampleIndex < 16; ++SampleIndex) {
                const float X = PixelX + (SampleIndex % 4 + 0.5f) / 4.0f - Center;
                const float Y = PixelY + (SampleIndex / 4 + 0.5f) / 4.0f - Center;
                const float Radius = std::sqrt(X * X + Y * Y);
                if (Radius > DiscRadius) {
                    continue;
                }
                DiscCoverage += 1.0f;
                if (Radius < HubRadius * 0.55f) {
                    continue;
                }
                if (Radius < HubRadius) {
                    BladeCoverage += 1.0f;
                    continue;
                }
                if (Radius > BladeRadius) {
                    continue;
                }
                const float Sweep = 0.9f * (Radius / BladeRadius);
                float Phase = std::atan2(Y, X) - Sweep;
                const float Period = 2.0f * 3.14159265f / 5.0f;
                Phase = std::fmod(std::fmod(Phase, Period) + Period, Period);
                if (Phase < Period * 0.58f) {
                    BladeCoverage += 1.0f;
                }
            }
            DiscCoverage /= 16.0f;
            BladeCoverage /= 16.0f;
            // Blend red blades over the graphite disc, output non-premultiplied BGRA.
            const float BladeMix = DiscCoverage > 0.0f ? BladeCoverage / DiscCoverage : 0.0f;
            const int Red = static_cast<int>(0x1A + (0xFF - 0x1A) * BladeMix);
            const int Green = static_cast<int>(0x1F + (0x3D - 0x1F) * BladeMix);
            const int Blue = static_cast<int>(0x2A + (0x57 - 0x2A) * BladeMix);
            const int Alpha = static_cast<int>(255.0f * DiscCoverage);
            Pixels[PixelY * Size + PixelX] = (static_cast<uint32_t>(Alpha) << 24) | (Red << 16) | (Green << 8) | Blue;
        }
    }

    HBITMAP Mask = CreateBitmap(Size, Size, 1, 1, nullptr);
    ICONINFO IconInfo = {};
    IconInfo.fIcon = TRUE;
    IconInfo.hbmColor = Color;
    IconInfo.hbmMask = Mask;
    HICON Icon = CreateIconIndirect(&IconInfo);
    DeleteObject(Color);
    DeleteObject(Mask);
    return Icon ? Icon : LoadIconW(nullptr, IDI_APPLICATION);
}

int FNFC_Application::RunHidden(const std::wstring& CommandLine) {
    STARTUPINFOW StartupInfo = {sizeof(StartupInfo)};
    PROCESS_INFORMATION ProcessInfo = {};
    std::wstring MutableCommandLine = CommandLine;
    if (!CreateProcessW(nullptr, MutableCommandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &StartupInfo, &ProcessInfo)) {
        return -1;
    }
    WaitForSingleObject(ProcessInfo.hProcess, 15000);
    DWORD ExitCode = static_cast<DWORD>(-1);
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(ProcessInfo.hThread);
    return static_cast<int>(ExitCode);
}

bool FNFC_Application::IsAutostartEnabled() {
    return RunHidden(SystemProgramPath(L"schtasks.exe") + L" /Query /TN " + AutostartTaskName) == 0;
}

void FNFC_Application::SetAutostart(bool bEnable) {
    const std::wstring Schtasks = SystemProgramPath(L"schtasks.exe");
    if (!bEnable) {
        const int Result = RunHidden(Schtasks + L" /Delete /F /TN " + AutostartTaskName);
        NFC_LOG(LogNitroFan, Log, "Removed logon task (schtasks exit %d)", Result);
        DashboardContext.bAutostartEnabled = IsAutostartEnabled();
        return;
    }

    // A scheduled task (not the Run key) because the app needs elevation and the
    // Run key would hit a UAC prompt on every logon. XML, because schtasks' flags
    // can't turn off "only start on AC power", which matters on a laptop.
    wchar_t ExecutablePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, ExecutablePath, MAX_PATH);
    wchar_t UserName[256] = {};
    ULONG UserNameLength = ARRAYSIZE(UserName);
    GetUserNameExW(NameSamCompatible, UserName, &UserNameLength);

    std::wstring Xml =
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        L"  <RegistrationInfo><Description>Starts Nitro Fan Control in the tray at logon.</Description></RegistrationInfo>\n"
        L"  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + EscapeXml(UserName) + L"</UserId><Delay>PT5S</Delay></LogonTrigger></Triggers>\n"
        L"  <Principals><Principal id=\"Author\"><UserId>" + EscapeXml(UserName) + L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>\n"
        L"  <Settings>\n"
        L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\n"
        L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\n"
        L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\n"
        L"    <AllowHardTerminate>true</AllowHardTerminate>\n"
        L"    <StartWhenAvailable>false</StartWhenAvailable>\n"
        L"    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>\n"
        L"    <IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>\n"
        L"    <AllowStartOnDemand>true</AllowStartOnDemand>\n"
        L"    <Enabled>true</Enabled>\n"
        L"    <Hidden>false</Hidden>\n"
        L"    <RunOnlyIfIdle>false</RunOnlyIfIdle>\n"
        L"    <WakeToRun>false</WakeToRun>\n"
        L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\n"
        L"    <Priority>5</Priority>\n"
        L"  </Settings>\n"
        L"  <Actions Context=\"Author\"><Exec><Command>" + EscapeXml(ExecutablePath) + L"</Command><Arguments>--minimized</Arguments></Exec></Actions>\n"
        L"</Task>\n";

    const std::wstring XmlPath = FNFC_Settings::GetSettingsDirectory() + L"\\autostart-task.xml";
    {
        std::ofstream File(XmlPath, std::ios::binary | std::ios::trunc);
        const unsigned char ByteOrderMark[2] = {0xFF, 0xFE};
        File.write(reinterpret_cast<const char*>(ByteOrderMark), 2);
        File.write(reinterpret_cast<const char*>(Xml.data()), static_cast<std::streamsize>(Xml.size() * sizeof(wchar_t)));
    }
    const int Result = RunHidden(Schtasks + L" /Create /F /TN " + AutostartTaskName + L" /XML \"" + XmlPath + L"\"");
    DeleteFileW(XmlPath.c_str());
    if (Result != 0) {
        NFC_LOG(LogNitroFan, Error, "Creating the logon task failed (schtasks exit %d)", Result);
        Dashboard.PushToast("Couldn't create the startup task. See the log for details.", NFC_Palette::Hot);
    } else {
        NFC_LOG(LogNitroFan, Log, "Logon task created");
        Dashboard.PushToast("Nitro Fan Control will start with Windows, in the tray.", NFC_Palette::Good);
    }
    DashboardContext.bAutostartEnabled = IsAutostartEnabled();
}

void FNFC_Application::RefreshNitroSenseState() {
    DashboardContext.bNitroSenseServiceRunning = false;
    SC_HANDLE ServiceManager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!ServiceManager) {
        return;
    }
    SC_HANDLE Service = OpenServiceW(ServiceManager, NitroSenseServiceName, SERVICE_QUERY_STATUS);
    if (Service) {
        SERVICE_STATUS Status = {};
        if (QueryServiceStatus(Service, &Status)) {
            DashboardContext.bNitroSenseServiceRunning = Status.dwCurrentState == SERVICE_RUNNING || Status.dwCurrentState == SERVICE_START_PENDING;
        }
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(ServiceManager);
}

void FNFC_Application::StopNitroSenseService() {
    SC_HANDLE ServiceManager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!ServiceManager) {
        return;
    }
    SC_HANDLE Service = OpenServiceW(ServiceManager, NitroSenseServiceName, SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (Service) {
        SERVICE_STATUS Status = {};
        if (ControlService(Service, SERVICE_CONTROL_STOP, &Status)) {
            NFC_LOG(LogNitroFan, Log, "Stopped the NitroSense service (PSSvc) at the user's request");
            Dashboard.PushToast("NitroSense service stopped until the next reboot.", NFC_Palette::Good);
        } else {
            NFC_LOG(LogNitroFan, Warning, "Stopping PSSvc failed (error %lu)", GetLastError());
            Dashboard.PushToast("Couldn't stop the NitroSense service.", NFC_Palette::Hot);
        }
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(ServiceManager);
    RefreshNitroSenseState();
}
