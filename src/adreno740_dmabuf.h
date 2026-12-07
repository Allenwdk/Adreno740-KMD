/*
 * adreno740_dmabuf.h - Cross-Driver Kernel DMA-BUF GEM Export ABI
 *
 * Mirrors Linux dma-buf (drm_gem_prime_export / dma_buf_attach / dma_buf_map_attachment)
 * on Windows ARM64 using a named kernel callback object (\Callback\Adreno740GemDmaBuf).
 * Allows hardware engines (e.g. QcomIris VPU) to pin an Adreno 740 GEM BO's physical
 * pages (PMDL) directly into their own SMMU for true zero-copy cross-engine DMA.
 */
#pragma once

#define A740_DMABUF_CALLBACK_NAME   L"\\Callback\\Adreno740GemDmaBuf"
#define A740_DMABUF_MAGIC           0x41374442u /* 'A7DB' */
#define A740_DMABUF_VERSION         1u

#define A740_DMABUF_OP_PIN          1u /* Input: GemHandle, OwnerProcess -> Output: OutMdl, OutSize, OutFlags, OutCookie */
#define A740_DMABUF_OP_UNPIN        2u /* Input: GemHandle, Cookie -> releases reference */

/* Mirrors MSM_BO_CACHED / MSM_BO_WC from adreno740_escape.h */
#define A740_DMABUF_FLAG_CACHED     0x00010000u
#define A740_DMABUF_FLAG_WC         0x00020000u

typedef struct _A740_DMABUF_REQ {
    unsigned int       Magic;        /* Must be A740_DMABUF_MAGIC */
    unsigned int       Version;      /* Must be A740_DMABUF_VERSION */
    unsigned int       Op;           /* A740_DMABUF_OP_* */
    unsigned int       GemHandle;    /* Adreno740 GEM BO handle (from Turnip OPAQUE_WIN32_KMT) */
    void              *OwnerProcess; /* PEPROCESS of calling process (for ownership validation) */
    void              *Cookie;       /* In (UNPIN) / Out (PIN): opaque A740_BO* token */
    void              *OutMdl;       /* Out (PIN): PMDL backing physical pages (4KB page-aligned) */
    unsigned long long OutSize;      /* Out (PIN): BO byte size */
    unsigned int       OutFlags;     /* Out (PIN): BO cache flags (A740_DMABUF_FLAG_*) */
    int                OutStatus;    /* Out: NTSTATUS (0 = STATUS_SUCCESS, negative = error) */
} A740_DMABUF_REQ;
