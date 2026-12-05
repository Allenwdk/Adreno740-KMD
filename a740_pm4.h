#pragma once
/*
 * a740_pm4.h - Native Adreno 740 (GEN7_2_1) PM4 Type-4 / Type-7 Packet Emitter
 * Used directly by WinAdreno740 KMD and native D3D12 UMD (zero translation layer).
 */
#include <stdint.h>
#include <stddef.h>

#define PM4_TYPE4_PKT           (4U << 28)
#define PM4_TYPE7_PKT           (7U << 28)

/* Core A7xx CP opcodes (verified against Freedreno/Turnip & AdrenoPM4) */
#define CP_NOP                  0x10U
#define CP_WAIT_MEM_WRITES      0x12U
#define CP_WAIT_FOR_ME          0x13U
#define CP_WAIT_FOR_IDLE        0x26U
#define CP_WAIT_REG_MEM         0x3CU
#define CP_MEM_WRITE            0x3DU
#define CP_INDIRECT_BUFFER      0x3FU
#define CP_EVENT_WRITE          0x46U
#define CP_EVENT_WRITE7         0x6CU
#define CP_DRAW_INDX_OFFSET     0x38U
#define CP_EXEC_CS              0x33U
#define CP_SET_MARKER           0x65U
#define CP_SET_DRAW_STATE       0x43U
#define CP_BLIT                 0x2CU

/* Odd-parity helper required by Adreno A6xx/A7xx CP packet headers */
static inline uint32_t pm4_odd_parity_bit(uint32_t v) {
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    v &= 0xFU;
    return (0x6996U >> v) & 1U;
}

static inline uint32_t pm4_type4_hdr(uint32_t reg, uint32_t count) {
    return PM4_TYPE4_PKT
        | (count & 0x7FU)
        | (pm4_odd_parity_bit(count & 0x7FU) << 7)
        | ((reg & 0x3FFFFU) << 8)
        | (pm4_odd_parity_bit(reg & 0x3FFFFU) << 27);
}

static inline uint32_t pm4_type7_hdr(uint32_t opcode, uint32_t count) {
    return PM4_TYPE7_PKT
        | (count & 0x7FFFU)
        | (pm4_odd_parity_bit(count & 0x7FFFU) << 15)
        | ((opcode & 0x7FU) << 16)
        | (pm4_odd_parity_bit(opcode & 0x7FU) << 23);
}

typedef struct pm4_ring {
    uint32_t *buf;
    uint32_t  cap_dwords;
    uint32_t  len_dwords;
} pm4_ring_t;

static inline int pm4_emit(pm4_ring_t *r, uint32_t dw) {
    if (r->len_dwords >= r->cap_dwords) return -1;
    r->buf[r->len_dwords++] = dw;
    return 0;
}

static inline int pm4_emit_reg(pm4_ring_t *r, uint32_t reg, uint32_t val) {
    if (r->len_dwords + 2 > r->cap_dwords) return -1;
    r->buf[r->len_dwords++] = pm4_type4_hdr(reg, 1);
    r->buf[r->len_dwords++] = val;
    return 0;
}

static inline int pm4_emit_mem_write(pm4_ring_t *r, uint64_t gpu_va, uint32_t val) {
    if (r->len_dwords + 4 > r->cap_dwords) return -1;
    r->buf[r->len_dwords++] = pm4_type7_hdr(CP_MEM_WRITE, 3);
    r->buf[r->len_dwords++] = (uint32_t)(gpu_va & 0xFFFFFFFFULL);
    r->buf[r->len_dwords++] = (uint32_t)(gpu_va >> 32);
    r->buf[r->len_dwords++] = val;
    return 0;
}

static inline int pm4_emit_wait_for_idle(pm4_ring_t *r) {
    return pm4_emit(r, pm4_type7_hdr(CP_WAIT_FOR_IDLE, 0));
}

static inline int pm4_emit_indirect_buffer(pm4_ring_t *r, uint64_t ib_va, uint32_t dwords) {
    if (r->len_dwords + 4 > r->cap_dwords) return -1;
    r->buf[r->len_dwords++] = pm4_type7_hdr(CP_INDIRECT_BUFFER, 3);
    r->buf[r->len_dwords++] = (uint32_t)(ib_va & 0xFFFFFFFFULL);
    r->buf[r->len_dwords++] = (uint32_t)(ib_va >> 32);
    r->buf[r->len_dwords++] = dwords;
    return 0;
}
