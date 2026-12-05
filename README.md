# Adreno740-KMD

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

Native WDDM 2.7 Kernel-Mode Display and 3D Driver (`Adreno740.sys`, v2.13.4-v278) for Qualcomm Adreno 740 (`GEN7_2_1`, SM8550 / Kailua) on Windows 11 ARM64 (Xiaomi Pad 6S Pro 12.4 `sheng`).

## Architecture & Current Implementation

- **WDDM 2.7 Display & 3D Miniport** (`src/ddi.c`, `src/disp.c`, `src/eng.c`, `Adreno740.inf`):
  - Zero-copy Qualcomm DPU9 / MDP direct scanout (`3048×2032 @ 120/144 Hz`, dual-DSI VIG0 + VIG1, MPO3 planes, dynamic RAM `CommitLimit`)
  - USB-C DisplayPort Alt-Mode (`src/dp.c`, `src/dp.h`, PS5169 mux + DP audio)
- **Adreno 740 Hardware Submission & Preemption** (`src/hw.c`, `src/a740_sched.c`, `a740_pm4.h`, `src/smc_arm64.S`):
  - GMU / SQE / ZAP firmware boot, GMU devfreq DCVS, and IFPC
  - 4-ring hardware preemption (`0 -> 2 -> 1+IB1 -> 2` self-tested at boot)
  - Mainline-aligned `a7xx_submit()` CP synchronization (`SYNC|BR` / `SYNC|BOTH`) and BV/IB1-tail crash telemetry
- **Per-Device TTBR0 GpuMmu & MSM DRM Escape ABI** (`src/msm.c`, `src/adreno740_escape.h`, `src/msm_drm_k.h`, `src/msm_validate.h`):
  - Split TTBR0/TTBR1 3-level 4 KiB KGSL-SMMU page tables per device
  - Per-submitqueue `LastFence` tracking and strict contiguous timeline semaphore (`drm_syncobj`) retirement
  - Zero-copy WDDM shared-surface BO import/export for DWM, DXGI, Turnip Vulkan, DXVK D3D11, and vkd3d-proton D3D12

## Repository Integration

Linked into [`SharkyWoA/SharkyWoA-sheng`](https://github.com/SharkyWoA/SharkyWoA-sheng) as a git submodule at `drivers/adreno740/kmd`:

- [`SharkyWoA/Adreno740-KMD`](https://github.com/SharkyWoA/Adreno740-KMD) — WDDM 2.7 Kernel-Mode Driver (`kmd`)
- [`SharkyWoA/Adreno740-UMD-Mesa`](https://github.com/SharkyWoA/Adreno740-UMD-Mesa) — Mesa 27.0 Turnip Vulkan 1.4 & Zink OpenGL 4.6 ICD (`umd/mesa_overlay`)
- [`SharkyWoA/Adreno740-D3D11-DXVK`](https://github.com/SharkyWoA/Adreno740-D3D11-DXVK) — Pure-DXVK WDDM D3D11 UMD bridge (`umd/d3d11`)
- [`SharkyWoA/Adreno740-D3D12-VKD3D`](https://github.com/SharkyWoA/Adreno740-D3D12-VKD3D) — Clean-room WDDM D3D12 <-> vkd3d-proton UMD bridge (`umd/d3d12`)

## Building

From [`SharkyWoA/SharkyWoA-sheng`](https://github.com/SharkyWoA/SharkyWoA-sheng) (with submodules initialized):

```bash
bash drivers/adreno740/scripts/build_kmd_local.sh
```

## License

This project is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either **version 3** of the License, or (at your option) any later version (`AGPL-3.0-or-later`).

This program is distributed in the hope that it will be useful, but **WITHOUT ANY WARRANTY**; without even the implied warranty of **MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE**. See the [LICENSE](LICENSE) file for the full GNU Affero General Public License v3.0 text.
