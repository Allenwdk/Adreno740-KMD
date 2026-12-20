/*
 * disp_ubwc.h - Mainline-Aligned SM8550 DPU 9.0 UBWC 4.0 Global Decoder Init,
 *               A740 Layout Calculation/Validation, Error Tracking, and
 *               GPU<->DPU Producer/Recovery Fence Helpers
 *
 * 100% freestanding pure C (zero OS headers, zero CRT, zero float): compiles
 * identically inside Adreno740.sys (WDDM 2.7 ARM64 KMD) and macOS/Linux
 * ASan+UBSan host unit tests (tests/test_disp_ubwc_host.c).
 *
 * Hardware target: Qualcomm SM8550 (sheng / Xiaomi Pad 6S Pro, DPU 9.0, Adreno 740)
 * Reference:
 *   - UniXNU/UniXNU-sheng/package/ShengDpu9Backend.cpp
 *   - UniXNU/UniXNU-sm8550-common/Sm8550Dpu9Catalog.h + Sm8550Dpu9Sync.h
 *   - Linux mainline: drivers/gpu/drm/msm/msm_mdss.c, drivers/soc/qcom/ubwc_config.c,
 *                     drivers/gpu/drm/msm/disp/mdp_format.c, dpu1/dpu_hw_sspp.c
 *   - Mesa Freedreno: src/freedreno/fdl/fd6_layout.c, fd6_format_table.c
 */
#ifndef A740_DISP_UBWC_H
#define A740_DISP_UBWC_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * SM8550 MDSS Top-Level UBWC 4.0 Registers (relative to MDSS_BASE = 0x0AE00000)
 * ========================================================================== */
#define DPU9_MDSS_BASE_PA             0x0AE00000ULL
#define DPU9_MDSS_SIZE                0x00001000U

#define DPU9_MDSS_UBWC_DEC_HW_VER     0x0058U  /* SM8550 reports 0x40030001 (major 0x40) */
#define DPU9_MDSS_UBWC_STATIC         0x0144U  /* Mainline msm_mdss_6x_setup_ubwc() */
#define DPU9_MDSS_UBWC_CTRL_2         0x0150U  /* UBWC version tag (2 = UBWC 4.0) */
#define DPU9_MDSS_UBWC_PRED_MODE      0x0154U  /* Prediction mode (1 = enabled) */

#define DPU9_UBWC_DEFAULT_HBB         16U      /* SM8550 A740_HBB = 16 */
#define DPU9_UBWC_DEFAULT_SWIZZLE     6U       /* Levels 2 & 3 enabled (0x6) */
#define DPU9_UBWC_CTRL2_TAG_4_0       2U       /* ubwc_config.c: ubwc_4_0_hbb16 -> tag 2 */
#define DPU9_UBWC_PRED_MODE_ON        1U
#define DPU9_UBWC_MAX_BYTES           (64U << 20) /* 64 MiB MDSS Stage-1 IOVA slot cap */

/* ============================================================================
 * SM8550 Per-SSPP UBWC 4.0 Register Offsets & Bitfields (dpu_hw_sspp.c)
 * ========================================================================== */
#define DPU9_SSPP_SRC_IMG_SIZE_OFF    0x004U   /* Full surface (surf_h << 16) | surf_w */
#define DPU9_SSPP_UBWC_STATIC_CTRL    0x044U   /* BIT(30) for UBWC 4.0 RGB, 0 for linear */
#define DPU9_SSPP_FETCH_CONFIG        0x048U   /* 0x87 | ((hbb - 13) << 18) for UBWC */
#define DPU9_SSPP_UBWC_ERROR_STATUS   0x138U   /* W1C clear via BIT(31) */

#define DPU9_FETCH_CFG_RESET          0x00000087U
#define DPU9_UBWC_STATIC_CTRL_RGB40   (1U << 30)
#define DPU9_UBWC_ERR_CLEAR_BIT       (1U << 31)
#define DPU9_SRC_FMT_DX               (1U << 14) /* MSM_FORMAT_FLAG_DX (10-bit 2:10:10:10) */
#define DPU9_SRC_FMT_FETCH_UBWC       (2U << 30) /* MDP_FETCH_UBWC */
#define DPU9_SRC_OP_BWC_EN            (1U << 0)  /* MDSS_MDP_OP_BWC_EN */
#define DPU9_SRC_OP_PE_OVERRIDE       (1U << 31) /* MDSS_MDP_OP_PE_OVERRIDE */
/* Mainline mdp_format.c mdp_formats_ubwc[] + Mesa fd6_pipe2swap(TILE6_3, !mutable):
 * ARGB8888/ABGR8888 and ABGR2101010/XBGR2101010 UBWC 4.0 all use canonical WZYX order
 * [C2_R_Cr=2, C0_G_Y=0, C1_B_Cb=1, C3_ALPHA=3] = 0x03010002. */
#define DPU9_UNPACK_UBWC_WZYX         0x03010002U

/* DRM_FORMAT_MOD_QCOM_COMPRESSED = fourcc_mod_code(QCOM, 1) */
#define A740_DRM_FORMAT_MOD_QCOM_COMPRESSED 0x0500000000000001ULL

/* Extended BO UBWC metadata trailer (binary-compatible prefix with Mesa struct fdl_metadata) */
#define A740_UBWC_META_MAGIC          0x34574255U /* 'UBW4' */
#define A740_UBWC_META_F_WZYX         0x1U        /* Guaranteed canonical WZYX swap (!is_mutable) */

#define A740_UBWC_ERR_LOCKOUT_LIMIT   16U
#define A740_UBWC_MAX_PIPES           10U         /* 0..7=Target 0 (VIG0..1,DMA0..5), 8..9=Target 1 DP (VIG2..3) */
#define A740_UBWC_PIPE_DP_VIG2        8U
#define A740_UBWC_PIPE_DP_VIG3        9U

/* Mainline msm_mdss_6x_setup_ubwc() encoding for MDSS_UBWC_STATIC (0x0144). */
static inline uint32_t a740_dpu9_encode_mdss_ubwc_static(
    uint32_t swizzle, uint32_t hbb, int bank_spread, int macrotile)
{
    uint32_t hbb_enc = (hbb >= 13U && hbb <= 20U) ? (hbb - 13U) : 3U;
    return (swizzle & 0x7U) |
           (bank_spread ? (1U << 3) : 0U) |
           ((hbb_enc & 0x7U) << 4) |
           (macrotile ? (1U << 12) : 0U);
}

/* Mainline dpu_hw_sspp.c SSPP_FETCH_CONFIG (0x0048) encoding for UBWC fetch. */
static inline uint32_t a740_dpu9_encode_fetch_config(uint32_t hbb)
{
    uint32_t hbb_enc = (hbb >= 13U && hbb <= 20U) ? (hbb - 13U) : 3U;
    return DPU9_FETCH_CFG_RESET | ((hbb_enc & 0x7U) << 18);
}

/* Mainline qcom_ubwc_version_tag() for SM8550 UBWC 4.0 (ubwc_4_0_hbb16 -> tag 2). */
static inline uint32_t a740_dpu9_ubwc_ctrl2_tag(uint32_t dec_hw_ver)
{
    (void)dec_hw_ver;
    return DPU9_UBWC_CTRL2_TAG_4_0;
}

/* ============================================================================
 * Global MDSS UBWC 4.0 Initialization (with Readback Verification & Rollback)
 * ========================================================================== */
typedef struct _A740_MDSS_IO {
    void     *ctx;
    uint32_t (*rd32)(void *ctx, uint32_t mdss_off);
    void     (*wr32)(void *ctx, uint32_t mdss_off, uint32_t val);
    void     (*barrier)(void *ctx);
} A740_MDSS_IO;

typedef struct _A740_DPU9_MDSS_UBWC_STATE {
    uint32_t ready;
    uint32_t hbb;
    uint32_t swizzle;
    uint32_t dec_hw_ver;
    uint32_t mdss_static;
    uint32_t ctrl2;
    uint32_t pred_mode;
} A740_DPU9_MDSS_UBWC_STATE;

static inline int a740_dpu9_mdss_init_ubwc(
    const A740_MDSS_IO *io,
    uint32_t hbb,
    uint32_t swizzle,
    A740_DPU9_MDSS_UBWC_STATE *out)
{
    uint32_t dec_ver, boot_static, boot_ctrl2, boot_pred;
    uint32_t target_static, target_ctrl2, target_pred;

    if (!out) {
        return 0;
    }
    out->ready       = 0U;
    out->hbb         = (hbb >= 14U && hbb <= 16U) ? hbb : DPU9_UBWC_DEFAULT_HBB;
    out->swizzle     = (swizzle <= 7U) ? swizzle : DPU9_UBWC_DEFAULT_SWIZZLE;
    out->dec_hw_ver  = 0U;
    out->mdss_static = 0U;
    out->ctrl2       = 0U;
    out->pred_mode   = 0U;

    if (!io || !io->rd32 || !io->wr32) {
        return 0;
    }

    dec_ver     = io->rd32(io->ctx, DPU9_MDSS_UBWC_DEC_HW_VER);
    boot_static = io->rd32(io->ctx, DPU9_MDSS_UBWC_STATIC);
    boot_ctrl2  = io->rd32(io->ctx, DPU9_MDSS_UBWC_CTRL_2);
    boot_pred   = io->rd32(io->ctx, DPU9_MDSS_UBWC_PRED_MODE);

    out->dec_hw_ver  = dec_ver;
    out->mdss_static = boot_static;
    out->ctrl2       = boot_ctrl2;
    out->pred_mode   = boot_pred;

    /* Require UBWC 4.x hardware decoder (SM8550 reports 0x40030001). */
    if ((dec_ver >> 24) != 0x40U) {
        return 0;
    }

    target_static = a740_dpu9_encode_mdss_ubwc_static(out->swizzle, out->hbb, 1, 1);
    target_ctrl2  = a740_dpu9_ubwc_ctrl2_tag(dec_ver);
    target_pred   = DPU9_UBWC_PRED_MODE_ON;

    if (boot_static == target_static &&
        boot_ctrl2  == target_ctrl2 &&
        boot_pred   == target_pred) {
        out->ready = 1U;
        return 1;
    }

    io->wr32(io->ctx, DPU9_MDSS_UBWC_STATIC,    target_static);
    io->wr32(io->ctx, DPU9_MDSS_UBWC_CTRL_2,    target_ctrl2);
    io->wr32(io->ctx, DPU9_MDSS_UBWC_PRED_MODE, target_pred);
    if (io->barrier) {
        io->barrier(io->ctx);
    }

    {
        uint32_t rb_static = io->rd32(io->ctx, DPU9_MDSS_UBWC_STATIC);
        uint32_t rb_ctrl2  = io->rd32(io->ctx, DPU9_MDSS_UBWC_CTRL_2);
        uint32_t rb_pred   = io->rd32(io->ctx, DPU9_MDSS_UBWC_PRED_MODE);
        if (rb_static == target_static &&
            rb_ctrl2  == target_ctrl2 &&
            rb_pred   == target_pred) {
            out->mdss_static = rb_static;
            out->ctrl2       = rb_ctrl2;
            out->pred_mode   = rb_pred;
            out->ready       = 1U;
            return 1;
        }
    }

    /* Readback mismatch: restore boot values and leave UBWC disabled. */
    io->wr32(io->ctx, DPU9_MDSS_UBWC_STATIC,    boot_static);
    io->wr32(io->ctx, DPU9_MDSS_UBWC_CTRL_2,    boot_ctrl2);
    io->wr32(io->ctx, DPU9_MDSS_UBWC_PRED_MODE, boot_pred);
    if (io->barrier) {
        io->barrier(io->ctx);
    }
    return 0;
}

/* ============================================================================
 * Adreno 740 UBWC 4.0 32-bpp RGB8888 Layout Calculator & Coverage Validator
 * Exact match to Mesa fd6_layout.c, UniXNU ubwc_a740.h, and Sm8550Dpu9Catalog.h
 * ========================================================================== */
typedef struct _A740_DPU9_UBWC_LAYOUT {
    uint32_t active;
    uint32_t pixel_offset;  /* 4 KiB-aligned offset of macrotile pixel plane after flag plane */
    uint32_t pixel_pitch;   /* 256 B-aligned macrotile row pitch */
    uint32_t flag_pitch;    /* 64 B-aligned flag row pitch */
    uint32_t total_bytes;   /* pixel_offset + aligned pixel plane size */
} A740_DPU9_UBWC_LAYOUT;

static inline uint32_t a740_ubwc_align_up(uint32_t v, uint32_t a)
{
    return (v + a - 1U) & ~(a - 1U);
}

/* 10-bit 2:10:10:10 DX flag check (D3DDDIFMT_A2B10G10R10 = 31 -> DRM_FORMAT_ABGR2101010). */
static inline int a740_dpu9_ubwc_is_10bit_dx(uint32_t d3d_fmt)
{
    return (d3d_fmt == 31U /* D3DDDIFMT_A2B10G10R10 */) ? 1 : 0;
}

/* Mainline SSPP_SRC_FORMAT encoder for 32-bpp 8888 and 10-bit A2B10G10R10 (linear & UBWC 4.0). */
static inline uint32_t a740_dpu9_src_format_for_d3d(uint32_t d3d_fmt, int alpha_en, int is_ubwc)
{
    uint32_t fmt = alpha_en ? 0x000237FFU : 0x000236FFU;
    if (a740_dpu9_ubwc_is_10bit_dx(d3d_fmt)) {
        fmt |= DPU9_SRC_FMT_DX;
    }
    if (is_ubwc) {
        fmt |= DPU9_SRC_FMT_FETCH_UBWC;
    }
    return fmt;
}

/* 32-bpp 4-byte single-plane RGB formats supported on SM8550 DPU 9.0 UBWC 4.0
 * (mainline mdp_formats_ubwc[]: ARGB8888/XRGB8888/ABGR8888/XBGR8888/ABGR2101010/XBGR2101010;
 *  FP16 is explicitly unsupported on DPU 9.0 UBWC per dpu_hw_sspp.c). */
static inline int a740_dpu9_ubwc_format_supported(uint32_t d3d_fmt)
{
    return (d3d_fmt == 21U /* A8R8G8B8 */ ||
            d3d_fmt == 22U /* X8R8G8B8 */ ||
            d3d_fmt == 31U /* A2B10G10R10 */ ||
            d3d_fmt == 32U /* A8B8G8R8 */ ||
            d3d_fmt == 33U /* X8B8G8R8 */) ? 1 : 0;
}

/* Exact match to Sm8550Dpu9Catalog.h:ubwcCovers() & NativeLegacyDisplay.cpp:validUbwcCoverage(). */
static inline int a740_dpu9_ubwc_covers(
    uint64_t total_bytes,
    uint32_t pixel_offset,
    uint32_t pixel_pitch,
    uint32_t flag_pitch,
    uint64_t right_px,
    uint64_t bottom_px)
{
    if (total_bytes == 0ULL || total_bytes > (uint64_t)DPU9_UBWC_MAX_BYTES) {
        return 0;
    }
    if (pixel_offset < 4096U || (uint64_t)pixel_offset >= total_bytes || (pixel_offset & 4095U) != 0U) {
        return 0;
    }
    if (pixel_pitch == 0U || pixel_pitch > 0xFFFFU || (pixel_pitch & 255U) != 0U) {
        return 0;
    }
    if (flag_pitch == 0U || flag_pitch > 0xFFFFU || (flag_pitch & 63U) != 0U) {
        return 0;
    }
    if (right_px == 0ULL || bottom_px == 0ULL) {
        return 0;
    }
    if (right_px > (uint64_t)(pixel_pitch / 4U)) {
        return 0;
    }
    if (bottom_px > (total_bytes - (uint64_t)pixel_offset) / (uint64_t)pixel_pitch) {
        return 0;
    }
    if ((right_px + 15ULL) / 16ULL > (uint64_t)flag_pitch) {
        return 0;
    }
    if ((bottom_px + 3ULL) / 4ULL > (uint64_t)(pixel_offset / flag_pitch)) {
        return 0;
    }
    return 1;
}

/* Compute exact single-mip, single-layer, 1-sample A740 UBWC 4.0 32-bpp RGB8888 layout.
 * Verified: 3048x2032 -> pixel_offset=98304, pixel_pitch=12288, flag_pitch=192, total_bytes=25067520. */
static inline int a740_dpu9_compute_ubwc4_rgb8888(
    uint32_t width, uint32_t height, A740_DPU9_UBWC_LAYOUT *out)
{
    uint32_t flag_blocks_x, flag_blocks_y, flag_pitch, flag_h_aligned;
    uint32_t pixel_pitch, pixel_h_aligned;
    uint64_t flag_bytes, pixel_offset, pixel_bytes, total_bytes;

    if (!out) {
        return 0;
    }
    out->active       = 0U;
    out->pixel_offset = 0U;
    out->pixel_pitch  = 0U;
    out->flag_pitch   = 0U;
    out->total_bytes  = 0U;

    /* Adreno 740 UBWC requires width >= 16 (ubwc_a740.h: NM_A740_UBWC_MIN_WIDTH) */
    if (width < 16U || height == 0U || width > 8192U || height > 8192U) {
        return 0;
    }

    flag_blocks_x   = (width + 15U) / 16U;
    flag_blocks_y   = (height + 3U) / 4U;
    flag_pitch      = a740_ubwc_align_up(flag_blocks_x, 64U);
    flag_h_aligned  = a740_ubwc_align_up(flag_blocks_y, 16U);
    flag_bytes      = (uint64_t)flag_pitch * (uint64_t)flag_h_aligned;
    pixel_offset    = (flag_bytes + 4095ULL) & ~4095ULL;

    pixel_pitch     = a740_ubwc_align_up(width * 4U, 256U);
    pixel_h_aligned = a740_ubwc_align_up(height, 16U);
    pixel_bytes     = (uint64_t)pixel_pitch * (uint64_t)pixel_h_aligned;
    pixel_bytes     = (pixel_bytes + 4095ULL) & ~4095ULL;
    total_bytes     = pixel_offset + pixel_bytes;

    if (pixel_offset > 0xFFFFFFFFULL || total_bytes > (uint64_t)DPU9_UBWC_MAX_BYTES) {
        return 0;
    }
    if (!a740_dpu9_ubwc_covers(total_bytes, (uint32_t)pixel_offset, pixel_pitch, flag_pitch,
                               (uint64_t)width, (uint64_t)height)) {
        return 0;
    }

    out->active       = 1U;
    out->pixel_offset = (uint32_t)pixel_offset;
    out->pixel_pitch  = pixel_pitch;
    out->flag_pitch   = flag_pitch;
    out->total_bytes  = (uint32_t)total_bytes;
    return 1;
}

/* ============================================================================
 * BO Metadata Verification (Matches Turnip MSM_INFO_SET_METADATA)
 * ========================================================================== */
typedef struct _A740_UBWC_BO_META_WIRE {
    uint64_t modifier;      /* DRM_FORMAT_MOD_QCOM_COMPRESSED (compatible with fdl_metadata) */
    uint32_t magic;         /* A740_UBWC_META_MAGIC ('UBW4') */
    uint32_t version;       /* 1 */
    uint32_t width;
    uint32_t height;
    uint32_t pixel_offset;
    uint32_t pixel_pitch;
    uint32_t flag_pitch;
    uint32_t total_bytes;
    uint32_t flags;         /* bit 0 = A740_UBWC_META_F_WZYX */
    uint32_t reserved;
} A740_UBWC_BO_META_WIRE;

/* Validate BO metadata against canonical A740 UBWC 4.0 layout for (width, height, d3d_fmt).
 * - If extended UBW4 metadata is present: requires exact match on magic, version, WZYX flag,
 *   dimensions, pixel_offset, pixel_pitch, flag_pitch, and total_bytes <= bo_size.
 * - If only 8-byte Mesa fdl_metadata is present AND explicit_ubwc_flag != 0: requires
 *   modifier == DRM_FORMAT_MOD_QCOM_COMPRESSED and canonical layout <= bo_size. */
static inline int a740_dpu9_validate_bo_ubwc(
    const uint8_t *meta_buf,
    uint32_t meta_len,
    uint64_t bo_size,
    uint32_t bo_offset,
    uint32_t width,
    uint32_t height,
    uint32_t d3d_fmt,
    int explicit_ubwc_flag,
    A740_DPU9_UBWC_LAYOUT *out)
{
    A740_DPU9_UBWC_LAYOUT canon;

    if (!out) {
        return 0;
    }
    out->active = out->pixel_offset = out->pixel_pitch = out->flag_pitch = out->total_bytes = 0U;

    if (bo_offset != 0U || !a740_dpu9_ubwc_format_supported(d3d_fmt)) {
        return 0;
    }
    if (!a740_dpu9_compute_ubwc4_rgb8888(width, height, &canon)) {
        return 0;
    }
    if (bo_size < (uint64_t)canon.total_bytes || bo_size > (uint64_t)DPU9_UBWC_MAX_BYTES) {
        return 0;
    }

    if (meta_buf && meta_len >= (uint32_t)sizeof(A740_UBWC_BO_META_WIRE)) {
        A740_UBWC_BO_META_WIRE wire;
        const uint8_t *src = meta_buf;
        uint8_t *dst = (uint8_t *)&wire;
        for (size_t i = 0; i < sizeof(wire); i++) {
            dst[i] = src[i];
        }
        if (wire.modifier != A740_DRM_FORMAT_MOD_QCOM_COMPRESSED) {
            return 0;
        }
        if (wire.magic == A740_UBWC_META_MAGIC) {
            if (wire.version != 1U ||
                (wire.flags & A740_UBWC_META_F_WZYX) == 0U ||
                wire.width != width || wire.height != height ||
                wire.pixel_offset != canon.pixel_offset ||
                wire.pixel_pitch != canon.pixel_pitch ||
                wire.flag_pitch != canon.flag_pitch ||
                wire.total_bytes < canon.total_bytes ||
                (uint64_t)wire.total_bytes > bo_size) {
                return 0;
            }
            *out = canon;
            return 1;
        }
    }

    if (explicit_ubwc_flag && meta_buf && meta_len >= 8U) {
        uint64_t mod = 0ULL;
        for (uint32_t i = 0U; i < 8U; i++) {
            mod |= ((uint64_t)meta_buf[i]) << (i * 8U);
        }
        if (mod == A740_DRM_FORMAT_MOD_QCOM_COMPRESSED) {
            *out = canon;
            return 1;
        }
    }

    return 0;
}

/* ============================================================================
 * Per-Pipe UBWC Decode Error Observation & Auto-Lockout
 * Matches Sm8550Dpu9Catalog.h:UbwcErrorCounters + ShengDpu9Backend.cpp
 * ========================================================================== */
typedef struct _A740_UBWC_ERR_STATE {
    uint32_t per_pipe[A740_UBWC_MAX_PIPES];
    uint32_t total;
    uint32_t last_status;
    uint32_t locked_out;
} A740_UBWC_ERR_STATE;

static inline void a740_ubwc_err_reset(A740_UBWC_ERR_STATE *s)
{
    if (!s) return;
    for (uint32_t i = 0U; i < A740_UBWC_MAX_PIPES; i++) {
        s->per_pipe[i] = 0U;
    }
    s->total       = 0U;
    s->last_status = 0U;
    s->locked_out  = 0U;
}

static inline int a740_ubwc_err_observe(A740_UBWC_ERR_STATE *s, uint32_t pipe_idx, uint32_t reg_val)
{
    if (!s || reg_val == 0U) {
        return 0;
    }
    if (pipe_idx < A740_UBWC_MAX_PIPES) {
        s->per_pipe[pipe_idx]++;
    }
    s->total++;
    s->last_status = reg_val;
    if (s->total >= A740_UBWC_ERR_LOCKOUT_LIMIT) {
        s->locked_out = 1U;
    }
    return 1;
}

/* ============================================================================
 * GPU <-> DPU Fence Sync Helpers (Exact Port of UniXNU RecoveryDrain + Multi-Ring)
 * ========================================================================== */
typedef struct _A740_RECOVERY_DRAIN {
    uint32_t epoch;
    uint32_t target_fence;
    uint32_t pending;
} A740_RECOVERY_DRAIN;

static inline void a740_recovery_drain_reset(A740_RECOVERY_DRAIN *d, uint32_t epoch)
{
    if (!d) return;
    d->epoch        = epoch;
    d->target_fence = 0U;
    d->pending      = 0U;
}

static inline void a740_recovery_drain_note(A740_RECOVERY_DRAIN *d, uint32_t new_epoch, uint32_t submitted)
{
    if (!d) return;
    if (new_epoch != d->epoch) {
        d->epoch        = new_epoch;
        d->target_fence = submitted;
        d->pending      = 1U;
    }
}

/* Returns 1 if recovery drain is satisfied (safe for DPU scanout), 0 if still draining. */
static inline int a740_recovery_drain_ready(
    A740_RECOVERY_DRAIN *d,
    uint32_t cur_epoch,
    uint32_t global_submitted,
    uint32_t global_retired)
{
    if (!d) return 1;
    if (cur_epoch != d->epoch) {
        d->epoch        = cur_epoch;
        d->target_fence = global_submitted;
        d->pending      = 1U;
    }
    if (!d->pending) {
        return 1;
    }
    if (d->target_fence == 0U || (int32_t)(global_retired - d->target_fence) >= 0) {
        d->pending = 0U;
        return 1;
    }
    return 0;
}

/* Multi-ring producer write fence selector:
 * Given per-ring write fences (0 = none) and whether each ring's fence is already retired,
 * returns the newest STILL-UNRETIRED fence across all rings (0 if every ring is retired).
 * Prevents Ring 0 preemption from masking an unfinished Ring 2 UBWC write! */
static inline uint32_t a740_select_pending_ring_fence(
    const uint32_t *ring_fences,
    const int      *ring_done,
    uint32_t        nr_rings)
{
    uint32_t pending = 0U;
    if (!ring_fences || !ring_done) {
        return 0U;
    }
    for (uint32_t r = 0U; r < nr_rings; r++) {
        uint32_t f = ring_fences[r];
        if (f != 0U && !ring_done[r]) {
            if (pending == 0U || (int32_t)(f - pending) > 0) {
                pending = f;
            }
        }
    }
    return pending;
}

#ifdef __cplusplus
}
#endif

#endif /* A740_DISP_UBWC_H */
