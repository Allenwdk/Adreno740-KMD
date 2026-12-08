# Adreno 732 (SM7675 / uke) — build, install and verify

This is the Pad 7 bring-up of the Adreno740 WDDM 2.7 KMD. It produces a working
display + 3D driver on the Xiaomi Pad 7 (SM7675, Adreno 732) under Windows 11 ARM64.

Everything below is required: a partial setup does not boot the GPU.

## 1. Prerequisites

| Item | Requirement |
|---|---|
| Host | Windows with Visual Studio 2022+ including `Microsoft.VisualStudio.Component.VC.Tools.ARM64` |
| WDK | Windows Driver Kit `10.0.26100.0` (headers + ARM64 kernel libs) |
| Target | Xiaomi Pad 7 (`uke`), Windows 11 ARM64, boot image with the `QCOM0732` GPU0 ACPI node |
| Signing | Test signing enabled, or a certificate you trust on the device |
| Firmware | Extracted from your own device (section 3) — never redistributed here |

The GPU only appears if the boot image exposes the ACPI node:
`ACPI\QCOM0732\0`. Without it the driver never loads, no matter how it is built.

## 2. Build

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out
```

With a test certificate already in the local store:

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_kmd_arm64.ps1 -OutDir out -Sign -CertThumbprint <SHA1>
```

Output: `out/Adreno732.sys` (plus `ext.map` and the object files).

Important: `src/smc_arm64.S` is GNU syntax and is **not** used. `armasm64` cannot
assemble it, and a missing/no-op SMC makes every `ScmCall64()` look like a failure,
which is exactly what blocks 3D bring-up. The script emits the ARMASM form of the
SMCCC call and links it instead.

## 3. Firmware

Three blobs are needed. They come from the device's own firmware partition; they are
Qualcomm binaries and are not distributed in this repository.

```
C:\Windows\System32\drivers\adreno732\gen71100_gmu.bin
C:\Windows\System32\drivers\adreno732\gen71100_sqe.fw
C:\Windows\System32\drivers\adreno732\gen71100_zap.mbn
```

`C:\Users\Public\` is used as a fallback lookup path for the same three names.

Missing `gen71100_sqe.fw` takes the GPU down with `goto fail` during SQE boot;
missing `gmu.bin` or `zap.mbn` fails GMU / ZAP authentication earlier.

## 4. Service parameters

Create `HKLM\SYSTEM\CurrentControlSet\Services\Adreno732\Parameters` and set:

| Value | Type | Data | Meaning |
|---|---|---|---|
| `DisableHw3D` | DWORD | `0` | Enable 3D initialization |
| `HwStopAt` | DWORD | `0` | Do not stop at a breadcrumb checkpoint |
| `SmcSkipFid` | DWORD | `0x42002801` | Skip the unimplemented `GPU_INIT_REGS` SMC call |
| `SmcSkipFid2` | DWORD | `0` | Second skip slot (unused on uke) |

`SmcSkipFid` is not optional. On SM7675 the platform SMC does not implement
`0x42002801`; without the skip, bring-up fails at the HFI stage.

Also make sure the device node allows the driver to load:

```
HKLM\SYSTEM\CurrentControlSet\Enum\ACPI\QCOM0732\0 -> ConfigFlags = 0
```

## 5. Install

The running display driver cannot be overwritten in place. Either install the package
with `pnputil`, or replace the image while booted into a configuration where the
driver is not running:

```
copy out\Adreno732.sys C:\Windows\System32\drivers\Adreno732.sys
```

Service: `Adreno732`, start type on demand (`Start=3`), image
`\SystemRoot\system32\DRIVERS\Adreno732.sys`.

## 6. Verify

Driver log: `C:\Users\Public\adreno732.log`. A healthy bring-up contains:

```
hw: PAS_INIT_IMAGE(13) r0=0 r1=0
hw: PAS_MEM_SETUP(13) r0=0 r1=0
hw: PAS_AUTH_RESET(13) r0=0 r1=0 => AUTH_OK
hw: Adreno 732 READY (CHIP_ID=43030b00 CB0(split-TTBR0/TTBR1)+CB2+GMU+SQE+ZAP hw_rings=4 preempt=on ...)
disp: ZERO-COPY MDP direct flip #N ...
```

Breadcrumb trace (when enabled) lands in `C:\Windows\Temp\uke_bc.log`; the final
`98.HwStart.fail` marker sits on the shared `fail:` exit and is also printed on the
success path, so it is not a failure indicator by itself.

Quick smoke test: run any D3D11 content and confirm frames advance; the GMU devfreq
line reports real load, e.g. `devfreq simple_ondemand busy=66% Tgpu=48C -> opp=8 (950MHz)`.

## 7. Known limitations

- Task Manager reports 0% GPU utilization and 0 MB dedicated memory. Submission goes
  over the MSM escape channel straight to the CP ring, so dxgkrnl never accumulates
  per-node running time. Use the GMU power counter above for real load.
- Per-process GPU memory accounting is not exposed to WDDM.
- The 3D path is validated on SM7675 / Adreno 732 only. Adreno 740 (SM8550) uses the
  same driver with `ADRENO_TARGET_UKE` disabled.
