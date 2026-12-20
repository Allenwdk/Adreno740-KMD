/*
 * test_disp_ubwc_host.c - Host unit tests (ASan + UBSan) for SM8550 DPU 9.0
 * UBWC 4.0 direct scanout, MDSS global init/rollback, SSPP UBWC programming &
 * teardown, error-status W1C lockout, and multi-ring GPU<->DPU fence sync.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/adreno740_escape.h"
#include "../src/msm_validate.h"
#include "../src/msm_present.h"
#include "../src/disp_ubwc.h"
#include "../src/disp_mpo.h"
#include "../src/dp_hw_core.h"

/* ---------------- Mock MDSS global MMIO (0x0AE00000) ---------------- */

typedef struct {
    uint32_t regs[0x400 / 4];
    int      fail_ctrl2_readback;
    uint32_t wr_count;
} MOCK_MDSS;

static uint32_t mock_mdss_rd32(void *ctx, uint32_t off)
{
    MOCK_MDSS *m = (MOCK_MDSS *)ctx;
    assert(off < sizeof(m->regs) && (off & 3u) == 0u);
    if (m->fail_ctrl2_readback && m->wr_count > 0u && off == DPU9_MDSS_UBWC_CTRL_2) {
        return 0u; /* simulate hardware refusal / mismatch on post-write readback */
    }
    return m->regs[off / 4u];
}

static void mock_mdss_wr32(void *ctx, uint32_t off, uint32_t val)
{
    MOCK_MDSS *m = (MOCK_MDSS *)ctx;
    assert(off < sizeof(m->regs) && (off & 3u) == 0u);
    m->regs[off / 4u] = val;
    m->wr_count++;
}

static void mock_mdss_barrier(void *ctx)
{
    (void)ctx;
}

/* ---------------- Mock MDP9 SSPP/LM/CTL MMIO ---------------- */

#define MOCK_MAX_WRITES 1024u

typedef struct {
    uint32_t off;
    uint32_t val;
} MOCK_WR;

typedef struct {
    MOCK_WR  writes[MOCK_MAX_WRITES];
    uint32_t wr_cnt;
    uint32_t err_status[8];
} MOCK_MDP;

static uint32_t mock_mdp_rd32(void *ctx, uint32_t off)
{
    MOCK_MDP *m = (MOCK_MDP *)ctx;
    for (uint32_t p = 0u; p < 8u; p++) {
        uint32_t base = (p < 4u) ? (DPU9_MPO_SSPP_VIG0_OFF + p * 0x2000u)
                                 : (DPU9_MPO_SSPP_DMA0_OFF + (p - 4u) * 0x2000u);
        if (off == base + DPU9_MPO_SSPP_UBWC_ERR_STAT) {
            return m->err_status[p];
        }
    }
    for (int i = (int)m->wr_cnt - 1; i >= 0; i--) {
        if (m->writes[i].off == off) {
            return m->writes[i].val;
        }
    }
    return 0u;
}

static void mock_mdp_wr32(void *ctx, uint32_t off, uint32_t val)
{
    MOCK_MDP *m = (MOCK_MDP *)ctx;
    assert(m->wr_cnt < MOCK_MAX_WRITES);
    m->writes[m->wr_cnt].off = off;
    m->writes[m->wr_cnt].val = val;
    m->wr_cnt++;
    for (uint32_t p = 0u; p < 8u; p++) {
        uint32_t base = (p < 4u) ? (DPU9_MPO_SSPP_VIG0_OFF + p * 0x2000u)
                                 : (DPU9_MPO_SSPP_DMA0_OFF + (p - 4u) * 0x2000u);
        if (off == base + DPU9_MPO_SSPP_UBWC_ERR_STAT) {
            if ((val & DPU9_UBWC_ERR_CLEAR_BIT) != 0u) {
                m->err_status[p] = 0u;
            }
        }
    }
}

static int mock_mdp_last_write(const MOCK_MDP *m, uint32_t off, uint32_t *out)
{
    for (int i = (int)m->wr_cnt - 1; i >= 0; i--) {
        if (m->writes[i].off == off) {
            if (out) *out = m->writes[i].val;
            return 1;
        }
    }
    return 0;
}

/* ---------------- Test 1: MDSS UBWC 4.0 global init & rollback ---------------- */

static void test_mdss_global_ubwc_init(void)
{
    MOCK_MDSS mdss;
    A740_MDSS_IO io = { &mdss, mock_mdss_rd32, mock_mdss_wr32, mock_mdss_barrier };
    A740_DPU9_MDSS_UBWC_STATE st;

    /* SM8550 verified UBWC 4.03 (0x40030001), HBB=16, swizzle=6 -> static=0x103E, ctrl2=2, pred=1 */
    memset(&mdss, 0, sizeof(mdss));
    mdss.regs[DPU9_MDSS_UBWC_DEC_HW_VER / 4u] = 0x40030001u;
    assert(a740_dpu9_mdss_init_ubwc(&io, 16u, 6u, &st) == 1);
    assert(st.ready == 1u);
    assert(st.dec_hw_ver == 0x40030001u);
    assert(st.mdss_static == 0x0000103Eu);
    assert(st.ctrl2 == 2u);
    assert(st.pred_mode == 1u);
    assert(st.hbb == 16u && st.swizzle == 6u);
    assert(mdss.regs[DPU9_MDSS_UBWC_STATIC / 4u] == 0x0000103Eu);
    assert(mdss.regs[DPU9_MDSS_UBWC_CTRL_2 / 4u] == 2u);
    assert(mdss.regs[DPU9_MDSS_UBWC_PRED_MODE / 4u] == 1u);

    /* HBB=15 -> (15-13)<<4 = 0x20 -> 0x102E */
    memset(&mdss, 0, sizeof(mdss));
    mdss.regs[DPU9_MDSS_UBWC_DEC_HW_VER / 4u] = 0x40000000u;
    assert(a740_dpu9_mdss_init_ubwc(&io, 15u, 6u, &st) == 1);
    assert(st.ready == 1u && st.mdss_static == 0x0000102Eu);

    /* Unsupported UBWC 3.x -> must refuse and write ZERO registers */
    memset(&mdss, 0, sizeof(mdss));
    mdss.regs[DPU9_MDSS_UBWC_DEC_HW_VER / 4u] = 0x30000000u;
    assert(a740_dpu9_mdss_init_ubwc(&io, 16u, 6u, &st) == 0);
    assert(st.ready == 0u && mdss.wr_count == 0u);

    /* Readback mismatch -> must roll back original ABL values cleanly */
    memset(&mdss, 0, sizeof(mdss));
    mdss.regs[DPU9_MDSS_UBWC_DEC_HW_VER / 4u] = 0x40030001u;
    mdss.regs[DPU9_MDSS_UBWC_STATIC / 4u]     = 0x0000002Eu;
    mdss.regs[DPU9_MDSS_UBWC_CTRL_2 / 4u]     = 1u;
    mdss.regs[DPU9_MDSS_UBWC_PRED_MODE / 4u]  = 0u;
    mdss.fail_ctrl2_readback = 1;
    assert(a740_dpu9_mdss_init_ubwc(&io, 16u, 6u, &st) == 0);
    assert(st.ready == 0u);
    assert(mdss.regs[DPU9_MDSS_UBWC_STATIC / 4u] == 0x0000002Eu);
    assert(mdss.regs[DPU9_MDSS_UBWC_CTRL_2 / 4u] == 1u);
    assert(mdss.regs[DPU9_MDSS_UBWC_PRED_MODE / 4u] == 0u);
}

/* ---------------- Test 2: A740 UBWC 4.0 layout & metadata validation ---------------- */

static void test_ubwc4_layout_and_metadata(void)
{
    A740_DPU9_UBWC_LAYOUT lay;

    /* Exact Xiaomi Pad 6S Pro (sheng) 3048x2032 32-bpp UBWC 4.0 match with Mesa & UniXNU */
    assert(a740_dpu9_compute_ubwc4_rgb8888(3048u, 2032u, &lay) == 1);
    assert(lay.active == 1u);
    assert(lay.pixel_offset == 98304u);
    assert(lay.pixel_pitch == 12288u);
    assert(lay.flag_pitch == 192u);
    assert(lay.total_bytes == 25067520u);
    assert(a740_dpu9_ubwc_covers(25067520ULL, lay.pixel_offset, lay.pixel_pitch, lay.flag_pitch, 3048ULL, 2032ULL) == 1);
    assert(a740_dpu9_ubwc_covers(25067519ULL, lay.pixel_offset, lay.pixel_pitch, lay.flag_pitch, 3048ULL, 2032ULL) == 0);

    /* Non-native panel modes (2560x1600, 1920x1080, 1280x720, 64x64, 16x16) */
    const uint32_t dims[][2] = { {2560u, 1600u}, {1920u, 1080u}, {1280u, 720u}, {64u, 64u}, {16u, 16u} };
    for (size_t i = 0; i < sizeof(dims) / sizeof(dims[0]); i++) {
        assert(a740_dpu9_compute_ubwc4_rgb8888(dims[i][0], dims[i][1], &lay) == 1);
        assert((lay.pixel_offset & 4095u) == 0u);
        assert((lay.pixel_pitch & 255u) == 0u);
        assert((lay.flag_pitch & 63u) == 0u);
        assert(lay.total_bytes > lay.pixel_offset);
        assert(a740_dpu9_ubwc_covers(lay.total_bytes, lay.pixel_offset, lay.pixel_pitch, lay.flag_pitch,
                                     dims[i][0], dims[i][1]) == 1);
    }

    /* Minimum width guard (< 16 rejected, matching Turnip/Freedreno UBWC disable threshold) */
    assert(a740_dpu9_compute_ubwc4_rgb8888(15u, 64u, &lay) == 0);
    assert(a740_dpu9_compute_ubwc4_rgb8888(64u, 0u, &lay) == 0);

    /* Extended 48-byte UBW4 BO metadata validation */
    assert(a740_dpu9_compute_ubwc4_rgb8888(3048u, 2032u, &lay) == 1);
    A740_UBWC_BO_META_WIRE meta;
    memset(&meta, 0, sizeof(meta));
    meta.modifier     = A740_DRM_FORMAT_MOD_QCOM_COMPRESSED;
    meta.magic        = A740_UBWC_META_MAGIC;
    meta.version      = 1u;
    meta.width        = 3048u;
    meta.height       = 2032u;
    meta.pixel_offset = lay.pixel_offset;
    meta.pixel_pitch  = lay.pixel_pitch;
    meta.flag_pitch   = lay.flag_pitch;
    meta.total_bytes  = lay.total_bytes;
    meta.flags        = A740_UBWC_META_F_WZYX;

    A740_DPU9_UBWC_LAYOUT out;
    /* Valid BGRA / BGRX / RGBA / RGBX */
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 0, &out) == 1);
    assert(out.pixel_offset == 98304u && out.pixel_pitch == 12288u && out.flag_pitch == 192u);
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8B8G8R8, 0, &out) == 1);

    /* Reject mutable non-WZYX swap */
    meta.flags = 0u;
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);
    meta.flags = A740_UBWC_META_F_WZYX;

    /* Reject non-zero bo_offset, truncated BO, NV12, dimension mismatch, pitch mismatch */
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes + 4096u, 4096u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes - 1u, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_NV12, 1, &out) == 0);
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      1920u, 1080u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);
    meta.pixel_pitch = 12032u;
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&meta, sizeof(meta), lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);

    /* 8-byte Mesa fdl_metadata fallback requires explicit TOPAZGPU_ALLOC_F_UBWC flag */
    uint64_t mod8 = A740_DRM_FORMAT_MOD_QCOM_COMPRESSED;
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&mod8, 8u, lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 0, &out) == 0);
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&mod8, 8u, lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 1);
    assert(out.pixel_offset == 98304u && out.pixel_pitch == 12288u && out.flag_pitch == 192u);

    /* Linear modifier must be rejected even with explicit flag */
    uint64_t modLin = 0ULL;
    assert(a740_dpu9_validate_bo_ubwc((const uint8_t *)&modLin, 8u, lay.total_bytes, 0u,
                                      3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 1, &out) == 0);
}

/* ---------------- Test 3: Full Dual-LM UBWC 4.0 SSPP commit, iFlip & linear teardown ---------------- */

static A740_MPO_PLANE_IN make_ubwc_plane(uint32_t layer, uint32_t w, uint32_t h,
                                         uint32_t dst_w, uint32_t dst_h,
                                         uint32_t fmt, uint32_t iova)
{
    A740_DPU9_UBWC_LAYOUT lay;
    assert(a740_dpu9_compute_ubwc4_rgb8888(w, h, &lay) == 1);

    A740_MPO_PLANE_IN p;
    memset(&p, 0, sizeof(p));
    p.enabled           = 1u;
    p.layer_index       = layer;
    p.format            = fmt;
    p.is_optimal        = 1u;
    p.rotation          = 1u; /* IDENTITY */
    p.color_space       = A740_CS_RGB_FULL_G22_P709;
    p.src_r             = (int32_t)w;
    p.src_b             = (int32_t)h;
    p.dst_r             = (int32_t)dst_w;
    p.dst_b             = (int32_t)dst_h;
    p.surf_w            = w;
    p.surf_h            = h;
    p.pitch_bytes       = lay.pixel_pitch;
    p.iova_base         = iova;
    p.bo_size           = lay.total_bytes;
    p.ubwc_active       = 1u;
    p.ubwc_pixel_offset = lay.pixel_offset;
    p.ubwc_pixel_pitch  = lay.pixel_pitch;
    p.ubwc_flag_pitch   = lay.flag_pitch;
    p.ubwc_total_bytes  = lay.total_bytes;
    p.ubwc_hbb          = 16u;
    return p;
}

static void test_dpu9_ubwc_dual_lm_commit_iflip_teardown(void)
{
    MOCK_MDP mdp;
    A740_MPO_LUT_CACHE lut;
    A740_MPO_HW_IO io = { &mdp, mock_mdp_rd32, mock_mdp_wr32, &lut };
    A740_MPO_FRAME_PLAN prev, plan1, plan2, linPlan;
    A740_MPO_COMMIT_RESULT cRes;
    uint32_t v;

    memset(&mdp, 0, sizeof(mdp));
    memset(&lut, 0, sizeof(lut));
    memset(&prev, 0, sizeof(prev));

    /* 1. Full 3048x2032 Dual-LM UBWC 4.0 commit (VIG0 left + VIG1 right) */
    const uint32_t iova1 = 0x42000000u;
    A740_MPO_PLANE_IN p1 = make_ubwc_plane(0u, 3048u, 2032u, 3048u, 2032u, A740_MPO_FMT_A8R8G8B8, iova1);
    assert(a740_mpo_plan_frame(&p1, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan1, NULL) == 1);
    assert(plan1.valid == 1u && plan1.pipe_count == 2u);
    assert(plan1.ubwc_pipe_mask == ((1u << A740_PIPE_VIG0) | (1u << A740_PIPE_VIG1)));
    assert(plan1.pipes[0].is_ubwc == 1u && plan1.pipes[1].is_ubwc == 1u);

    a740_mpo_commit_plan(&io, &plan1, &prev, 0x80000000u, 0x80000000u, &cRes);
    assert(cRes.full_reconfig == 1u && cRes.fast_iflip == 0u);
    assert((cRes.flush_written & (DPU9_MPO_FLUSH_VIG0 | DPU9_MPO_FLUSH_VIG1 | DPU9_MPO_FLUSH_CTL)) ==
           (DPU9_MPO_FLUSH_VIG0 | DPU9_MPO_FLUSH_VIG1 | DPU9_MPO_FLUSH_CTL));

    for (uint32_t i = 0u; i < 2u; i++) {
        uint32_t base = (i == 0u) ? DPU9_MPO_SSPP_VIG0_OFF : DPU9_MPO_SSPP_VIG1_OFF;
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC0_ADDR, &v) && v == iova1 + 98304u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC1_ADDR, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC2_ADDR, &v) && v == iova1);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC3_ADDR, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_YSTRIDE0, &v) && v == 12288u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_YSTRIDE1, &v) && v == 192u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_IMG_SIZE, &v) && v == ((2032u << 16) | 3048u));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_SIZE, &v) && v == ((2032u << 16) | 1524u));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_XY, &v) && v == (i * 1524u));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_FORMAT, &v) &&
               ((v >> 30) == 2u) && v == (DPU9_MPO_FMT_RGBX8888 | DPU9_SRC_FMT_FETCH_UBWC));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_UNPACK, &v) && v == DPU9_UNPACK_UBWC_WZYX);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_UBWC_STATIC, &v) && v == DPU9_UBWC_STATIC_CTRL_RGB40);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_FETCH_CONFIG, &v) && v == 0x000C0087u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_OP_MODE, &v) &&
               v == (DPU9_SRC_OP_PE_OVERRIDE | DPU9_SRC_OP_BWC_EN));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_PE_C0_REQ, &v) && v == ((2032u << 16) | 1524u));
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_PE_C0_LR, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_PE_C0_TB, &v) && v == 0u);
    }

    /* 2. Fast iFlip to a second UBWC buffer (same geometry, new IOVA) */
    memset(&mdp, 0, sizeof(mdp));
    const uint32_t iova2 = 0x46000000u;
    A740_MPO_PLANE_IN p2 = make_ubwc_plane(0u, 3048u, 2032u, 3048u, 2032u, A740_MPO_FMT_A8R8G8B8, iova2);
    assert(a740_mpo_plan_frame(&p2, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan2, NULL) == 1);
    a740_mpo_commit_plan(&io, &plan2, &plan1, 0x80000000u, 0x80000000u, &cRes);
    assert(cRes.fast_iflip == 1u && cRes.full_reconfig == 0u);
    assert(cRes.flush_written == (DPU9_MPO_FLUSH_VIG0 | DPU9_MPO_FLUSH_VIG1));
    for (uint32_t i = 0u; i < 2u; i++) {
        uint32_t base = (i == 0u) ? DPU9_MPO_SSPP_VIG0_OFF : DPU9_MPO_SSPP_VIG1_OFF;
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC0_ADDR, &v) && v == iova2 + 98304u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC2_ADDR, &v) && v == iova2);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_YSTRIDE0, &v) && v == 12288u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_YSTRIDE1, &v) && v == 192u);
    }

    /* 3. Clean UBWC -> Linear transition must force full_reconfig & tear down all UBWC regs */
    memset(&mdp, 0, sizeof(mdp));
    a740_mpo_build_single_plane_plan(3048u, 2032u, A740_MPO_FMT_X8R8G8B8, 3048u * 4u, 0xB8000000u, 1u, 0u, &linPlan);
    assert(linPlan.ubwc_pipe_mask == 0u);
    a740_mpo_commit_plan(&io, &linPlan, &plan2, 0x80000000u, 0x80000000u, &cRes);
    assert(cRes.full_reconfig == 1u && cRes.fast_iflip == 0u);
    for (uint32_t i = 0u; i < 2u; i++) {
        uint32_t base = (i == 0u) ? DPU9_MPO_SSPP_VIG0_OFF : DPU9_MPO_SSPP_VIG1_OFF;
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_UBWC_STATIC, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_FETCH_CONFIG, &v) && v == DPU9_FETCH_CFG_RESET);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC2_ADDR, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_YSTRIDE1, &v) && v == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_OP_MODE, &v) && (v & DPU9_SRC_OP_BWC_EN) == 0u);
        assert(mock_mdp_last_write(&mdp, base + DPU9_MPO_SSPP_SRC_FORMAT, &v) && ((v >> 30) == 0u));
    }

    /* 4. Alpha-blended RGBA UBWC must use RGBA8888|UBWC + canonical WZYX unpack */
    A740_MPO_PLANE_IN pRgba = make_ubwc_plane(0u, 3048u, 2032u, 3048u, 2032u, A740_MPO_FMT_A8B8G8R8, 0x48000000u);
    pRgba.alpha_blend = 1u;
    A740_MPO_FRAME_PLAN rgbaPlan;
    assert(a740_mpo_plan_frame(&pRgba, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &rgbaPlan, NULL) == 1);
    assert(rgbaPlan.pipes[0].src_format == (DPU9_MPO_FMT_RGBA8888 | DPU9_SRC_FMT_FETCH_UBWC));
    assert(rgbaPlan.pipes[0].src_unpack == DPU9_UNPACK_UBWC_WZYX);
    assert(rgbaPlan.pipes[1].src_unpack == DPU9_UNPACK_UBWC_WZYX);
}

/* ---------------- Test 4: Mixed UBWC + Linear MPO3 & QSEED4 scaled UBWC ---------------- */

static void test_mixed_mpo3_and_qseed4_ubwc(void)
{
    MOCK_MDP mdp;
    A740_MPO_LUT_CACHE lut;
    A740_MPO_HW_IO io = { &mdp, mock_mdp_rd32, mock_mdp_wr32, &lut };
    A740_MPO_FRAME_PLAN prev, plan;
    A740_MPO_COMMIT_RESULT cRes;

    /* Mixed 2-plane MPO3 (WDDM Z-order: Layer 1 = bottom-most UBWC fullscreen on VIG0+VIG1,
     * Layer 0 = top-most 640x480 linear alpha overlay on DMA0) */
    memset(&mdp, 0, sizeof(mdp));
    memset(&lut, 0, sizeof(lut));
    memset(&prev, 0, sizeof(prev));
    A740_MPO_PLANE_IN planes[2];
    planes[0] = make_ubwc_plane(1u, 3048u, 2032u, 3048u, 2032u, A740_MPO_FMT_X8R8G8B8, 0x42000000u);
    memset(&planes[1], 0, sizeof(planes[1]));
    planes[1].enabled     = 1u;
    planes[1].layer_index = 0u;
    planes[1].format      = A740_MPO_FMT_A8R8G8B8;
    planes[1].alpha_blend = 1u;
    planes[1].rotation    = 1u;
    planes[1].color_space = A740_CS_RGB_FULL_G22_P709;
    planes[1].src_r       = 640;
    planes[1].src_b       = 480;
    planes[1].dst_l       = 100;
    planes[1].dst_t       = 100;
    planes[1].dst_r       = 740;
    planes[1].dst_b       = 580;
    planes[1].surf_w      = 640u;
    planes[1].surf_h      = 480u;
    planes[1].pitch_bytes = 640u * 4u;
    planes[1].iova_base   = 0x50000000u;
    planes[1].bo_size     = 640u * 480u * 4u;

    assert(a740_mpo_plan_frame(planes, 2u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan, NULL) == 1);
    assert(plan.stage_count == 2u && plan.pipe_count == 3u);
    assert(plan.pipes[0].is_ubwc == 1u && plan.pipes[1].is_ubwc == 1u);
    assert(plan.pipes[2].is_ubwc == 0u && plan.pipes[2].pipe_id == A740_PIPE_DMA0);
    a740_mpo_commit_plan(&io, &plan, &prev, 0x80000000u, 0x80000000u, &cRes);
    assert(cRes.full_reconfig == 1u);
    uint32_t v;
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_DMA0_OFF + DPU9_MPO_SSPP_UBWC_STATIC, &v) && v == 0u);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_SSPP_UBWC_STATIC, &v) &&
           v == DPU9_UBWC_STATIC_CTRL_RGB40);

    /* QSEED4 Scaled UBWC: 1920x1080 UBWC scaled to 3048x2032 on VIG0+VIG1 */
    memset(&mdp, 0, sizeof(mdp));
    memset(&prev, 0, sizeof(prev));
    A740_MPO_PLANE_IN pScale = make_ubwc_plane(0u, 1920u, 1080u, 3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 0x44000000u);
    assert(a740_mpo_plan_frame(&pScale, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan, NULL) == 1);
    assert(plan.pipe_count == 2u);
    assert(plan.pipes[0].is_ubwc == 1u && plan.pipes[0].scaler_en == 1u);
    assert(plan.pipes[1].is_ubwc == 1u && plan.pipes[1].scaler_en == 1u);
    a740_mpo_commit_plan(&io, &plan, &prev, 0x80000000u, 0x80000000u, &cRes);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_SSPP_SRC_IMG_SIZE, &v) &&
           v == ((1080u << 16) | 1920u));
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_SSPP_SRC2_ADDR, &v) && v == 0x44000000u);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_SSPP_UBWC_STATIC, &v) &&
           v == DPU9_UBWC_STATIC_CTRL_RGB40);
}

/* ---------------- Test 5: SSPP_UBWC_ERROR_STATUS observation, W1C clear & lockout ---------------- */

static void test_ubwc_error_observation_and_lockout(void)
{
    MOCK_MDP mdp;
    A740_MPO_LUT_CACHE lut;
    A740_MPO_HW_IO io = { &mdp, mock_mdp_rd32, mock_mdp_wr32, &lut };
    A740_MPO_FRAME_PLAN plan;
    A740_UBWC_ERR_STATE err;

    memset(&mdp, 0, sizeof(mdp));
    memset(&lut, 0, sizeof(lut));
    a740_ubwc_err_reset(&err);

    A740_MPO_PLANE_IN p = make_ubwc_plane(0u, 3048u, 2032u, 3048u, 2032u, A740_MPO_FMT_A8R8G8B8, 0x42000000u);
    assert(a740_mpo_plan_frame(&p, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan, NULL) == 1);

    /* Clean frame: zero faults */
    assert(a740_mpo_observe_ubwc_errors(&io, &plan, &err) == 0u);
    assert(err.total == 0u && err.locked_out == 0u);

    /* Inject 1 fault on VIG0 -> observed & W1C cleared via BIT(31) */
    mdp.err_status[0] = 0x00000014u;
    assert(a740_mpo_observe_ubwc_errors(&io, &plan, &err) == 1u);
    assert(mdp.err_status[0] == 0u);
    assert(err.total == 1u && err.last_status == 0x00000014u && err.locked_out == 0u);

    /* Reach lockout threshold (16 total faults) */
    for (uint32_t i = 1u; i < A740_UBWC_ERR_LOCKOUT_LIMIT; i++) {
        mdp.err_status[1] = 0x00000008u;
        assert(a740_mpo_observe_ubwc_errors(&io, &plan, &err) == 1u);
        assert(mdp.err_status[1] == 0u);
    }
    assert(err.total == A740_UBWC_ERR_LOCKOUT_LIMIT);
    assert(err.locked_out == 1u);
}

/* ---------------- Test 6: Multi-ring producer fence, recovery drain & escape ABI ---------------- */

static void test_fences_and_escape_abi(void)
{
    /* Multi-ring preemption race:
     * Ring 0 submitted fence 101 (already completed via preemption), Ring 2 submitted fence 100
     * (still writing UBWC tiles!). Single scalar LastWriteFence=101 would falsely say ready;
     * per-ring selection MUST return 100! */
    const uint32_t per_ring[4] = { 101u, 0u, 100u, 0u };
    const int done_preempt[4]  = { 1,    1,  0,    1  };
    assert(a740_select_pending_ring_fence(per_ring, done_preempt, 4u) == 100u);

    /* Both Ring 0 (101) and Ring 2 (100) pending -> must pick latest (101) */
    const int done_none[4] = { 0, 1, 0, 1 };
    assert(a740_select_pending_ring_fence(per_ring, done_none, 4u) == 101u);

    /* All done -> 0 */
    const int done_all[4] = { 1, 1, 1, 1 };
    assert(a740_select_pending_ring_fence(per_ring, done_all, 4u) == 0u);

    /* Wraparound across 0xFFFFFFFF -> 2 */
    const uint32_t wrap_rings[4] = { 0xFFFFFFFFu, 2u, 0u, 0u };
    const int wrap_done[4]       = { 0, 0, 1, 1 };
    assert(a740_select_pending_ring_fence(wrap_rings, wrap_done, 4u) == 2u);

    /* Recovery drain state machine (matches UniXNU RecoveryDrain) */
    A740_RECOVERY_DRAIN rd;
    a740_recovery_drain_reset(&rd, 0u);
    assert(a740_recovery_drain_ready(&rd, 0u, 40u, 40u) == 1);
    a740_recovery_drain_note(&rd, 1u, 50u);
    assert(rd.pending == 1u);
    assert(a740_recovery_drain_ready(&rd, 1u, 55u, 49u) == 0); /* watermark 50 not yet retired */
    assert(a740_recovery_drain_ready(&rd, 1u, 55u, 50u) == 1); /* watermark 50 retired -> drained! */
    assert(rd.pending == 0u);
    /* New epoch bump detected automatically by a740_recovery_drain_ready */
    assert(a740_recovery_drain_ready(&rd, 2u, 80u, 70u) == 0);
    assert(rd.pending == 1u && rd.target_fence == 80u);
    assert(a740_recovery_drain_ready(&rd, 2u, 85u, 80u) == 1);
    assert(rd.pending == 0u);

    /* Escape validation for TOPAZGPU_NR_DPU_UBWC_INFO */
    struct topazgpu_escape e;
    memset(&e, 0, sizeof(e));
    e.magic = TOPAZGPU_ESC_MAGIC;
    e.nr    = TOPAZGPU_NR_DPU_UBWC_INFO;
    e.size  = sizeof(struct topazgpu_dpu_ubwc_info) - 1u;
    assert(MsmValidateEscape(&e) == -22);
    e.size  = sizeof(struct topazgpu_dpu_ubwc_info);
    assert(MsmValidateEscape(&e) == 0);

    /* UBWC MsmExplicitProducer checks */
    struct topazgpu_alloc a;
    memset(&a, 0, sizeof(a));
    a.magic  = TOPAZGPU_ALLOC_MAGIC;
    a.bo     = 7u;
    a.flags  = TOPAZGPU_ALLOC_F_PRESENT | TOPAZGPU_ALLOC_F_UBWC;
    a.width  = 3048u;
    a.height = 2032u;
    a.pitch  = 12288u;
    assert(MsmExplicitProducer(&a, 7u, 25067520u, 42u, 0, 0) == 0); /* unknown format=0 rejected */
    a.format = A740_MPO_FMT_A8R8G8B8;
    assert(MsmExplicitProducer(&a, 7u, 25067520u, 42u, 0, 0) == 1);
    a.format = A740_MPO_FMT_A2B10G10R10;
    assert(MsmExplicitProducer(&a, 7u, 25067520u, 42u, 0, 0) == 1); /* 10-bit A2B10G10R10 UBWC */
    assert(MsmExplicitProducer(&a, 7u, 25067519u, 42u, 0, 0) == 0); /* truncated UBWC BO */
    a.bo_offset = 4096u;
    assert(MsmExplicitProducer(&a, 7u, 25067520u + 4096u, 42u, 0, 0) == 0); /* non-zero offset */
}

/* ---------------- Test 7: 10-bit A2B10G10R10 DX UBWC 4.0 & QSEED4 DX OP_MODE ---------------- */

static void test_10bit_dx_ubwc_and_qseed4(void)
{
    MOCK_MDP mdp;
    A740_MPO_LUT_CACHE lut;
    A740_MPO_HW_IO io = { &mdp, mock_mdp_rd32, mock_mdp_wr32, &lut };
    A740_MPO_FRAME_PLAN prev, plan;
    A740_MPO_COMMIT_RESULT cRes;
    uint32_t v;

    assert(a740_dpu9_ubwc_format_supported(A740_MPO_FMT_A2B10G10R10) == 1);
    assert(a740_dpu9_ubwc_is_10bit_dx(A740_MPO_FMT_A2B10G10R10) == 1);
    assert(a740_dpu9_ubwc_is_10bit_dx(A740_MPO_FMT_A8R8G8B8) == 0);
    /* FP16 (D3DDDIFMT_A16B16G16R16F = 113) is explicitly unsupported on DPU9 UBWC */
    assert(a740_dpu9_ubwc_format_supported(113u) == 0);

    assert(a740_dpu9_src_format_for_d3d(A740_MPO_FMT_A2B10G10R10, 0, 1) == 0x800276FFU);
    assert(a740_dpu9_src_format_for_d3d(A740_MPO_FMT_A2B10G10R10, 1, 1) == 0x800277FFU);
    assert(a740_dpu9_src_format_for_d3d(A740_MPO_FMT_A2B10G10R10, 0, 0) == 0x000276FFU);

    /* 10-bit A2B10G10R10 QSEED4-scaled UBWC: 1920x1080 -> 3048x2032 */
    memset(&mdp, 0, sizeof(mdp));
    memset(&lut, 0, sizeof(lut));
    memset(&prev, 0, sizeof(prev));
    A740_MPO_PLANE_IN p10 = make_ubwc_plane(0u, 1920u, 1080u, 3048u, 2032u,
                                            A740_MPO_FMT_A2B10G10R10, 0x46000000u);
    assert(a740_mpo_plan_frame(&p10, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan, NULL) == 1);
    assert(plan.pipe_count == 2u);
    assert(plan.pipes[0].is_ubwc == 1u && plan.pipes[0].scaler_en == 1u);
    assert(plan.pipes[0].src_format == 0x800276FFU);
    assert(plan.pipes[0].src_unpack == DPU9_UNPACK_UBWC_WZYX);
    /* Mainline dpu_hw_util.c:377: BIT(14) MUST be clear for MSM_FORMAT_IS_DX (10-bit)! */
    assert((plan.pipes[0].qseed_op_mode & (1u << 14)) == 0u);
    assert((plan.pipes[1].qseed_op_mode & (1u << 14)) == 0u);
    a740_mpo_commit_plan(&io, &plan, &prev, 0x80000000u, 0x80000000u, &cRes);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_SSPP_SRC_FORMAT, &v) && v == 0x800276FFU);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG1_OFF + DPU9_MPO_SSPP_SRC_FORMAT, &v) && v == 0x800276FFU);
    assert(mock_mdp_last_write(&mdp, DPU9_MPO_SSPP_VIG0_OFF + DPU9_MPO_VIG_QSEED_BASE + DPU9_MPO_QSEED_OP_MODE, &v) &&
           (v & (1u << 14)) == 0u);

    /* Compare against 8-bit QSEED4: BIT(14) MUST be set! */
    A740_MPO_PLANE_IN p8 = make_ubwc_plane(0u, 1920u, 1080u, 3048u, 2032u,
                                           A740_MPO_FMT_A8R8G8B8, 0x46000000u);
    assert(a740_mpo_plan_frame(&p8, 1u, 3048u, 2032u, 1u, 0u, 0u, 1u, &plan, NULL) == 1);
    assert((plan.pipes[0].qseed_op_mode & (1u << 14)) != 0u);
}

/* ---------------- Test 8: External DP Target 1 (VIG2 / VIG2+VIG3) UBWC 4.0 & teardown ---------------- */

typedef struct {
    struct { uint32_t off; uint32_t val; } writes[256];
    uint32_t  wr_count;
    uint32_t  vig2_err;
    uint32_t  vig3_err;
} MOCK_DP_MDP;

static uint32_t mock_dp_rd32(void *ctx, A740_DP_MMIO_REGION region, uint32_t off)
{
    MOCK_DP_MDP *m = (MOCK_DP_MDP *)ctx;
    assert(region == A740_DP_MMIO_MDP);
    if (off == DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_UBWC_ERROR_STATUS) return m->vig2_err;
    if (off == DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_UBWC_ERROR_STATUS) return m->vig3_err;
    return 0u;
}

static void mock_dp_wr32(void *ctx, A740_DP_MMIO_REGION region, uint32_t off, uint32_t val)
{
    MOCK_DP_MDP *m = (MOCK_DP_MDP *)ctx;
    assert(region == A740_DP_MMIO_MDP);
    if (m->wr_count < 256u) {
        m->writes[m->wr_count].off = off;
        m->writes[m->wr_count].val = val;
        m->wr_count++;
    }
    if (off == DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_UBWC_ERROR_STATUS && (val & DPU9_UBWC_ERR_CLEAR_BIT)) {
        m->vig2_err = 0u;
    }
    if (off == DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_UBWC_ERROR_STATUS && (val & DPU9_UBWC_ERR_CLEAR_BIT)) {
        m->vig3_err = 0u;
    }
}

static int mock_dp_last_write(const MOCK_DP_MDP *m, uint32_t off, uint32_t *out)
{
    for (int i = (int)m->wr_count - 1; i >= 0; i--) {
        if (m->writes[i].off == off) {
            *out = m->writes[i].val;
            return 1;
        }
    }
    return 0;
}

static void test_dp_target1_ubwc_single_and_dual_lm(void)
{
    MOCK_DP_MDP dm;
    A740_DP_HW_IO io;
    A740_DPU9_UBWC_LAYOUT lay;
    A740_UBWC_ERR_STATE err;
    uint32_t v;

    memset(&io, 0, sizeof(io));
    io.ctx  = &dm;
    io.rd32 = mock_dp_rd32;
    io.wr32 = mock_dp_wr32;

    /* 1. Single-LM 1920x1080 UBWC 4.0 on VIG2 */
    memset(&dm, 0, sizeof(dm));
    assert(a740_dpu9_compute_ubwc4_rgb8888(1920u, 1080u, &lay) == 1);
    a740_dpu9_dp_flip_dual_ubwc(&io, 0x48000000u, lay.pixel_offset, lay.pixel_pitch, lay.flag_pitch,
                                1920u, 1080u, a740_dpu9_src_format_for_d3d(A740_MPO_FMT_X8R8G8B8, 0, 1),
                                16u, 0, 1);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_IMG_SIZE, &v) && v == ((1080u << 16) | 1920u));
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_XY, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC0_ADDR, &v) && v == 0x48000000u + lay.pixel_offset);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC2_ADDR, &v) && v == 0x48000000u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_YSTRIDE0, &v) && v == lay.pixel_pitch);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_YSTRIDE1, &v) && v == lay.flag_pitch);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_FORMAT, &v) && v == 0x800236FFU);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_UNPACK_PATTERN, &v) && v == DPU9_UNPACK_UBWC_WZYX);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_UBWC_STATIC_CTRL, &v) && v == DPU9_UBWC_STATIC_CTRL_RGB40);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_FETCH_CONFIG, &v) && v == 0x000C0087U);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_OP_MODE, &v) && v == 0x80000001U);
    assert(mock_dp_last_write(&dm, DPU9_CTL2_OFFSET + DPU9_CTL_FLUSH, &v) && v == (1u << 2));

    /* 2. Dual-LM 4K 3840x2160 10-bit A2B10G10R10 UBWC 4.0 on VIG2+VIG3 */
    memset(&dm, 0, sizeof(dm));
    assert(a740_dpu9_compute_ubwc4_rgb8888(3840u, 2160u, &lay) == 1);
    a740_dpu9_dp_flip_dual_ubwc(&io, 0x50000000u, lay.pixel_offset, lay.pixel_pitch, lay.flag_pitch,
                                3840u, 2160u, a740_dpu9_src_format_for_d3d(A740_MPO_FMT_A2B10G10R10, 0, 1),
                                16u, 1, 1);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_XY, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_XY, &v) && v == 1920u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC0_ADDR, &v) && v == 0x50000000u + lay.pixel_offset);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC0_ADDR, &v) && v == 0x50000000u + lay.pixel_offset);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC2_ADDR, &v) && v == 0x50000000u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC2_ADDR, &v) && v == 0x50000000u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_FORMAT, &v) && v == 0x800276FFU);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_FORMAT, &v) && v == 0x800276FFU);
    assert(mock_dp_last_write(&dm, DPU9_CTL2_OFFSET + DPU9_CTL_FLUSH, &v) && v == ((1u << 2) | (1u << 18)));

    /* 3. Clean UBWC -> Linear teardown on Dual-LM 4K */
    memset(&dm, 0, sizeof(dm));
    a740_dpu9_dp_flip_dual_linear(&io, 0x60000000u, 3840u * 4u, 3840u, 2160u,
                                  DPU9_FMT_XRGB8888, DPU9_UNPACK_BGRX, 1, 1);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_XY, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC0_ADDR, &v) && v == 0x60000000u + 1920u * 4u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC2_ADDR, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC2_ADDR, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG2_OFFSET + DPU9_SSPP_SRC_YSTRIDE1, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_UBWC_STATIC_CTRL, &v) && v == 0u);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_FETCH_CONFIG, &v) && v == DPU9_FETCH_CFG_RESET);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_OP_MODE, &v) && v == DPU9_SRC_OP_PE_OVERRIDE);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_FORMAT, &v) && v == DPU9_FMT_XRGB8888);
    assert(mock_dp_last_write(&dm, DPU9_SSPP_VIG3_OFFSET + DPU9_SSPP_SRC_UNPACK_PATTERN, &v) && v == DPU9_UNPACK_BGRX);

    /* 4. DP VIG2 + VIG3 UBWC error observation, W1C clear & lockout */
    a740_ubwc_err_reset(&err);
    dm.vig2_err = 0x10u;
    dm.vig3_err = 0x20u;
    assert(a740_dpu9_dp_observe_ubwc_errors(&io, 1, &err) == 2u);
    assert(dm.vig2_err == 0u && dm.vig3_err == 0u);
    assert(err.total == 2u && err.per_pipe[A740_UBWC_PIPE_DP_VIG2] == 1u &&
           err.per_pipe[A740_UBWC_PIPE_DP_VIG3] == 1u && err.locked_out == 0u);
    for (uint32_t i = 0u; i < 7u; i++) {
        dm.vig2_err = 0x04u;
        dm.vig3_err = 0x08u;
        assert(a740_dpu9_dp_observe_ubwc_errors(&io, 1, &err) == 2u);
    }
    assert(err.total == A740_UBWC_ERR_LOCKOUT_LIMIT && err.locked_out == 1u);
}

int main(void)
{
    test_mdss_global_ubwc_init();
    test_ubwc4_layout_and_metadata();
    test_dpu9_ubwc_dual_lm_commit_iflip_teardown();
    test_mixed_mpo3_and_qseed4_ubwc();
    test_ubwc_error_observation_and_lockout();
    test_fences_and_escape_abi();
    test_10bit_dx_ubwc_and_qseed4();
    test_dp_target1_ubwc_single_and_dual_lm();
    puts("PASS: DPU9 UBWC 4.0 global init, layout/meta, Dual-LM/MPO3/QSEED4, 10-bit DX, DP VIG2+3, error lockout, multi-ring fences");
    return 0;
}
