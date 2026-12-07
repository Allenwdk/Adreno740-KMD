/*
 * a740_llcc.h - SM8550 Last Level Cache Controller (LLCC) + Adreno 740 GBIF SCACHE
 * activation, aligned 1:1 with Linux mainline:
 *   - drivers/soc/qcom/llcc-qcom.c (sm8550_data, llcc_v2_1_reg_offset, llcc_update_act_ctrl)
 *   - drivers/gpu/drm/msm/adreno/a6xx_gpu.c (a7xx_llc_activate)
 *   - drivers/gpu/drm/msm/registers/adreno/a6xx.xml (GBIF_SCACHE_CNTL0=0x3c01, CNTL1=0x3c02)
 *
 * Host-testable with zero WDK dependencies (uses caller-supplied MMIO read/write callbacks).
 */
#ifndef A740_LLCC_H
#define A740_LLCC_H

#include <stdint.h>
#include <stddef.h>

/* SM8550 LLCC physical addresses (from sheng.dtb system-cache-controller@25000000) */
#define A740_PA_LLCC0               0x25000000ULL
#define A740_PA_LLCC_BCAST          0x25800000ULL
#define A740_PA_LLCC_BCAST_AND      0x25A00000ULL
#define A740_SZ_LLCC_MMIO           0x00040000UL  /* Covers 0x00000..0x3FFFF (ACT + ATTR + COMMON) */

/* LLCC v2.1 / v4.1 register offsets (llcc-qcom.c) */
#define LLCC_COMMON_HW_INFO         0x00034000u
#define LLCC_COMMON_STATUS0         0x0003400Cu
#define LLCC_LB_CNT_SHIFT           28u
#define LLCC_LB_CNT_MASK            0xFu

#define LLCC_TRP_ACT_CTRLn(n)       ((uint32_t)(n) * 0x1000u)
#define LLCC_TRP_STATUSn(n)         (0x0004u + (uint32_t)(n) * 0x1000u)
#define LLCC_TRP_ACT_CLEARn(n)      (0x0008u + (uint32_t)(n) * 0x1000u)

#define LLCC_TRP_ATTR0_CFGn(n)      (0x21000u + 8u * (uint32_t)(n))
#define LLCC_TRP_ATTR1_CFGn(n)      (0x21004u + 8u * (uint32_t)(n))
#define LLCC_TRP_ATTR2_CFGn(n)      (0x21100u + 4u * (uint32_t)(n))
#define LLCC_TRP_SCID_DIS_CAP_ALLOC 0x21F00u
#define LLCC_TRP_ALGO_CFG1          0x21F0Cu
#define LLCC_TRP_ALGO_CFG2          0x21F10u
#define LLCC_TRP_ALGO_CFG3          0x21F14u
#define LLCC_TRP_ALGO_CFG4          0x21F18u
#define LLCC_TRP_ALGO_CFG5          0x21F1Cu
#define LLCC_TRP_WRSC_EN            0x21F20u
#define LLCC_TRP_ALGO_CFG6          0x21F24u
#define LLCC_TRP_ALGO_CFG7          0x21F28u
#define LLCC_TRP_WRSC_CACHEABLE_EN  0x21F2Cu
#define LLCC_TRP_ALGO_CFG8          0x21F30u

/* Activation control & status bits (llcc-qcom.c) */
#define LLCC_ACT_CTRL_ACT_TRIG          (1u << 0)
#define LLCC_ACT_CTRL_OPCODE_SHIFT      1u
#define LLCC_ACT_CTRL_OPCODE_ACTIVATE   (1u << LLCC_ACT_CTRL_OPCODE_SHIFT) /* 0x2 */
#define LLCC_ACT_CTRL_OPCODE_DEACTIVATE (2u << LLCC_ACT_CTRL_OPCODE_SHIFT) /* 0x4 */
#define LLCC_STATUS_DEACTIVATE          (1u << 1)
#define LLCC_STATUS_ACT_COMPLETE        (1u << 4)
#define LLCC_ACT_CLEAR                  (1u << 0)

#define LLCC_VERSION_2_0_0_0        0x02000000u
#define LLCC_VERSION_2_1_0_0        0x02010000u
#define LLCC_VERSION_4_1_0_0        0x04010000u
#define LLCC_VERSION_5_0_0_0        0x05000000u

/* SM8550 GPU LLCC slice IDs & capacities (sm8550_data[] in llcc-qcom.c) */
#define SM8550_LLCC_SLICE_GPU       9u      /* 3096 KiB, prio=1, bonus_ways=0xffffff, wrsc+cacheable */
#define SM8550_LLCC_SLICE_GPU_KB    3096u
#define SM8550_LLCC_SLICE_GPUHTW    11u     /* 512 KiB, prio=1, fixed_size=1, bonus_ways=0xffffff */
#define SM8550_LLCC_SLICE_GPUHTW_KB 512u
#define SM8550_LLCC_BONUS_WAYS      0x00FFFFFFu

/* SM7675 (Cliffs / uke) LLCC v5.0 GPU slice IDs & capacities (cliffs7_data[] / UkeGpuSystemCache.h) */
#define SM7675_PA_LLCC_BANK_STRIDE  0x00200000ULL
#define SM7675_LLCC_MAX_BANKS       4u
#define SM7675_LLCC_SLICE_GPU       9u      /* 3200 KiB, prio=1, bonus_ways=0x3fff, wrsc+cacheable */
#define SM7675_LLCC_SLICE_GPU_KB    3200u
#define SM7675_LLCC_SLICE_GPUHTW    11u     /* 256 KiB, prio=1, fixed_size=1, bonus_ways=0x3fff */
#define SM7675_LLCC_SLICE_GPUHTW_KB 256u
#define SM7675_LLCC_BONUS_WAYS      0x00003FFFu

#ifdef ADRENO_TARGET_UKE
#define A740_LLCC_SLICE_GPU         SM7675_LLCC_SLICE_GPU
#define A740_LLCC_SLICE_GPU_KB      SM7675_LLCC_SLICE_GPU_KB
#define A740_LLCC_SLICE_GPUHTW      SM7675_LLCC_SLICE_GPUHTW
#define A740_LLCC_SLICE_GPUHTW_KB   SM7675_LLCC_SLICE_GPUHTW_KB
#define A740_LLCC_BONUS_WAYS        SM7675_LLCC_BONUS_WAYS
#else
#define A740_LLCC_SLICE_GPU         SM8550_LLCC_SLICE_GPU
#define A740_LLCC_SLICE_GPU_KB      SM8550_LLCC_SLICE_GPU_KB
#define A740_LLCC_SLICE_GPUHTW      SM8550_LLCC_SLICE_GPUHTW
#define A740_LLCC_SLICE_GPUHTW_KB   SM8550_LLCC_SLICE_GPUHTW_KB
#define A740_LLCC_BONUS_WAYS        SM8550_LLCC_BONUS_WAYS
#endif

/* Adreno A740 GBIF System Cache registers (dword offsets, a6xx.xml) */
#define A740_REG_GBIF_SCACHE_CNTL0  0x3C01u
#define A740_REG_GBIF_SCACHE_CNTL1  0x3C02u

/* Compute exact a7xx_llc_activate GBIF_SCACHE_CNTL0 / CNTL1 values */
static inline uint32_t A740LlcGbifCntl0(uint32_t gpuScid)
{
    uint32_t s = gpuScid & 0x1Fu;
    return (s << 10) | (1u << 8);
}

static inline uint32_t A740LlcGbifCntl1(uint32_t gpuScid)
{
    uint32_t s = gpuScid & 0x1Fu;
    return (s << 25) | (s << 20) | (s << 15) | (s << 10) | (s << 5) | s;
}

typedef struct _A740_LLCC_OPS {
    void     *Ctx;
    uint32_t (*ReadLlcc0)(void *ctx, uint32_t off);
    uint32_t (*ReadBcast)(void *ctx, uint32_t off);
    void     (*WriteBcast)(void *ctx, uint32_t off, uint32_t val);
    uint32_t (*ReadBcastAnd)(void *ctx, uint32_t off);
    void     (*StallUs)(void *ctx, uint32_t us);
    /* Optional per-bank reader (used for SM7675 LLCC v5.0 per-bank polling & ATTR reads). */
    uint32_t (*ReadBank)(void *ctx, uint32_t bank, uint32_t off);
} A740_LLCC_OPS;

typedef struct _A740_LLCC_CONFIG {
    uint32_t GpuSliceId;
    uint32_t GpuCapKb;
    uint32_t HtwSliceId;
    uint32_t HtwCapKb;
    uint32_t BonusWays;
} A740_LLCC_CONFIG;

typedef struct _A740_LLCC_STATE {
    uint32_t Version;
    uint32_t NumBanks;
    uint32_t GpuAttr0;
    uint32_t GpuAttr1;
    uint32_t GpuAttr2;
    uint32_t HtwAttr1;
    uint32_t GpuStatusBefore;
    uint32_t GpuStatusAfter;
    uint32_t HtwStatusBefore;
    uint32_t HtwStatusAfter;
    int      GpuProgrammed;
    int      HtwProgrammed;
    int      GpuActive;
    int      HtwActive;
} A740_LLCC_STATE;

static inline uint32_t A740LlcReadReg(const A740_LLCC_OPS *ops, uint32_t off)
{
    if (ops->ReadBank != NULL) {
        return ops->ReadBank(ops->Ctx, 0u, off);
    }
    return ops->ReadBcast(ops->Ctx, off);
}

static inline int A740LlcAllBanksMatchStatus(const A740_LLCC_OPS *ops, uint32_t numBanks,
                                            uint32_t statusOff, uint32_t requireSet,
                                            uint32_t requireClear)
{
    if (ops->ReadBank != NULL && numBanks > 0u) {
        for (uint32_t b = 0u; b < numBanks; b++) {
            uint32_t st = ops->ReadBank(ops->Ctx, b, statusOff);
            if ((st & requireSet) != requireSet || (st & requireClear) != 0u) {
                return 0;
            }
        }
        return 1;
    }
    {
        uint32_t st = ops->ReadBcast(ops->Ctx, statusOff);
        return ((st & requireSet) == requireSet && (st & requireClear) == 0u) ? 1 : 0;
    }
}

static inline int A740LlcPollActCompleteBanks(const A740_LLCC_OPS *ops, uint32_t numBanks,
                                              uint32_t sid, uint32_t version,
                                              uint32_t waitMaskClear)
{
    uint32_t statusOff = LLCC_TRP_STATUSn(sid);
    if (ops->ReadBank != NULL && numBanks > 0u && version >= LLCC_VERSION_4_1_0_0) {
        int done = 0;
        for (uint32_t i = 0; i < 1000u; i++) {
            if (A740LlcAllBanksMatchStatus(ops, numBanks, statusOff,
                                           LLCC_STATUS_ACT_COMPLETE, waitMaskClear)) {
                done = 1;
                break;
            }
            if (ops->StallUs) ops->StallUs(ops->Ctx, 10u);
        }
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ACT_CLEARn(sid), LLCC_ACT_CLEAR);
        return done;
    }

    if (version >= LLCC_VERSION_4_1_0_0) {
        int done = 0;
        for (uint32_t i = 0; i < 1000u; i++) {
            uint32_t st = ops->ReadBcastAnd ? ops->ReadBcastAnd(ops->Ctx, statusOff)
                                            : ops->ReadBcast(ops->Ctx, statusOff);
            if ((st & LLCC_STATUS_ACT_COMPLETE) != 0u) {
                done = 1;
                break;
            }
            if (ops->StallUs) ops->StallUs(ops->Ctx, 10u);
        }
        if (!done) return 0;
    }

    int cleared = 0;
    for (uint32_t i = 0; i < 1000u; i++) {
        uint32_t st = A740LlcReadReg(ops, statusOff);
        if ((st & waitMaskClear) == 0u) {
            cleared = 1;
            break;
        }
        if (ops->StallUs) ops->StallUs(ops->Ctx, 10u);
    }
    if (!cleared) return 0;

    if (version >= LLCC_VERSION_4_1_0_0) {
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ACT_CLEARn(sid), LLCC_ACT_CLEAR);
    }
    return 1;
}

static inline int A740LlcPollActComplete(const A740_LLCC_OPS *ops, uint32_t sid,
                                         uint32_t version, uint32_t waitMaskClear)
{
    return A740LlcPollActCompleteBanks(ops, 0u, sid, version, waitMaskClear);
}

static inline int A740LlcActivateSliceBanks(const A740_LLCC_OPS *ops, uint32_t numBanks,
                                            uint32_t sid, uint32_t version)
{
    uint32_t actOff = LLCC_TRP_ACT_CTRLn(sid);
    uint32_t val = LLCC_ACT_CTRL_OPCODE_ACTIVATE;

    if (version >= LLCC_VERSION_4_1_0_0 && ops->ReadBank != NULL) {
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ACT_CLEARn(sid), LLCC_ACT_CLEAR);
    }
    /* Set trigger then clear trigger, matching llcc_update_act_ctrl() */
    ops->WriteBcast(ops->Ctx, actOff, val | LLCC_ACT_CTRL_ACT_TRIG);
    ops->WriteBcast(ops->Ctx, actOff, val);

    return A740LlcPollActCompleteBanks(ops, numBanks, sid, version, LLCC_STATUS_DEACTIVATE);
}

static inline int A740LlcActivateSlice(const A740_LLCC_OPS *ops, uint32_t sid, uint32_t version)
{
    return A740LlcActivateSliceBanks(ops, 0u, sid, version);
}

static inline int A740LlcDeactivateSlice(const A740_LLCC_OPS *ops, uint32_t sid, uint32_t version)
{
    uint32_t actOff = LLCC_TRP_ACT_CTRLn(sid);
    uint32_t val = LLCC_ACT_CTRL_OPCODE_DEACTIVATE;

    ops->WriteBcast(ops->Ctx, actOff, val | LLCC_ACT_CTRL_ACT_TRIG);
    ops->WriteBcast(ops->Ctx, actOff, val);

    /* Wait for ACT_COMPLETE and ACTIVE bit (BIT(0)) clear */
    return A740LlcPollActComplete(ops, sid, version, (1u << 0));
}

static inline void A740LlcProgramSliceIfUninit(const A740_LLCC_OPS *ops, uint32_t version,
                                               uint32_t numBanks, uint32_t sid,
                                               uint32_t maxCapKb, uint32_t priority,
                                               uint32_t fixedSize, uint32_t bonusWays,
                                               uint32_t wrscEn, uint32_t wrscCacheable,
                                               int *didProgram)
{
    uint32_t curAttr1 = A740LlcReadReg(ops, LLCC_TRP_ATTR1_CFGn(sid));
    uint32_t curAttr2 = (version >= LLCC_VERSION_4_1_0_0)
                        ? A740LlcReadReg(ops, LLCC_TRP_ATTR2_CFGn(sid))
                        : 0u;
    /* If XBL already programmed the SoC SCT for this slice, preserve it without touching
     * potentially XPU-protected ATTR registers! */
    if (curAttr1 != 0u || curAttr2 != 0u) {
        if (didProgram) *didProgram = 0;
        return;
    }

    uint32_t capLines = ((maxCapKb * 1024u) / numBanks) >> 6;
    uint32_t attr1 = ((fixedSize & 1u) << 3) | ((priority & 0x7u) << 4) | (capLines << 16);
    ops->WriteBcast(ops->Ctx, LLCC_TRP_ATTR1_CFGn(sid), attr1);
    if (version >= LLCC_VERSION_4_1_0_0) {
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ATTR0_CFGn(sid), 0u);
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ATTR2_CFGn(sid), bonusWays);
    } else {
        ops->WriteBcast(ops->Ctx, LLCC_TRP_ATTR0_CFGn(sid), (bonusWays & 0xFFFFu) << 16);
    }
    if (version >= LLCC_VERSION_2_0_0_0) {
        uint32_t v = A740LlcReadReg(ops, LLCC_TRP_WRSC_EN);
        v = wrscEn ? (v | (1u << sid)) : (v & ~(1u << sid));
        ops->WriteBcast(ops->Ctx, LLCC_TRP_WRSC_EN, v);
    }
    if (version >= LLCC_VERSION_2_1_0_0) {
        uint32_t v = A740LlcReadReg(ops, LLCC_TRP_WRSC_CACHEABLE_EN);
        v = wrscCacheable ? (v | (1u << sid)) : (v & ~(1u << sid));
        ops->WriteBcast(ops->Ctx, LLCC_TRP_WRSC_CACHEABLE_EN, v);
    }
    /* Match Linux _qcom_llcc_cfg_program (dis_cap_alloc=0, algo_cfg1..8=0) */
    {
        static const uint32_t kClrRegs[9] = {
            LLCC_TRP_SCID_DIS_CAP_ALLOC,
            LLCC_TRP_ALGO_CFG1, LLCC_TRP_ALGO_CFG2, LLCC_TRP_ALGO_CFG3, LLCC_TRP_ALGO_CFG4,
            LLCC_TRP_ALGO_CFG5, LLCC_TRP_ALGO_CFG6, LLCC_TRP_ALGO_CFG7, LLCC_TRP_ALGO_CFG8,
        };
        uint32_t nClr = (version >= LLCC_VERSION_4_1_0_0) ? 9u : 1u;
        for (uint32_t i = 0; i < nClr; i++) {
            uint32_t v = A740LlcReadReg(ops, kClrRegs[i]);
            ops->WriteBcast(ops->Ctx, kClrRegs[i], v & ~(1u << sid));
        }
    }
    if (didProgram) *didProgram = 1;
}

/*
 * Probe LLCC hardware, ensure GPU & GPUHTW slices are configured and activated
 * per cfg. Safe no-op if LLCC version or bank count is invalid.
 */
static inline int A740LlcInitAndActivateCfg(const A740_LLCC_OPS *ops,
                                            const A740_LLCC_CONFIG *cfg,
                                            A740_LLCC_STATE *st)
{
    if (!ops || !ops->ReadLlcc0 || !ops->WriteBcast || !cfg || !st) return 0;
    if (!ops->ReadBcast && !ops->ReadBank) return 0;

    st->Version = ops->ReadLlcc0(ops->Ctx, LLCC_COMMON_HW_INFO);
    if (st->Version == 0u || st->Version == 0xFFFFFFFFu) {
        st->Version = A740LlcReadReg(ops, LLCC_COMMON_HW_INFO);
    }
    st->NumBanks = (ops->ReadLlcc0(ops->Ctx, LLCC_COMMON_STATUS0) >> LLCC_LB_CNT_SHIFT) & LLCC_LB_CNT_MASK;
    st->GpuProgrammed = 0;
    st->HtwProgrammed = 0;
    st->GpuActive = 0;
    st->HtwActive = 0;

    /* Sanity check: reject dead/unclocked/0xFFFFFFFF MMIO or bogus bank count */
    if (st->Version == 0u || st->Version == 0xFFFFFFFFu || st->Version < LLCC_VERSION_2_0_0_0 ||
        st->NumBanks == 0u || st->NumBanks > 8u) {
        return 0;
    }

    st->GpuAttr0 = A740LlcReadReg(ops, LLCC_TRP_ATTR0_CFGn(cfg->GpuSliceId));
    st->GpuAttr1 = A740LlcReadReg(ops, LLCC_TRP_ATTR1_CFGn(cfg->GpuSliceId));
    st->GpuAttr2 = (st->Version >= LLCC_VERSION_4_1_0_0)
                   ? A740LlcReadReg(ops, LLCC_TRP_ATTR2_CFGn(cfg->GpuSliceId))
                   : 0u;
    st->HtwAttr1 = A740LlcReadReg(ops, LLCC_TRP_ATTR1_CFGn(cfg->HtwSliceId));
    st->GpuStatusBefore = A740LlcReadReg(ops, LLCC_TRP_STATUSn(cfg->GpuSliceId));
    st->HtwStatusBefore = A740LlcReadReg(ops, LLCC_TRP_STATUSn(cfg->HtwSliceId));

    /* Program slice attributes only if XBL left them zeroed */
    A740LlcProgramSliceIfUninit(ops, st->Version, st->NumBanks,
                                cfg->GpuSliceId, cfg->GpuCapKb,
                                1u, 0u, cfg->BonusWays, 1u, 1u, &st->GpuProgrammed);
    A740LlcProgramSliceIfUninit(ops, st->Version, st->NumBanks,
                                cfg->HtwSliceId, cfg->HtwCapKb,
                                1u, 1u, cfg->BonusWays, 0u, 0u, &st->HtwProgrammed);

    /* Activate GPU slice */
    if (A740LlcAllBanksMatchStatus(ops, st->NumBanks, LLCC_TRP_STATUSn(cfg->GpuSliceId),
                                   1u, LLCC_STATUS_DEACTIVATE)) {
        st->GpuActive = 1;
    } else {
        st->GpuActive = A740LlcActivateSliceBanks(ops, st->NumBanks, cfg->GpuSliceId, st->Version);
    }

    /* Activate GPUHTW slice */
    if (A740LlcAllBanksMatchStatus(ops, st->NumBanks, LLCC_TRP_STATUSn(cfg->HtwSliceId),
                                   1u, LLCC_STATUS_DEACTIVATE)) {
        st->HtwActive = 1;
    } else {
        st->HtwActive = A740LlcActivateSliceBanks(ops, st->NumBanks, cfg->HtwSliceId, st->Version);
    }

    st->GpuStatusAfter = A740LlcReadReg(ops, LLCC_TRP_STATUSn(cfg->GpuSliceId));
    st->HtwStatusAfter = A740LlcReadReg(ops, LLCC_TRP_STATUSn(cfg->HtwSliceId));
    return st->GpuActive;
}

static inline int A740LlcInitAndActivate(const A740_LLCC_OPS *ops, A740_LLCC_STATE *st)
{
    static const A740_LLCC_CONFIG kDefCfg = {
        A740_LLCC_SLICE_GPU,
        A740_LLCC_SLICE_GPU_KB,
        A740_LLCC_SLICE_GPUHTW,
        A740_LLCC_SLICE_GPUHTW_KB,
        A740_LLCC_BONUS_WAYS,
    };
    return A740LlcInitAndActivateCfg(ops, &kDefCfg, st);
}

#endif /* A740_LLCC_H */
