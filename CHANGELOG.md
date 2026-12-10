# Changelog

## 1.1.0 (2026-12-10)

- **The NitroSense key opens the app.** Pressing the NitroSense key brings the window up from the tray and to the front, so the key is useful again after uninstalling NitroSense. It's read as a normal keyboard key, so no Acer software is needed.
- **Intro animation** whenever the window comes up: a spinning fan logo with a loading ring that fades into the dashboard. Click or press any key to skip it.
- Both can be turned off under **Tuning → App**.
- New `--show` and `--hide` switches to bring the running app up or send it to the tray, for shortcuts and macros.
- The window now reliably comes to the front when opened from the tray, instead of sometimes appearing behind other apps.

## 1.0.0 (2026-12-08)

First release.

- Live CPU and GPU temperatures and fan RPM for the Acer Nitro AN515-57.
  - CPU comes from Intel MSRs, including the real throttle point (TjMax minus the BIOS's TCC offset).
  - GPU comes from the embedded controller, or from NVIDIA NVML if you pick it.
- Auto / Custom / Max modes, switchable from the app or the tray.
- Draggable fan curve per fan, with Silent, Balanced and Performance presets. Each fan can follow the CPU, the GPU, or whichever is hotter.
- **My presets**: save your whole fan setup (both curves and their sources) under a name, then load, overwrite or delete it.
- Hysteresis, plus separate spin-up and spin-down speeds.
- Safety overrides: both fans go to 100 % on thermal throttling, at the critical temperature, or when sensors fail.
- Re-applies fan control after sleep, or when NitroSense resets it. Detects Acer's NitroSense service and can stop it.
- Hands the fans back to Acer on exit, logoff, shutdown and crashes. Crash recovery restores the saved EC values on the next start.
- Tray icon with temperatures, close to tray, and Start with Windows (elevated logon task that also runs on battery).
- 10-minute history graph.
- `--probe` read-only diagnostic and `--quit`.
