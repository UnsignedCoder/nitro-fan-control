#include "Public/Input/NFC_NitroSenseKey.h"

#include "Public/Core/NFC_Logging.h"

namespace {
    /** Raw input usage page and usage of a keyboard (generic desktop controls, keyboard). */
    constexpr USHORT GenericDesktopUsagePage = 0x01;
    constexpr USHORT KeyboardUsage = 0x06;
}

bool FNFC_NitroSenseKey::Register(HWND TargetWindow) {
    RAWINPUTDEVICE Device = {};
    Device.usUsagePage = GenericDesktopUsagePage;
    Device.usUsage = KeyboardUsage;
    // Sink: deliver keys while another window has focus. No NOLEGACY flag, so the
    // normal keyboard messages our own UI relies on keep arriving untouched.
    Device.dwFlags = RIDEV_INPUTSINK;
    Device.hwndTarget = TargetWindow;
    if (!RegisterRawInputDevices(&Device, 1, sizeof(Device))) {
        NFC_LOG(LogInput, Warning, "Couldn't listen for the NitroSense key (error %lu)", GetLastError());
        return false;
    }
    bRegistered = true;
    NFC_LOG(LogInput, Log, "Listening for the NitroSense key");
    return true;
}

void FNFC_NitroSenseKey::Unregister() {
    if (!bRegistered) {
        return;
    }
    RAWINPUTDEVICE Device = {};
    Device.usUsagePage = GenericDesktopUsagePage;
    Device.usUsage = KeyboardUsage;
    Device.dwFlags = RIDEV_REMOVE;
    Device.hwndTarget = nullptr;
    RegisterRawInputDevices(&Device, 1, sizeof(Device));
    bRegistered = false;
}

void FNFC_NitroSenseKey::HandleRawInput(LPARAM RawInputHandle) {
    RAWINPUT Input = {};
    UINT Size = sizeof(Input);
    const UINT Copied = GetRawInputData(reinterpret_cast<HRAWINPUT>(RawInputHandle), RID_INPUT, &Input, &Size, sizeof(RAWINPUTHEADER));
    if (Copied == static_cast<UINT>(-1) || Input.header.dwType != RIM_TYPEKEYBOARD) {
        return;
    }

    // Only the extended scan code E0 75 is the NitroSense key; everything else is
    // dropped here and never stored.
    const RAWKEYBOARD& Key = Input.data.keyboard;
    if (Key.MakeCode != NitroSenseScanCode || (Key.Flags & RI_KEY_E0) == 0) {
        return;
    }
    const ULONGLONG Now = GetTickCount64();
    const ULONGLONG SinceLastEvent = Now - LastEventTick;
    LastEventTick = Now;
    const bool bReleased = (Key.Flags & RI_KEY_BREAK) != 0;
    if (bReleased) {
        bKeyHeld = false;
        return;
    }
    // Auto-repeat arrives every few dozen milliseconds while held; a longer gap means the
    // release got lost somewhere (e.g. during sleep), so treat it as a fresh press.
    if (bKeyHeld && SinceLastEvent < RepeatGapMs) {
        return;
    }
    bKeyHeld = true;
    NFC_LOG(LogInput, Log, "NitroSense key pressed");
    OnPressed.Broadcast();
}
