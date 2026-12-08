# Third-party notices

Nitro Fan Control is MIT-licensed (see [LICENSE](LICENSE)). It includes the components below, each under its own license.

| Component | Version | License | Where | Upstream |
|---|---|---|---|---|
| Dear ImGui | 1.93.1 | MIT | `ThirdParty/imgui` (source, compiled in) | https://github.com/ocornut/imgui |
| ImPlot | 1.1 | MIT | `ThirdParty/implot` (source, compiled in) | https://github.com/epezent/implot |
| PawnIO modules `LpcACPIEC.bin`, `IntelMSR.bin` | 0.2.12 | LGPL-2.1-or-later | `ThirdParty/PawnIOModules` (unmodified signed binaries, embedded as resources) | https://github.com/namazso/PawnIO.Modules |

The full license texts ship next to each component: `ThirdParty/imgui/LICENSE.txt`, `ThirdParty/implot/LICENSE` and `ThirdParty/PawnIOModules/COPYING`.

The PawnIO modules are distributed unmodified, exactly as published in the upstream signed release. Their source is available at the upstream link. The PawnIO **driver** is not distributed with this app. Install it from https://pawnio.eu.

System components loaded at runtime, not distributed: Direct3D 11, DXGI, DWM, and NVIDIA's `nvml.dll`. NVML is only used when the NVML GPU sensor is selected, and only loaded from System32.
