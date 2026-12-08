# Security policy

Nitro Fan Control runs as administrator and talks to hardware through a kernel driver, so security reports are taken seriously.

## Reporting a vulnerability

Please **don't open a public issue**. Report it privately through
[GitHub security advisories](https://github.com/UnsignedCoder/nitro-fan-control/security/advisories/new).
Include the version, what you found, and how to reproduce it. You'll get a reply within a week.

## Supported versions

Only the latest release gets security fixes.

## Design notes

- Hardware access goes through [PawnIO](https://pawnio.eu), a Microsoft-signed, open-source driver that only runs signed modules. The app ships two unmodified upstream modules: ACPI EC port I/O (ports `0x62`/`0x66` only) and Intel MSR access. It never uses WinRing0, which Windows blocks as a known-vulnerable driver.
- The exe only loads DLLs from System32 (`SetDefaultDllDirectories` and `/DEPENDENTLOADFLAG:0x800`). It is built with CFG, CET shadow stack compatibility, ASLR and DEP.
- The one window message accepted from non-elevated processes is "quit". Its only effect is handing the fans back to Acer's automatic control.
