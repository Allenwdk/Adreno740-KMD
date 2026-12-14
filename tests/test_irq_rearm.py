#!/usr/bin/env python3
"""Verify actual SM7675 interrupt recovery with a distributor register model."""
from kernel_host import SRC, routine, run_host_test


def main() -> None:
    source = (SRC / "hw.c").read_text()
    sample_end = source.index("} A740_IRQ_SAMPLE;")
    sample_start = source.rindex("typedef struct {", 0, sample_end)
    platform = (SRC / "uke_a732_cfg.h").read_text().splitlines(keepends=True)
    lines = "".join(line for line in platform if line.startswith(("#define UKE_KGSL_GSI ", "#define UKE_DPU_GSI ")))
    code = PRELUDE + lines + source[sample_start:sample_end] + "} A740_IRQ_SAMPLE;\n"
    code += source[source.index("#define UKE_GICD_ICPENDR"):source.index("static BOOLEAN HwStalledSpi(")]
    for signature in ("static VOID HwReadGicSpiState(", "static VOID HwReadGicSpiDetail(",
                      "static BOOLEAN HwStalledSpi(", "static VOID HwSampleSpi(",
                      "static NTSTATUS HwClearMaskedSpi(", "BOOLEAN HwDpuIrqPending(",
                      "NTSTATUS HwClearStaleDpuPending("):
        code += routine(source, signature)
    run_host_test("irq-rearm", code + CASES)


PRELUDE = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ADRENO_TARGET_UKE 1
#define A740_GIC_INTID_GPU UKE_KGSL_GSI
#define A740_GIC_INTID_MDSS UKE_DPU_GSI
#define NT_ASSERT assert
#define FALSE 0
enum { STATUS_SUCCESS, STATUS_NOT_FOUND, STATUS_DEVICE_BUSY, STATUS_DEVICE_NOT_READY };
typedef int BOOLEAN, NTSTATUS;
typedef void VOID;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
static ULONG regs[0x8000 / 4], *g_Gicd = regs;
static unsigned online = 1, refs, writes, stuck, target, barriers;
static BOOLEAN HwEnterRuntime(void) { refs += online; return online; }
static VOID HwLeaveRuntime(void) { assert(refs == 1); --refs; }
static VOID DsbSy(void) { ++barriers; }
static ULONG R32(const ULONG *base, ULONG offset)
{
    assert(base == regs && offset % 4 == 0 && offset < sizeof regs);
    return base[offset / 4];
}
static VOID W32(ULONG *base, ULONG offset, ULONG value)
{
    assert(base == regs && barriers && offset == 0x280 + 4 * (target / 32));
    assert(value == (1u << (target % 32)));
    ++writes;
    if (!stuck) base[(offset - 0x80) / 4] &= ~value;
}
"""

CASES = r"""
static void setup(unsigned id)
{
    memset(regs, 0, sizeof regs);
    regs[0] = 0xd2;
    target = id;
    writes = barriers = stuck = 0;
    const unsigned word = id / 32, bit = 1u << (id % 32);
    regs[0x080 / 4 + word] = bit;
    regs[0x100 / 4 + word] = bit;
    regs[0x200 / 4 + word] = bit | (bit >> 1);
}

int main(void)
{
    unsigned word = UKE_DPU_GSI / 32, bit = 1u << (UKE_DPU_GSI % 32);
    setup(UKE_DPU_GSI);
    assert(HwDpuIrqPending());
    assert(HwClearStaleDpuPending() == STATUS_SUCCESS);
    assert(writes == 1 && barriers == 2 && regs[0x200 / 4 + word] == (bit >> 1));
    assert(!HwDpuIrqPending() && !refs);
    assert(HwClearStaleDpuPending() == STATUS_NOT_FOUND && writes == 1);
    for (unsigned i = 0; i < 7; ++i) {
        setup(UKE_DPU_GSI);
        assert(HwDpuIrqPending());
        switch (i) {
            case 0: regs[0x300 / 4 + word] |= bit; break;
            case 1: regs[0x100 / 4 + word] = 0; break;
            case 2: regs[0x200 / 4 + word] = 0; break;
            case 3: regs[0x080 / 4 + word] = 0; break;
            case 4: regs[0xc00 / 4 + target / 16] = 2u << (2 * (target % 16)); break;
            case 5: regs[0] |= 1u << 31; break;
            case 6: g_Gicd = NULL; break;
        }
        assert(HwClearStaleDpuPending() == STATUS_NOT_FOUND);
        assert(!writes && !refs && !HwDpuIrqPending());
        g_Gicd = regs;
    }
    setup(UKE_DPU_GSI);
    online = 0;
    assert(!HwDpuIrqPending() && HwClearStaleDpuPending() == STATUS_DEVICE_NOT_READY);
    assert(!refs && !writes && !barriers);
    online = 1;
    stuck = 1;
    assert(HwClearStaleDpuPending() == STATUS_DEVICE_BUSY);
    assert(writes == 1 && !refs);
    setup(UKE_KGSL_GSI);
    assert(HwClearMaskedSpi(UKE_KGSL_GSI) == STATUS_SUCCESS && writes == 1);
    puts("PASS: isolated KGSL/MDSS pending clear, concurrent ISR, level and S4 gates");
    return 0;
}
"""


if __name__ == "__main__":
    main()
