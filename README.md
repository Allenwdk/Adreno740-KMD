# uke-woa-adreno732

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

Native WDDM 2.7 Kernel-Mode Display and 3D Driver (`Adreno732.sys`, `v2.19.4.8`) for Qualcomm Adreno 732 (`SM7675` / Cliffs) on Windows 11 ARM64 (Xiaomi Pad 7 `uke`).

This **AGPL-3.0-or-later** driver builds on [SharkyWoA/Adreno740-KMD v2.19.4.0 (`b57eab7`)](https://github.com/SharkyWoA/Adreno740-KMD/commit/b57eab7). It lives separately from the [Uke platform drivers](https://github.com/MuxYang/uke-woa-repository) (MIT) and [UEFI](https://github.com/MuxYang/Mu-Silicium-uke) (BSD-2-Clause-Patent).

## Highlights

- **Display** (`Adreno732.inf`, `ACPI\QCOM0732` / `ACPI\UKE0732`)
  - The internal panel supports 3200×2136 at 60 and 120 Hz, rotation, split-pipe QSEED4 scaling and hardware VBlank with software fallback. DXGI exposes BGRA and RGBA modes with and without alpha.
  - CPU scanout uses double buffering with identity-mapped MDSS. If an overlay cannot scan out directly, the driver selects an opaque full-screen primary or keeps the previous image. Buffer reuse follows hardware latch confirmation with refresh-aware waits.
  - The `BRIGHTNESS_2` backlight bridge and USB-C DisplayPort AUX requests use bounded waits and cancel on teardown.
- **Adreno 732** (`0x43030B00`)
  - The driver caches GMU, SQE and ZAP firmware before hibernation, quiesces GPU and DP work in D3, then restores MDSS, GPU state and VBlank delivery on resume.
  - Four rings support bin-boundary preemption. GPU fences and GMU busy cycles drive per-process runtime estimates in Task Manager.
  - VidMm paging tracks `VM_BIND` mappings across eviction and restore. DMA-BUF imports pin their backing pages and use matching cache attributes for Iris.

## Building on Windows (MSVC ARM64 + WDK 10.0.26100)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out
```

For local test signing, append `-Sign -CertThumbprint <SHA1>`. The script embeds the `2.19.4.8` version resource from [`src/adreno732.rc`](src/adreno732.rc). Linux LLVM cross-builds use [`build_uke_gpu_pack.py`](https://github.com/Allenwdk/SharkyWoA-uke/blob/main/scripts/build_uke_gpu_pack.py).

## Runtime Prerequisites (Not Distributed Here)

1. **ACPI / UEFI** — [`MuxYang/Mu-Silicium-uke`](https://github.com/MuxYang/Mu-Silicium-uke) exposes `GPU0` and the DPU VBlank interrupt (`GSI 0x73`).
2. **Firmware** — Extract `gen71100_gmu.bin`, `gen71100_sqe.fw` and `gen71100_zap.mbn` from the stock Xiaomi Pad 7 image and place them in `%SystemRoot%\System32\drivers\adreno732\`.
3. **Recommended UMD stack** — Install matching ARM64X and x86 builds. The `adreno740_*` filenames in the INF are intentional.
   - [`Allenwdk/Adreno740-UMD-Mesa`](https://github.com/Allenwdk/Adreno740-UMD-Mesa) with `apply_uke.py` for Turnip Vulkan, Zink (default OpenGL) and native Freedreno.
   - [`Allenwdk/Adreno740-D3D11-DXVK`](https://github.com/Allenwdk/Adreno740-D3D11-DXVK) for D3D11 and [`Allenwdk/Adreno740-D3D12-VKD3D`](https://github.com/Allenwdk/Adreno740-D3D12-VKD3D) for D3D12.
4. **Optional platform drivers**
   - [`uke-wpss`](https://github.com/MuxYang/uke-woa-repository/tree/main/drivers/uke-wpss) shares `\KernelObjects\UkePasImage` with the GPU driver to serialize WPSS and ZAP firmware calls.
   - [`uke-soc-arb`](https://github.com/MuxYang/uke-woa-repository/tree/main/drivers/uke-soc-arb) coordinates RSC drv-2 power votes. The GPU driver falls back to direct votes only when the arbiter interface is absent.

## Optional Service Parameters

Set these `REG_DWORD` values under `HKLM\SYSTEM\CurrentControlSet\Services\Adreno732\Parameters`.

- `PanelStretchFill` defaults to `0` for aspect-preserving scaling. Set `1` to fill the panel. `WideQseedEnabled` defaults to `1` for dual-pipe scaling.
- `DisableHw3D` defaults to `0` for hardware acceleration.
- `SmcSkipFid` and `SmcSkipFid2` default to `0`. Each accepts `0x42002801` (`GPU_INIT_REGS`) or `0x42000C1B` (`CP_SMMU_APERTURE`). PAS calls always run. With no aperture override, Uke also accepts SMCCC `NOT_SUPPORTED` with `r1=0` in either 32-bit or sign-extended form.

## Provenance & License

See [`NOTICE.md`](NOTICE.md) for the full upstream chain and contributor record.

This project is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either **version 3** of the License, or (at your option) any later version (`AGPL-3.0-or-later`). See [`LICENSE`](LICENSE) for the full license text.
