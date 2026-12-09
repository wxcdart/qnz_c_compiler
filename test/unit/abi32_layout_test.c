/* Host-side check of the 32-bit call ABI layer (src/zero_cc/ir/lowering/abi32.h).
 * Expected positions come from the AAPCS32 VFP rules and from the layouts
 * riscv32-linux-musl-gcc (ilp32) produces for the same signatures. */
#include <stdio.h>
#include "zero_cc/ir/lowering/abi32.h"

static int fails;

#define I32 {ABI32_INT32, 4, 4}
#define I64 {ABI32_INT64, 8, 8}
#define F32 {ABI32_FP32, 4, 4}
#define F64 {ABI32_FP64, 8, 8}

static void expect(const char *name, const Abi32Assign *a, int i,
                   Abi32LocKind k, int first, int nregs, uint32_t off) {
    const Abi32Loc *l = &a->locs[i];
    if (l->kind != k || l->first != first || l->nregs != nregs || l->offset != off) {
        printf("FAIL %s arg %d: got kind=%d first=%d nregs=%d off=%u\n", name, i,
               (int)l->kind, l->first, l->nregs, l->offset);
        fails++;
    }
}

static void expect_total(const char *name, const Abi32Assign *a, uint32_t stack) {
    if (a->stack_bytes != stack) {
        printf("FAIL %s stack_bytes: got %u want %u\n", name, a->stack_bytes, stack);
        fails++;
    }
}

int main(void) {
    Abi32Assign a;
    {   /* int, schar, short, schar, ull, double, short, ushort, ll */
        Abi32Arg v[] = {I32, I32, I32, I32, I64, F64, I32, I32, I64};
        abi32_assign(ABI32_ISA_AARCH32, v, 9, 0, 0, &a);
        expect("a32-mixed", &a, 0, ABI32_LOC_CORE, 0, 1, 0);
        expect("a32-mixed", &a, 3, ABI32_LOC_CORE, 3, 1, 0);
        expect("a32-mixed", &a, 4, ABI32_LOC_STACK, 0, 0, 0);
        expect("a32-mixed", &a, 5, ABI32_LOC_VFP_D, 0, 0, 0);
        expect("a32-mixed", &a, 6, ABI32_LOC_STACK, 0, 0, 8);
        expect("a32-mixed", &a, 7, ABI32_LOC_STACK, 0, 0, 12);
        expect("a32-mixed", &a, 8, ABI32_LOC_STACK, 0, 0, 16);
        expect_total("a32-mixed", &a, 24);
    }
    {   /* fuzzer aarch32_call_1: floats back-fill s4 and s5 */
        Abi32Arg v[] = {I32, F64, I32, F64, I64, F32, I32, I64, F32, I32};
        abi32_assign(ABI32_ISA_AARCH32, v, 10, 0, 0, &a);
        expect("a32-fuzz1", &a, 1, ABI32_LOC_VFP_D, 0, 0, 0);
        expect("a32-fuzz1", &a, 3, ABI32_LOC_VFP_D, 1, 0, 0);
        expect("a32-fuzz1", &a, 4, ABI32_LOC_CORE, 2, 2, 0);
        expect("a32-fuzz1", &a, 5, ABI32_LOC_VFP_S, 4, 0, 0);
        expect("a32-fuzz1", &a, 6, ABI32_LOC_STACK, 0, 0, 0);
        expect("a32-fuzz1", &a, 7, ABI32_LOC_STACK, 0, 0, 8);
        expect("a32-fuzz1", &a, 8, ABI32_LOC_VFP_S, 5, 0, 0);
        expect("a32-fuzz1", &a, 9, ABI32_LOC_STACK, 0, 0, 16);
        expect_total("a32-fuzz1", &a, 24);
    }
    {   /* double, float, double, float: the float leaves s3 for the last one */
        Abi32Arg v[] = {F64, F32, F64, F32};
        abi32_assign(ABI32_ISA_AARCH32, v, 4, 0, 0, &a);
        expect("a32-backfill", &a, 0, ABI32_LOC_VFP_D, 0, 0, 0);
        expect("a32-backfill", &a, 1, ABI32_LOC_VFP_S, 2, 0, 0);
        expect("a32-backfill", &a, 2, ABI32_LOC_VFP_D, 2, 0, 0);
        expect("a32-backfill", &a, 3, ABI32_LOC_VFP_S, 3, 0, 0);
    }
    {   /* nine doubles: the ninth goes to the stack, and so does a later float */
        Abi32Arg v[] = {F64, F64, F64, F64, F64, F64, F64, F64, F64, F32};
        abi32_assign(ABI32_ISA_AARCH32, v, 10, 0, 0, &a);
        expect("a32-9dbl", &a, 7, ABI32_LOC_VFP_D, 7, 0, 0);
        expect("a32-9dbl", &a, 8, ABI32_LOC_STACK, 0, 0, 0);
        expect("a32-9dbl", &a, 9, ABI32_LOC_STACK, 0, 0, 8);
    }
    {   /* variadic: double travels as a core pair on an even register */
        Abi32Arg v[] = {I32, F64, F32};
        abi32_assign(ABI32_ISA_AARCH32, v, 3, 1, 0, &a);
        expect("a32-vararg", &a, 1, ABI32_LOC_CORE, 2, 2, 0);
        expect("a32-vararg", &a, 2, ABI32_LOC_STACK, 0, 0, 0);
    }
    {   /* hidden result pointer takes r0 */
        Abi32Arg v[] = {I32, I64};
        abi32_assign(ABI32_ISA_AARCH32, v, 2, 0, 1, &a);
        expect("a32-sret", &a, 0, ABI32_LOC_CORE, 1, 1, 0);
        expect("a32-sret", &a, 1, ABI32_LOC_CORE, 2, 2, 0);
    }
    {   /* 12-byte composite at r2: two registers, one word on the stack */
        Abi32Arg v[] = {I32, I32, {ABI32_WORDS, 12, 4}, I32};
        abi32_assign(ABI32_ISA_AARCH32, v, 4, 0, 0, &a);
        expect("a32-split", &a, 2, ABI32_LOC_SPLIT, 2, 2, 0);
        expect("a32-split", &a, 3, ABI32_LOC_STACK, 0, 0, 4);
    }
    {   /* riscv32: seven ints then a long long splits a7 and the stack */
        Abi32Arg v[] = {I32, I32, I32, I32, I32, I32, I32, I64, I32};
        abi32_assign(ABI32_ISA_RISCV32, v, 9, 0, 0, &a);
        expect("rv32-split", &a, 7, ABI32_LOC_SPLIT, 7, 1, 0);
        expect("rv32-split", &a, 8, ABI32_LOC_STACK, 0, 0, 4);
        expect_total("rv32-split", &a, 8);
    }
    {   /* riscv32: no even-register rule */
        Abi32Arg v[] = {I32, I64, I32};
        abi32_assign(ABI32_ISA_RISCV32, v, 3, 0, 0, &a);
        expect("rv32-noeven", &a, 1, ABI32_LOC_CORE, 1, 2, 0);
        expect("rv32-noeven", &a, 2, ABI32_LOC_CORE, 3, 1, 0);
    }
    {   /* riscv32: stack long long is 8-aligned */
        Abi32Arg v[] = {I32, I32, I32, I32, I32, I32, I32, I32, I32, I64, I32};
        abi32_assign(ABI32_ISA_RISCV32, v, 11, 0, 0, &a);
        expect("rv32-stack", &a, 8, ABI32_LOC_STACK, 0, 0, 0);
        expect("rv32-stack", &a, 9, ABI32_LOC_STACK, 0, 0, 8);
        expect("rv32-stack", &a, 10, ABI32_LOC_STACK, 0, 0, 16);
        expect_total("rv32-stack", &a, 24);
    }
    {   /* riscv32: struct { long long } by value after an int: a1,a2 */
        Abi32Arg v[] = {I32, {ABI32_WORDS, 8, 8}, I32};
        abi32_assign(ABI32_ISA_RISCV32, v, 3, 0, 0, &a);
        expect("rv32-struct", &a, 1, ABI32_LOC_CORE, 1, 2, 0);
        expect("rv32-struct", &a, 2, ABI32_LOC_CORE, 3, 1, 0);
    }
    {   /* riscv32: floats use integer registers */
        Abi32Arg v[] = {F32, F64};
        abi32_assign(ABI32_ISA_RISCV32, v, 2, 0, 0, &a);
        expect("rv32-fp", &a, 0, ABI32_LOC_CORE, 0, 1, 0);
        expect("rv32-fp", &a, 1, ABI32_LOC_CORE, 1, 2, 0);
    }
    {
        Abi32Ret r = abi32_ret(ABI32_ISA_AARCH32, ABI32_FP64, 0);
        if (r.kind != ABI32_RET_VFP) { printf("FAIL ret a32 double\n"); fails++; }
        r = abi32_ret(ABI32_ISA_RISCV32, ABI32_FP64, 0);
        if (r.kind != ABI32_RET_CORE || r.nwords != 2) { printf("FAIL ret rv double\n"); fails++; }
        r = abi32_ret(ABI32_ISA_AARCH32, ABI32_WORDS, 12);
        if (r.kind != ABI32_RET_SRET) { printf("FAIL ret big struct\n"); fails++; }
        r = abi32_ret(ABI32_ISA_RISCV32, ABI32_WORDS, 8);
        if (r.kind != ABI32_RET_CORE || r.nwords != 2) { printf("FAIL ret 8B struct\n"); fails++; }
    }
    if (fails) { printf("abi32 layout: %d failure(s)\n", fails); return 1; }
    printf("abi32 layout test passed\n");
    return 0;
}
