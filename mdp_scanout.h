#pragma once
/*
 * mdp_scanout.h - Qualcomm SM8550 MDSS/MDP Zero-Copy Direct Scanout Engine
 * Target: Xiaomi Pad 6S Pro (sheng) dual-DSI N81A panel (3048x2032 @ 120/144 Hz).
 * Programs MDP SSPP VIG0/VIG1 source address + CTL_FLUSH directly from WDDM
 * primary allocation physical/IOVA addresses with zero CPU framebuffer copy.
 */
#include <stdint.h>

#define MDP_BASE_PA             0x0AE01000ULL
#define MDP_SIZE                0x0008F000U
#define DISP_CC_BASE_PA         0x0AF00000ULL
#define DISP_CC_SIZE            0x00020000U

/* SM8550 DPU v9.0 (MDSS_MDP) verified register offsets (mainline dpu_9_0_sm8550.h / dpu_hw_ctl.c) */
#define DPU_CTL0_OFFSET         0x00015000U
#define DPU_CTL_STRIDE          0x00001000U
#define DPU_CTL_COUNT           6U
#define DPU_CTL_FLUSH           0x0018U
#define DPU_CTL_START           0x001CU
#define DPU_CTL_INTF_ACTIVE     0x00F4U
#define DPU_CTL_FETCH_PIPE_ACT  0x00FCU

#define DPU_SSPP_VIG0_OFFSET    0x00004000U
#define DPU_SSPP_VIG1_OFFSET    0x00006000U
#define DPU_SSPP_DMA0_OFFSET    0x00024000U
#define DPU_SSPP_STRIDE         0x00002000U
#define DPU_SSPP_SRC0_ADDR          0x0014U
#define DPU_SSPP_SRC_YSTRIDE0       0x0024U
#define DPU_SSPP_SRC_FORMAT         0x0030U
#define DPU_SSPP_SRC_UNPACK_PATTERN 0x0034U /* Mainline dpu_hw_sspp.c:32 SSPP_SRC_UNPACK_PATTERN */

/* Mainline dpu_hw_sspp.c:304 + mdp_kms.h: C0_G_Y=0, C1_B_Cb=1, C2_R_Cr=2, C3_ALPHA=3.
 * Little-endian BGRA/BGRX bytes [B,G,R,A] -> (3<<24)|(2<<16)|(0<<8)|(1<<0) = 0x03020001
 * Little-endian RGBA/RGBX bytes [R,G,B,A] -> (3<<24)|(1<<16)|(0<<8)|(2<<0) = 0x03010002 */
#define DPU_SSPP_UNPACK_BGRA        0x03020001U
#define DPU_SSPP_UNPACK_RGBA        0x03010002U

#define DPU_INTF1_OFFSET        0x00035000U
#define DPU_INTF2_OFFSET        0x00036000U
#define DPU_INTF_FRAME_CNT      0x00ACU

/* CTL_FLUSH bits (mainline dpu_hw_ctl.c): VIG0..3 = bits 0,1,2,18; DMA0..3 = bits 11,12,24,25 */
#define DPU_FLUSH_VIG0          (1U << 0)
#define DPU_FLUSH_VIG1          (1U << 1)
#define DPU_FLUSH_VIG2          (1U << 2)
#define DPU_FLUSH_VIG3          (1U << 18)
#define DPU_FLUSH_DMA0          (1U << 11)
#define DPU_FLUSH_DMA1          (1U << 12)
#define DPU_FLUSH_DMA2          (1U << 24)
#define DPU_FLUSH_DMA3          (1U << 25)
#define DPU_FLUSH_DUAL_VIG      (DPU_FLUSH_VIG0 | DPU_FLUSH_VIG1)

/* Format bits for linear XRGB8888 / ARGB8888 vs UBWC 4.0 compressed */
#define DPU_FMT_UBWC_ENABLE     (1U << 19)

typedef struct mdp_direct_flip {
    uint64_t surface_pa;
    uint32_t width;
    uint32_t height;
    uint32_t stride_bytes;
    uint32_t ubwc_enabled;
    uint32_t flip_seq;
} mdp_direct_flip_t;

static inline uint32_t mdp_compute_dual_dsi_right_offset(uint32_t width, uint32_t bpp) {
    /* Dual-DSI split: VIG0 scans left half [0..width/2), VIG1 scans right half [width/2..width) */
    return (width / 2U) * bpp;
}

static inline uint32_t mdp_sspp_unpack_for_format(uint32_t d3d_format, uint32_t orig_bgra_unpack) {
    /* D3DDDIFMT_A2B10G10R10 (31), A8B8G8R8 (32), X8B8G8R8 (33): RGBA in memory -> swap R(2) and B(1) */
    if (d3d_format == 31U || d3d_format == 32U || d3d_format == 33U) {
        return DPU_SSPP_UNPACK_RGBA;
    }
    return (orig_bgra_unpack != 0U) ? orig_bgra_unpack : DPU_SSPP_UNPACK_BGRA;
}
