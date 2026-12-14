# uke-woa-adreno732

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

Native WDDM 2.7 Kernel-Mode Display and 3D Driver (`Adreno732.sys`, `v2.19.4.5`) for Qualcomm Adreno 732 (`SM7675` / Cliffs) on Windows 11 ARM64 (Xiaomi Pad 7 `uke`).

This repository is the dedicated **`AGPL-3.0-or-later`** companion GPU repository for [`MuxYang/uke-woa-repository`](https://github.com/MuxYang/uke-woa-repository) (MIT) and [`MuxYang/Mu-Silicium-uke`](https://github.com/MuxYang/Mu-Silicium-uke) (`BSD-2-Clause-Patent`). Keeping it in a separate fork preserves upstream git history for rebasing against [`SharkyWoA/Adreno740-KMD`](https://github.com/SharkyWoA/Adreno740-KMD) and [`Allenwdk/Adreno740-KMD`](https://github.com/Allenwdk/Adreno740-KMD) without introducing AGPL code into the MIT platform driver tree.

## Highlights

- **WDDM 2.7 Display & 3D Miniport** (`Adreno732.inf`, `ACPI\QCOM0732` / `ACPI\UKE0732`):
  - Zero-copy Qualcomm DPU DMA0 wide-bus scanout (`3200×2136 @ 120 Hz`), WDDM 2.7 rotation (`0/90/180/270` + SmoothRotation), and DPU hardware vblank IRQ (`GSI 0x73`, with software fallback).
  - Split VIG0/VIG1 with QSEED4 scales eligible wide primaries. Both pipes use the same source phase and frame boundary. Hardware DFPS supports 60 and 120 Hz on the internal panel.
  - WDDM `BRIGHTNESS_2` bridge to `\DosDevices\UkeBacklight` (`uke-backlight` in `uke-woa-repository`) with bounded D3 power-transition handling.
  - USB-C DisplayPort Alt-Mode HBR3 integration (paired with `uke-battery` + `uke-usb-phy`).
- **Adreno 732 (`0x43030B00`) Hardware Submission & Preemption**:
  - GMU / SQE / ZAP (`gen71100_gmu.bin`, `gen71100_sqe.fw`, `gen71100_zap.mbn`) bring-up, 4-ring hardware preemption with serialized ownership, per-process TTBR0/TTBR1 KGSL-SMMU page tables, and event-driven DCVS/shrinker/logger.
  - Waves 1–5 bring clone and flip timing updates, preemption stabilization, telemetry and log rotation, DCVS hysteresis, and teardown synchronization.
  - Private VidMm shell BOs use per-ring fence tracking. Shared GEM handles and contiguous scanout buffers retain their existing backing. During S4 the kernel rebuilds the display SMMU and restarts the GPU with retained page tables. The driver clears old fence stamps before reopening submission.
  - Idle GEM eviction and restore use a per-buffer event and a two-second wait budget. Teardown waits for all page table changes before returning an IOVA to its address space. Private buffers that never reached a display target leave the current plane commit intact.
  - KGSL tracks each interrupt stall from a fresh controller snapshot. Only sources pending throughout the observation window without an intervening ISR qualify for recovery. The first diagnostic report stays intact until the next runtime start.
  - Node 0 `TELM` tracks work submitted through the Mesa escape path. The driver captures the process's hardware fence at render time and uses the GMU busy counter to account for work completed between markers. A flip, paging request, preemption or power change can interrupt the wait. Each marker covers at most 60 ms, so sparse submissions and competing workloads can still affect the Task Manager estimate.
  - For asynchronous Turnip presentation, escape `0x1009` checks the completed image fence before DXGI Present. The compositor can then sample the image without waiting for later frames on the producer queue. Other shared buffers retain their existing dependencies. On compositor `submit-us` samples, `wsi` counts eligible mappings and `peer` reports time waiting for other rings in microseconds. Run `python3 tests/test_wsi_handoff.py` to check publication, retirement, reset and teardown.
  - On reacquire, `scanout-us dxgi=1` means Turnip observed a newer displayed ID on the same swapchain. The KMD reports `reclaimed=1` only when the owning process and serial match, the post-redirection Ring 0 fence has completed and scanout and submit pins have cleared. `pinned` and `redirect` count blocked samples. Allocation lifetime fences remain intact.
  - On Uke the four rings use Gen7 bin preemption with GMEM preservation and Turnip bin preambles. The boot switch test, normal trigger and STOP rearm all use the same control word (`request=0x341`). A failed self-test retries ring-level preemption (`0x1`) after a reset, then falls back to one ring if that test fails. Runtime GPU recovery also drops bin mode for the rest of this driver load. The startup NOP checks switching and address spaces. Verifying mid-render switches requires a tiled workload.
  - Each `ring0-wait-us` record covers 64 verified switches into Ring 0. Timing runs from the first queued packet while another ring owns the GPU to confirmed Ring 0 ownership. The `missed120`, `missed60` and `missed30` fields count waits exceeding the respective refresh interval. The `inFlight` field counts switches where the source command processor was between its begin and end markers. One switch can serve several submissions.
  - Uke uses OPP2 (500 MHz) for both DCVS wake boost and the active floor. `EX_RUNDOWN_REF` protects in-flight Dxgk synchronization during teardown.

## Building on Windows (MSVC ARM64 + WDK 10.0.26100)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out
```

With local test-signing:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out -Sign -CertThumbprint <SHA1>
```

The script preprocesses its embedded ARMASM template with the SDK's `kxarm64.h` unwind macros and assembles it with `armasm64`. The template and the LLVM implementation in `src/smc_arm64.S` execute `SMC #0` and provide Windows ARM64 unwind records for `A740SmcCall`. The script compiles `src/adreno732.rc` and links the `2.19.4.5` version resource into the driver. Linux LLVM cross-builds use `src/smc_arm64.S` via [`Allenwdk/SharkyWoA-uke`](https://github.com/Allenwdk/SharkyWoA-uke).

### GPU runtime verification

Run `python3 tests/test_telemetry.py` on the build host to exercise the driver routines with simulated GPU interrupts, timers, concurrent submissions and power transitions. Run `clang -std=c11 -Wall -Wextra -Werror -Isrc tests/test_telemetry_host.c -o /tmp/uke-telemetry && /tmp/uke-telemetry` for the counter arithmetic.

On the device, compare the Adreno 3D engine's running-time deltas with the `devfreq simple_ondemand busy=` entries in `C:\Users\Public\adreno732.log` during the same workload. The log samples selected frequency changes. Check the idle desktop, a sustained 3D load and the return to idle. Verify smooth desktop flips and repeat after S4.

## Runtime Prerequisites (Not Distributed Here)

1. **ACPI / UEFI**: Boot image built from [`MuxYang/Mu-Silicium-uke`](https://github.com/MuxYang/Mu-Silicium-uke) exposing `Device (GPU0)` (`ACPI\QCOM0732`, including DPU vblank `GSI 0x73`).
2. **Firmware (user-extracted from stock Xiaomi Pad 7)**:
   Stage under `%SystemRoot%\System32\drivers\adreno732\`:
   - `gen71100_gmu.bin`
   - `gen71100_sqe.fw`
   - `gen71100_zap.mbn`
3. **3D User-Mode Drivers (`AGPL-3.0-or-later`)**:
   `Adreno732.inf` pairs `Adreno732.sys` with the companion SharkyWoA UMD stack:
   - [`Allenwdk/Adreno740-UMD-Mesa`](https://github.com/Allenwdk/Adreno740-UMD-Mesa) with `apply_uke.py` — Turnip Vulkan and the OpenGL dispatcher with Zink and native Freedreno backends for ARM64X and x86
   - [`Allenwdk/Adreno740-D3D11-DXVK`](https://github.com/Allenwdk/Adreno740-D3D11-DXVK) — WDDM D3D11 UMD (`adreno740_d3d11umd.dll`)
   - [`Allenwdk/Adreno740-D3D12-VKD3D`](https://github.com/Allenwdk/Adreno740-D3D12-VKD3D) — WDDM D3D12 UMD (`adreno740_d3d12umd.dll`)
4. **Optional Service Parameters (`HKLM\SYSTEM\CurrentControlSet\Services\Adreno732\Parameters`)**:
   - `PanelStretchFill` (`REG_DWORD`) defaults to `0` for aspect-preserving scaling. Set `1` to fill the panel.
   - `WideQseedEnabled` (`REG_DWORD`) defaults to `1`. Set `0` to disable the two-pipe scaler on the next driver start. An explicit `1` is unnecessary.
   - `DisableHw3D` (`REG_DWORD`, `0` = enable 3D hardware)
   - `SmcSkipFid` and `SmcSkipFid2` are independent `REG_DWORD` overrides, both disabled by default. Either value accepts `0x42002801` (`GPU_INIT_REGS`) or `0x42000C1B` (`CP_SMMU_APERTURE`). Other nonzero values are logged and ignored. The driver reads these values when it loads.
   - With no explicit aperture skip, Uke continues when the real call returns SMCCC `NOT_SUPPORTED` in either 32-bit or sign-extended form with `r1=0`. Other unsuccessful results stop CP bring-up. PAS firmware calls always execute through the real SCM path.

## Runtime settings

Send `TOPAZGPU_NR_PANEL_SCALING` (`0x1008`) with a zero-initialized `struct topazgpu_panel_scaling` from [the escape header](src/adreno740_escape.h). Use `op = 0` to read `stretch_fill` or `op = 1` to set it to 0 or 1. A SET applies to the live display. Set `flags = TOPAZGPU_PANEL_SCALING_F_PERSIST` (1) to save it across restarts. Check both the escape status and the returned error field. Leave `reserved` and unused flags zero.

The OpenGL dispatcher accepts `A740_OGL_ENGINE=zink` (default) or `freedreno`. Per-application choices use the 64-bit registry view of `Software\WinSheng\OpenGL\Apps`. Restart the application to change backends.

## Provenance & License

See [`NOTICE.md`](NOTICE.md) for the full upstream chain and contributor record.

This project is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either **version 3** of the License, or (at your option) any later version (`AGPL-3.0-or-later`). See [`LICENSE`](LICENSE) for the full license text.
