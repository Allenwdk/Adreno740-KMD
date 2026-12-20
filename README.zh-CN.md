# Adreno740-KMD

[English](README.md) | 中文

> [!CAUTION]
> **分发声明：请勿将本项目及其发布文件发布或转载至酷安，严禁使用任何中国的网盘进行分发。**

高通 Adreno 740（SM8550）Windows 11 ARM64 WDDM 2.7 内核态显示与 3D 驱动（`Adreno740.sys`）。

## 主要功能

- WDDM 2.7 VidMm（`dxgmms2`）显存托管、按需分配与分页驱逐
- 4-Ring 硬件抢占、每进程 SMMU TTBR0 隔离与 GMU HFI 调频
- DPU 9.0 零拷贝扫描输出、4 层 MPO3、60/120/144 Hz DFPS、QSEED4 缩放、屏幕旋转及 USB-C DisplayPort 外接显示（最高 4K60）
- 与 `QcomIris` 的内核态 DMA-BUF 零拷贝视频直通

作为子模块集成于 [SharkyWoA-sheng](https://github.com/SharkyWoA/SharkyWoA-sheng)。

## 许可证

本项目采用 **GNU Affero General Public License v3.0 或更高版本（`AGPL-3.0-or-later`）** 开源，详见 [LICENSE](LICENSE)。
