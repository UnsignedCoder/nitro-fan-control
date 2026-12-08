# Contributing

Thanks for helping! A few ground rules keep this safe for everyone's hardware.

1. **Probe first.** For anything touching the EC, attach `NitroFanControl.exe --probe probe.txt` output from the machine you tested on. The probe is read-only.
2. **Never write blind.** New registers need a source (an issue, a datasheet, a dump that shows the behavior) and must be restored on exit.
3. **Code style.**
   - C++20, MSVC, `/W4` clean.
   - Project types use the `NFC_` prefix (`FNFC_`, `ENFC_`, `INFC_`). Code is organized by feature under `Source/Public` and `Source/Private`.
   - Every class, function and member gets a doc comment.
   - Use guard clauses, and log through the `NFC_LOG` categories.
4. **Build:** `powershell -ExecutionPolicy Bypass -File Build.ps1`.

Supporting another laptop model is very welcome. Open a feature request with a probe dump.
