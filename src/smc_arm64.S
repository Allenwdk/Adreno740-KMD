/* ARM64 SMCCC primitive for Adreno 740 KMD (Clang/LLVM ARM64 COFF) */
/* VOID A740SmcCall(ULONGLONG Regs[8]) */

    .text
    .align 4
    .global A740SmcCall
    .seh_proc A740SmcCall
A740SmcCall:
    stp     fp, lr, [sp, #-32]!
    .seh_save_fplr_x 32
    mov     fp, sp
    .seh_set_fp
    str     x19, [sp, #16]
    .seh_save_reg x19, 16
    .seh_endprologue

    mov     x19, x0
    ldp     x0, x1, [x19, #0]
    ldp     x2, x3, [x19, #16]
    ldp     x4, x5, [x19, #32]
    ldp     x6, x7, [x19, #48]
    smc     #0
    stp     x0, x1, [x19, #0]
    stp     x2, x3, [x19, #16]
    stp     x4, x5, [x19, #32]
    stp     x6, x7, [x19, #48]
    .seh_startepilogue
    ldr     x19, [sp, #16]
    .seh_save_reg x19, 16
    ldp     fp, lr, [sp], #32
    .seh_save_fplr_x 32
    .seh_endepilogue
    ret
    .seh_endproc
