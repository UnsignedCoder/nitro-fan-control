#pragma once

#include "Public/Core/NFC_Delegate.h"

#include <windows.h>

/**
 * Listens for the laptop's dedicated NitroSense key, even while the app is hidden in the tray.
 *
 * On the AN515-57 the key is not an Acer firmware event: the keyboard sends an ordinary
 * extended scan code (E0 75) that Windows has no key name for (virtual key 0xFF), so a
 * normal hotkey registration can't catch it. Instead the window subscribes to raw keyboard
 * input in "sink" mode, which delivers every key to us in the background without hooking,
 * delaying or swallowing anyone else's typing. All other keys are ignored on arrival.
 *
 * @note Holding the key fires once: auto-repeat presses are ignored until the key is released.
 * @see FNFC_Application owns the window that receives the raw input and binds OnPressed.
 */
class FNFC_NitroSenseKey {
public:
    /**
     * Subscribes a window to background keyboard input.
     * @param TargetWindow Window whose message loop receives WM_INPUT.
     * @return False if Windows refused the subscription (the key then does nothing).
     */
    bool Register(HWND TargetWindow);

    /** Stops the background keyboard subscription. */
    void Unregister();

    /**
     * Inspects one WM_INPUT message and broadcasts OnPressed when it is a fresh press of the NitroSense key.
     * @param RawInputHandle The message's LPARAM.
     */
    void HandleRawInput(LPARAM RawInputHandle);

    // --- Events ---

    /** The NitroSense key went down (once per physical press). */
    TNFC_MulticastDelegate<> OnPressed;

    /** Hardware scan code of the NitroSense key, without its E0 "extended" prefix. */
    static constexpr USHORT NitroSenseScanCode = 0x75;

    /** Presses closer together than this while the key is held are auto-repeat, in milliseconds. */
    static constexpr ULONGLONG RepeatGapMs = 600;

private:
    /** True between a press and its release, so auto-repeat doesn't re-trigger. */
    bool bKeyHeld = false;

    /** Tick count of the last NitroSense key event (press or release). */
    ULONGLONG LastEventTick = 0;

    /** Subscription is active. */
    bool bRegistered = false;
};
