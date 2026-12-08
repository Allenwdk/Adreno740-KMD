# uke-woa-adreno732

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

Native WDDM 2.7 Kernel-Mode Display and 3D Driver (`Adreno732.sys`, `v2.17.1.9+`) for Qualcomm Adreno 732 (`SM7675` / Cliffs) on Windows 11 ARM64 (Xiaomi Pad 7 `uke`).

This repository is the dedicated **`AGPL-3.0-or-later`** companion GPU repository for [`MuxYang/uke-woa-repository`](https://github.com/MuxYang/uke-woa-repository) (MIT) and [`MuxYang/Mu-Silicium-uke`](https://github.com/MuxYang/Mu-Silicium-uke) (`BSD-2-Clause-Patent`). Keeping it in a separate fork preserves upstream git history for rebasing against [`SharkyWoA/Adreno740-KMD`](https://github.com/SharkyWoA/Adreno740-KMD) and [`Allenwdk/Adreno740-KMD`](https://github.com/Allenwdk/Adreno740-KMD) without introducing AGPL code into the MIT platform driver tree.

## Highlights

- **WDDM 2.7 Display & 3D Miniport** (`Adreno732.inf`, `ACPI\QCOM0732` / `ACPI\UKE0732`):
  - Zero-copy Qualcomm DPU9 / MDP direct scanout (`3200×2136 @ 120 Hz`), WDDM 2.7 rotation (`0/90/180/270` + SmoothRotation), and DPU hardware vblank IRQ (`GSI 0x73`, with software fallback).
  - WDDM `BRIGHTNESS_2` bridge to `\DosDevices\UkeBacklight` (`uke-backlight` in `uke-woa-repository`) with bounded D3 power-transition handling.
  - USB-C DisplayPort Alt-Mode HBR3 integration (paired with `uke-battery` + `uke-usb-phy`).
- **Adreno 732 (`0x43030B00`) Hardware Submission & Preemption**:
  - GMU / SQE / ZAP (`gen71100_gmu.bin`, `gen71100_sqe.fw`, `gen71100_zap.mbn`) bring-up, 4-ring hardware preemption with serialized ownership, per-process TTBR0/TTBR1 KGSL-SMMU page tables, and event-driven DCVS/shrinker/logger.
  - Optional `Parameters\SmcSkipFid` / `Parameters\SmcSkipFid2` DWORD overrides for firmware where specific SIP SMC FIDs (e.g., `0x42002801`) are unimplemented.

## Building on Windows (MSVC ARM64 + WDK 10.0.26100)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out
```

With local test-signing:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out -Sign -CertThumbprint <SHA1>
```

> `scripts/build_kmd_arm64.ps1` automatically translates `src/smc_arm64.S` into `armasm64` syntax so `A740SmcCall` executes real `SMC #0` instructions under MSVC/WDK builds. Linux LLVM cross-builds continue to work with `src/smc_arm64.S` via [`Allenwdk/SharkyWoA-uke`](https://github.com/Allenwdk/SharkyWoA-uke).

## Runtime Prerequisites (Not Distributed Here)

1. **ACPI / UEFI**: Boot image built from [`MuxYang/Mu-Silicium-uke`](https://github.com/MuxYang/Mu-Silicium-uke) exposing `Device (GPU0)` (`ACPI\QCOM0732`, including DPU vblank `GSI 0x73`).
2. **Firmware (user-extracted from stock Xiaomi Pad 7)**:
   Stage under `%SystemRoot%\System32\drivers\adreno732\`:
   - `gen71100_gmu.bin`
   - `gen71100_sqe.fw`
   - `gen71100_zap.mbn`
3. **3D User-Mode Drivers (`AGPL-3.0-or-later`)**:
   `Adreno732.inf` pairs `Adreno732.sys` with the companion SharkyWoA UMD stack:
   - [`SharkyWoA/Adreno740-UMD-Mesa`](https://github.com/SharkyWoA/Adreno740-UMD-Mesa) — Mesa Turnip Vulkan 1.4 & Zink OpenGL 4.6 ICD (`vulkan_freedreno.dll`, `adreno740_ogl.dll`)
   - [`SharkyWoA/Adreno740-D3D11-DXVK`](https://github.com/SharkyWoA/Adreno740-D3D11-DXVK) — WDDM D3D11 UMD (`adreno740_d3d11umd.dll`)
   - [`SharkyWoA/Adreno740-D3D12-VKD3D`](https://github.com/SharkyWoA/Adreno740-D3D12-VKD3D) — WDDM D3D12 UMD (`adreno740_d3d12umd.dll`)
4. **Optional Service Parameters (`HKLM\SYSTEM\CurrentControlSet\Services\Adreno732\Parameters`)**:
   - `DisableHw3D` (`REG_DWORD`, `0` = enable 3D hardware)
   - `SmcSkipFid` (`REG_DWORD`, e.g., `0x42002801` if platform TZ rejects `GPU_INIT_REGS`)
   - `SmcSkipFid2` (`REG_DWORD`, optional second skipped FID)

## Provenance & License

See [`NOTICE.md`](NOTICE.md) for the full upstream chain and contributor record.

This project is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either **version 3** of the License, or (at your option) any later version (`AGPL-3.0-or-later`). See [`LICENSE`](LICENSE) for the full license text.
