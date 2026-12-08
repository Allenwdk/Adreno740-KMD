# NOTICE - uke-woa-adreno732

This repository is licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)**.
See [`LICENSE`](LICENSE) for the full text. It is maintained separately from the MIT-licensed
[`MuxYang/uke-woa-repository`](https://github.com/MuxYang/uke-woa-repository) so the license
boundary remains explicit and upstream git history is preserved.

## Provenance

- **Upstream base**: [`SharkyWoA/Adreno740-KMD`](https://github.com/SharkyWoA/Adreno740-KMD) (`AGPL-3.0-or-later`)
  - Adreno 740 (SM8550) WDDM 2.7 kernel-mode display and 3D driver.
- **Uke adaptation**: [`Allenwdk/Adreno740-KMD`](https://github.com/Allenwdk/Adreno740-KMD) (`feat/uke-adreno732`, `v2.17.2.11`, `AGPL-3.0-or-later`)
  - SM7675 / Adreno 732 (`ADRENO_TARGET_UKE`) adaptation, DPU DMA0 zero-copy scanout, hardware vblank IRQ (`GSI 0x73`),
    WDDM `BRIGHTNESS_2` bridge to `uke-backlight`, DP Alt-Mode HBR3, event-driven waits, and preemption serialization.
  - Waves 1–5 integrate display and preemption improvements, Node 0 `TELM` for Task Manager GPU utilization, DCVS wake boost and active floor at OPP2 (500 MHz), and `EX_RUNDOWN_REF`-protected teardown.
- **MSVC ARM64 WDK build & SMC skip overrides**: contributed via `MuxYang/uke-woa-repository#10` (`wangmxy-design` / `wyh`, `AGPL-3.0-or-later`)
  - The Windows MSVC/WDK build script (`scripts/build_kmd_arm64.ps1`) assembles an embedded ARMASM equivalent of the LLVM SMCCC entry. Both implementations include Windows ARM64 unwind metadata.
  - The `Parameters\SmcSkipFid` and `Parameters\SmcSkipFid2` overrides are disabled by default and accept only `0x42002801` (`GPU_INIT_REGS`) and `0x42000C1B` (`CP_SMMU_APERTURE`).

## Not distributed

Qualcomm proprietary firmware images (`gen71100_gmu.bin`, `gen71100_sqe.fw`, `gen71100_zap.mbn`)
and user-mode 3D UMD binaries are not distributed in this source repository. Extract firmware from
your own device and build/stage the companion AGPL-3.0-or-later SharkyWoA UMD stack separately.
