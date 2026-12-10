<p align="center"><img src="docs/images/logo.png" width="96" alt="Nitro Fan Control logo"></p>

<h1 align="center">Nitro Fan Control</h1>

<p align="center"><b>Custom fan curves for the Acer Nitro AN515-57, without NitroSense holding your fans back.</b></p>

<p align="center">
  <a href="https://github.com/UnsignedCoder/nitro-fan-control/releases/latest"><img src="https://img.shields.io/github/v/release/UnsignedCoder/nitro-fan-control?style=flat-square&label=release&color=555" alt="Latest release"></a>
  <a href="https://github.com/UnsignedCoder/nitro-fan-control/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/UnsignedCoder/nitro-fan-control/build.yml?branch=main&style=flat-square&label=build" alt="Build status"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square" alt="Windows 10 and 11">
  <img src="https://img.shields.io/badge/C%2B%2B-20-555?style=flat-square" alt="C++20">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-555?style=flat-square" alt="License: MIT"></a>
</p>

<p align="center">
  <a href="https://github.com/UnsignedCoder/nitro-fan-control/releases/latest"><img src="https://img.shields.io/badge/Download%20for%20Windows-2ea44f?style=for-the-badge&logo=github&logoColor=white" alt="Download for Windows"></a>
  <a href="#getting-started"><img src="https://img.shields.io/badge/Getting%20started-1f6feb?style=for-the-badge&logo=bookstack&logoColor=white" alt="Getting started"></a>
</p>

<p align="center"><img src="docs/images/main.png" width="900" alt="Nitro Fan Control: live CPU and GPU gauges with fan RPM, the fan curve editor, the tuning panel and the temperature history"></p>

NitroSense has a habit of not maxing the fans even when the CPU is already thermal throttling. Nitro Fan Control replaces its fan logic with yours. It reads the real CPU and GPU temperatures, follows a curve you draw, and talks straight to the laptop's embedded controller through the signed [PawnIO](https://pawnio.eu) driver. It's a single native exe written in C++20 with Dear ImGui. It idles in the tray and never wakes your NVIDIA GPU.

## Features

<table>
  <tr>
    <td width="58%"><img src="docs/images/cards.png" alt="CPU and GPU cards with ring gauges, spinning fan icons, RPM and fan duty"></td>
    <td>
      <h3>Live temperatures and fans</h3>
      The CPU temperature comes straight from Intel's thermal sensors: the fan curve follows the average of all cores, so short spikes on one core don't make the fans surge, while the hottest-core peak is shown on the card and still drives the critical-temperature safety. The card also shows where <i>your</i> CPU actually starts throttling (TjMax minus the BIOS offset, 92 °C on this laptop). The GPU temperature comes from the embedded controller, which never wakes the dGPU, or from NVIDIA NVML if you prefer. Both fans show live RPM and duty.
    </td>
  </tr>
  <tr>
    <td>
      <h3>Draw your own curve</h3>
      One curve per fan. Drag points, double-click to add one, right-click to remove one. The live dot shows where each fan sits on its curve right now. Start from <b>Silent</b>, <b>Balanced</b> or <b>Performance</b>, and choose whether a fan follows the CPU, the GPU, or whichever is hotter.
      <br><br>Each fan also has its <b>own mode</b>, like in NitroSense: keep the CPU fan on your curve while the GPU fan runs at <b>Max</b>, or leave one fan on Acer's <b>Auto</b>.
    </td>
    <td width="58%"><img src="docs/images/curve-editor.png" alt="The fan curve editor with the per-fan Auto, Custom and Max switch, draggable points, a temperature-colored gradient fill and the critical zone"></td>
  </tr>
  <tr>
    <td width="58%"><img src="docs/images/presets.png" alt="The My presets menu with saved fan setups and a box to save the current curves"></td>
    <td>
      <h3>Save your presets</h3>
      Happy with a setup? Save both fan curves and what they follow under a name, like <i>Gaming</i> or <i>Quiet night</i>, and switch back to it with one click. The active preset is ticked. Saving under an existing name overwrites it.
    </td>
  </tr>
  <tr>
    <td>
      <h3>Safety first</h3>
      Fans go to 100 % in <b>every</b> mode, Auto included, when:
      <ul>
        <li>the CPU or GPU reports thermal throttling: only that chip's fan, held for 15 s after it stops</li>
        <li>the CPU or GPU reaches the critical limit (92 °C by default): only that chip's fan, held for 15 s</li>
        <li>the sensors stop answering: both fans</li>
      </ul>
      Hysteresis and separate spin-up and spin-down speeds keep the fans from hunting up and down.
    </td>
    <td width="58%"><img src="docs/images/tuning.png" alt="The tuning panel: hysteresis, spin-up and spin-down speed, update interval, safety and sensor options"></td>
  </tr>
  <tr>
    <td width="58%"><img src="docs/images/history.png" alt="Ten minutes of CPU and GPU temperature and fan duty history"></td>
    <td>
      <h3>History</h3>
      Ten minutes of CPU and GPU temperatures and fan duty, so you can see what a game or a render actually does to your thermals. Hover for exact values.
    </td>
  </tr>
  <tr>
    <td>
      <h3>The NitroSense key opens it</h3>
      Uninstalled NitroSense? The NitroSense key above the keyboard now brings Nitro Fan Control up from the tray, straight to the front. A short intro animation plays while it comes in; click or press any key to skip it. Both can be turned off under <b>Tuning → App</b>.
    </td>
    <td width="58%"><img src="docs/images/splash.png" alt="The intro animation: a spinning fan logo with a loading ring, the Nitro Fan Control title and the Unsigned Hub credit"></td>
  </tr>
</table>

### And also

- **Auto / Custom / Max** modes, one click away in the app or the tray menu. Auto hands control back to Acer's own curve.
- **Separate mode per fan**, like NitroSense: keep the CPU fan on your curve while the GPU fan runs at Max, or leave one fan on Acer's auto. The top switch sets both fans at once.
- **Stays in control.** If sleep or NitroSense flips the fans back to Acer's mode, the app re-applies your settings within a second. It flags Acer's NitroSense service when it's running and can stop it for you.
- **Leaves no mess.** On exit, logoff, shutdown or a crash, the fans go back to Acer's automatic control. The EC values it changed are restored. They're saved to disk the moment they're captured, so even a power cut is repaired on the next start.
- **Tray app.** The tooltip shows both temperatures and RPMs. Closing the window hides it to the tray.
- **Start with Windows** in the tray, through an elevated logon task. There's no UAC prompt at every boot, and it starts on battery too.
- **Lightweight.** Nothing renders while it's in the tray. The UI draws on the Intel iGPU, never the NVIDIA GPU.

## Getting started

1. Install **PawnIO** from [pawnio.eu](https://pawnio.eu). It's the signed driver that gives the app access to the embedded controller and CPU sensors.
2. Download `NitroFanControl-1.2.3-win64.zip` from the [latest release](https://github.com/UnsignedCoder/nitro-fan-control/releases/latest), unzip it anywhere, and run `NitroFanControl.exe`. It asks for administrator rights, because hardware access needs them.
3. Pick **Custom** and shape the curves, or start from a preset. Changes apply instantly and save automatically.

> [!NOTE]
> The exe isn't code-signed, so Windows SmartScreen may say "Windows protected your PC". Click **More info → Run anyway**. Every release lists the SHA-256 of the zip so you can check it, and you can always [build it yourself](#building-from-source).

> [!IMPORTANT]
> This app is written for the **Acer Nitro AN515-57**. Other Acer Nitro and Predator models may use different embedded-controller registers. Run `NitroFanControl.exe --probe probe.txt` first (read-only) and compare it with the [register map](#how-it-works). If it doesn't match, [open an issue](https://github.com/UnsignedCoder/nitro-fan-control/issues/new/choose) with the probe output.

## How it works

```mermaid
flowchart LR
    S["Sensors<br/>Intel MSR · EC · NVML"] --> C["Fan controller<br/>(own thread, every 250-5000 ms)"]
    C -->|"curve + hysteresis<br/>+ ramp + safety"| EC["Embedded controller<br/>via PawnIO"]
    EC -->|RPM| C
    C -->|snapshot| UI["Dashboard<br/>(Dear ImGui / D3D11)"]
    UI -->|settings| C
```

The AN515-57's embedded controller ignores every fan write unless the "NitroSense mode" bit is set in register `0x03`. That's why most generic NBFC configs silently do nothing on this laptop. The register map comes from [nbfc-linux #65](https://github.com/nbfc-linux/nbfc-linux/issues/65) and was verified with `--probe`:

| Register | Meaning |
|---|---|
| `0x03` | Unlock: bit `0x10` enables manual fan writes. The other bits (battery-health mode) are preserved. |
| `0x22` / `0x21` | CPU / GPU fan mode: `04`/`10` auto · `08`/`20` max · `0C`/`30` manual |
| `0x37` / `0x3A` | CPU / GPU fan duty, 0–100 % |
| `0x13–14` / `0x15–16` | CPU / GPU fan RPM (16-bit, little-endian) |
| `0x10` | CoolBoost |
| `0xA7` / `0x32` | The EC's own CPU / GPU temperature |

Every tick the controller does the following:

1. Reads the sensors, falling back to the EC's readings if the precise source fails.
2. Evaluates each curve with hysteresis, then applies the ramp limits and safety overrides.
3. Writes the duty to the EC.
4. Re-checks the unlock and mode registers.

## Command line

| Argument | What it does |
|---|---|
| `--probe <file>` | Read-only hardware report: all 256 EC registers, the decoded fan registers, and every temperature source side by side. Never writes. |
| `--minimized` | Start hidden in the tray. The Start with Windows task uses this. |
| `--show` | Bring the running instance up from the tray, the same as the NitroSense key. Handy for a shortcut or a macro. |
| `--hide` | Send the running instance to the tray. |
| `--quit` | Ask the running instance to exit. The fans go back to Acer auto. |

Settings live in `%APPDATA%\NitroFanControl\settings.ini` and the log in `NitroFanControl.log` next to it. Both are plain text.

## Building from source

Requirements: Windows 10/11 x64 and **Visual Studio 2022 or newer Build Tools** with the C++ workload. The build uses VS's bundled CMake and Ninja.

```powershell
git clone https://github.com/UnsignedCoder/nitro-fan-control.git
cd nitro-fan-control
powershell -ExecutionPolicy Bypass -File Build.ps1            # -> Build\Release\NitroFanControl.exe
```

Everything else is vendored and pinned under `ThirdParty/`: Dear ImGui 1.93.1, ImPlot 1.1, and the PawnIO modules 0.2.12, which are embedded into the exe. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

```
Source/
├─ Public|Private/Core          logging, delegates, entry point
├─ Public|Private/Hardware      PawnIO session, ACPI EC protocol, AN515-57 register map
├─ Public|Private/Sensors       Intel MSR, NVIDIA NVML and EC temperature sources
├─ Public|Private/FanControl    curves and the control loop
├─ Public|Private/Config        settings and user presets
├─ Public|Private/Diagnostics   --probe
├─ Public|Private/Input         NitroSense key listener
└─ Public|Private/UI            window, tray, theme, dashboard, intro animation
```

## FAQ

<details>
<summary><b>"Cannot open the PawnIO device (error 2)"</b></summary>

The PawnIO driver files are on your PC but its device is missing. This usually happens after uninstalling another tool that bundled PawnIO, such as FanControl. Reinstall PawnIO from [pawnio.eu](https://pawnio.eu).
</details>

<details>
<summary><b>The fans keep going back to Acer's mode</b></summary>

Acer's NitroSense service (`PSSvc`) can reset the fan mode. The app re-applies your settings within a tick and shows a <i>NitroSense service running</i> chip. Click <b>Stop it</b> to stop the service until the next reboot.
</details>

<details>
<summary><b>It says "CPU thermal throttling" and the CPU fan stays at 100 %</b></summary>

That's the CPU's own throttle flag. Acer programs a TCC offset, so this i7-11800H starts throttling at 92 °C instead of 100 °C. While it's set, the CPU fan runs flat out (the GPU fan keeps its own mode unless the GPU throttles too), which is exactly what NitroSense doesn't do. You can turn this off in <b>Tuning → Max fans while throttling</b>.
</details>

<details>
<summary><b>Is it safe?</b></summary>

The app never writes anything except the fan registers listed above, and it restores them on exit. Hardware access goes through PawnIO, a Microsoft-signed, open-source driver that only runs signed modules, not the WinRing0 driver older tools use, which Windows blocks as vulnerable. See [SECURITY.md](SECURITY.md).
</details>

## Credits

- The AN515-57 register research by **ltsdw**, **kensad-ops**, **FosRexx** and others in [nbfc-linux #65](https://github.com/nbfc-linux/nbfc-linux/issues/65).
- [PawnIO](https://github.com/namazso/PawnIO) by namazso, [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut, [ImPlot](https://github.com/epezent/implot) by Evan Pezent.

## License

Copyright (c) 2026 Unsigned Hub. Licensed under the [MIT License](LICENSE). Third-party components keep their own licenses ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

Not affiliated with Acer. "Nitro" and "NitroSense" are trademarks of Acer Inc.
