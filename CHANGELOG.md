# Changelog

## 1.2.3 (2026-12-10)

- **Fix: a hot CPU no longer maxes the GPU fan (and the other way round).** The critical-temperature safety now works per chip, like throttling: when the CPU reaches the limit, only the CPU fan goes to 100 %. Before, it maxed both fans. Because the default limit (92 °C) is also where this CPU starts throttling, every CPU throttle maxed the GPU fan too.
- The critical-temperature override is now held for 15 s, like the throttling one, so the safety message no longer flips back and forth every second near the limit.
- Only a lost temperature sensor still maxes both fans.

## 1.2.2 (2026-12-10)

- **Steadier fans: the CPU curve now follows the average core temperature.** Before, it followed the hottest core, which jumps 10 °C or more on short bursts and made the fans surge up and down. The big CPU number on the dashboard is now the core average too.
- The hottest-core peak is still shown on the CPU card ("peak") and still triggers the critical-temperature safety, so averaging never hides a hot spot. Throttle detection is unchanged.

## 1.2.1 (2026-12-10)

- **Fix: throttling now maxes only the fan of the chip that throttles.** When the CPU throttles, only the CPU fan goes to 100 %, and the same for the GPU. Before, either one maxed both fans. Critical temperature and lost sensors still max both fans.
- The status chip, fan cards, tray tooltip and notifications now say which fan the safety override is driving.

## 1.2.0 (2026-12-10)

- **Separate mode per fan.** The CPU and GPU fans can now each be on Auto, Custom or Max, like in NitroSense. For example, keep the CPU fan on your curve and pin the GPU fan at Max. The switch is next to "Follows" in the curve editor and applies to the fan tab you have open.
- The big Auto / Custom / Max switch at the top still sets both fans at once. When the fans are in different modes, it shows no selection and the status chip lists each fan's mode.
- A fan left on Auto stays fully on Acer's curve, including CoolBoost, while the other fan is driven by the app.
- The tray menu entries are now labelled "Both fans", and the tray tooltip shows each fan's mode.
- Settings from 1.0 and 1.1 carry over: the old single mode is applied to both fans.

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
