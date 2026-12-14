# Adreno740-KMD

English | [中文](README.zh-CN.md)

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

WDDM 2.7 kernel-mode display and 3D driver (`Adreno740.sys`) for Qualcomm Adreno 740 (SM8550).

## Features

- WDDM 2.7 VidMm (`dxgmms2`) BO residency, lazy allocation, and eviction
- 4-ring GPU hardware preemption, per-device SMMU TTBR0 isolation, and GMU HFI DVFS
- DPU 9.0 zero-copy scanout, 4-plane MPO3, 60/120/144 Hz DFPS, QSEED4 scaling, rotation, and USB-C DisplayPort Alt-Mode (up to 4K60)
- Kernel DMA-BUF video interop with `QcomIris`

Built as part of [SharkyWoA-sheng](https://github.com/SharkyWoA/SharkyWoA-sheng).

## License

Licensed under the **GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`)**. See [LICENSE](LICENSE).
