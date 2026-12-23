/* Host-side check of the 32-bit call ABI layer (src/zero_cc/ir/lowering/abi32.h).
 * Expected positions come from the AAPCS32 VFP rules and from the layouts
 * riscv32-linux-musl-gcc (ilp32) produces for the same signatures. */
#include <stdio.h>
#include "zero_cc/ir/lowering/a32_vfp_call_slots.h"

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

static void check_vfp_call_slots(void) {
    enum { SINGLE_TAG = 4, DOUBLE_TAG = 5 };
    ZcA32VfpScalarTags strict = {SINGLE_TAG, DOUBLE_TAG, false};
    ZcA32VfpScalarTags compat = {SINGLE_TAG, DOUBLE_TAG, true};
    ZcA32VfpCallSlot slots[10];
    uint8_t group[] = {ABI32_A32_FPSLOT_S0 + 3, ABI32_A32_FPSLOT_D0 + 2, 0};
    uint8_t backfill[] = {DOUBLE_TAG, SINGLE_TAG, DOUBLE_TAG, SINGLE_TAG};
    uint8_t overflow[] = {DOUBLE_TAG, DOUBLE_TAG, DOUBLE_TAG, DOUBLE_TAG,
                          DOUBLE_TAG, DOUBLE_TAG, DOUBLE_TAG, SINGLE_TAG,
                          DOUBLE_TAG, SINGLE_TAG};
    uint8_t compatibility[] = {SINGLE_TAG, DOUBLE_TAG + 1};
    uint8_t legacy[] = {0, SINGLE_TAG};
    if (!zc_a32_plan_vfp_call(group, 3, strict, slots) ||
        zc_a32_vfp_call_reg(slots[0]) != 67 || zc_a32_vfp_call_reg(slots[1]) != 2 ||
        zc_a32_vfp_call_reg(slots[2]) != -1) {
        puts("FAIL a32 VFP explicit lanes"); fails++;
    }
    if (!zc_a32_plan_vfp_call(backfill, 4, strict, slots) ||
        zc_a32_vfp_call_reg(slots[0]) != 0 || zc_a32_vfp_call_reg(slots[1]) != 66 ||
        zc_a32_vfp_call_reg(slots[2]) != 2 || zc_a32_vfp_call_reg(slots[3]) != 67) {
        puts("FAIL a32 VFP scalar backfill"); fails++;
    }
    if (!zc_a32_plan_vfp_call(overflow, 10, strict, slots) ||
        zc_a32_vfp_call_reg(slots[7]) != 78 || zc_a32_vfp_call_reg(slots[8]) != -1 ||
        zc_a32_vfp_call_reg(slots[9]) != -1) {
        puts("FAIL a32 VFP spill closes remaining lanes"); fails++;
    }
    if (zc_a32_plan_vfp_call(legacy, 2, compat, slots) ||
        zc_a32_plan_vfp_call(legacy, 0, compat, slots) ||
        zc_a32_plan_vfp_call(compatibility, 2, strict, slots) ||
        !zc_a32_plan_vfp_call(compatibility, 2, compat, slots) ||
        zc_a32_vfp_call_reg(slots[1]) != 1) {
        puts("FAIL a32 VFP legacy/compatibility guards"); fails++;
    }
}

int main(void) {
    check_vfp_call_slots();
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
    {   /* Only fully stacked named scalar pairs align the stack. */
        const int cases[][7] = {
            /* GPR/stack in; first GPR, register words, first stack; cursors out. */
            {1, 1,  1, 2, -1, 3, 1},
            {7, 1,  7, 1,  1, 8, 2},
            {8, 1, -1, 0,  2, 8, 4},
            {8, 2, -1, 0,  2, 8, 4},
        };
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            const int *v = cases[i];
            int gp = v[0], stack = v[1];
            Abi32Rv32Pair loc = abi32_rv32_take_named_scalar_pair(&gp, &stack);
            if (loc.gpr != v[2] || loc.gpr_words != v[3] || loc.stack != v[4] ||
                gp != v[5] || stack != v[6]) {
                printf("FAIL rv32 named scalar pair case %u\n", i);
                fails++;
            }
        }
    }
    {   /* Named float overflow uses a7, then packed stack words. */
        int gp = 7, stack = 1;
        Abi32Rv32Word reg = abi32_rv32_take_named_word(&gp, &stack, ABI32_RV32_CORE_REGS);
        Abi32Rv32Word first = abi32_rv32_take_named_word(&gp, &stack, ABI32_RV32_CORE_REGS);
        Abi32Rv32Word next = abi32_rv32_take_named_word(&gp, &stack, ABI32_RV32_CORE_REGS);
        if (reg.gpr != 7 || reg.stack != -1 || first.gpr != -1 || first.stack != 1 ||
            next.gpr != -1 || next.stack != 2 || gp != 8 || stack != 3) {
            puts("FAIL rv32 named float overflow word placement");
            fails++;
        }
    }
    {   /* Unnamed RV32 pairs never split, and spill closes the core bank. */
        const int cases[][8] = {
            /* GPR/stack in; location; cursors out; skipped core word. */
            {1, 1,  2, 2, -1, 4, 1, 1},
            {5, 1,  6, 2, -1, 8, 1, 1},
            {7, 1, -1, 0,  2, 8, 4, 1},
            {8, 3, -1, 0,  4, 8, 6, 0},
            {9, 4, -1, 0,  4, 8, 6, 0},
        };
        for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            const int *v = cases[i];
            int gp = v[0], stack = v[1], pad = -1;
            Abi32Rv32Pair loc = abi32_rv32_take_unnamed_pair(&gp, &stack, &pad);
            if (loc.gpr != v[2] || loc.gpr_words != v[3] || loc.stack != v[4] ||
                gp != v[5] || stack != v[6] || pad != v[7]) {
                printf("FAIL rv32 unnamed scalar pair case %u\n", i);
                fails++;
            }
        }
    }
    {   /* Aligned base-PCS units use the scalar pair row, not a split row. */
        const Abi32A32PairRule *row = abi32_a32_base_unit8_rule();
        int gp = 3, stack = 1, pad = -1;
        Abi32A32Pair loc = abi32_a32_take_base_pair(row, &gp, &stack, &pad);
        if (row != abi32_a32_base_pair_rule(ABI32_INT64) || loc.gpr != -1 ||
            loc.stack != 2 || gp != 4 || stack != 4 || pad != 1) {
            puts("FAIL a32 aligned base-PCS unit placement");
            fails++;
        }
    }
    {   /* Both table rows use one placement recipe and identical cursors. */
        const Abi32Class classes[] = {ABI32_INT64, ABI32_FP64};
        const int cases[][7] = {
            /* GPR/stack in, first GPR/stack, GPR/stack out, core padding. */
            {0, 0,  0, -1, 2, 0, 0},
            {1, 0,  2, -1, 4, 0, 1},
            {3, 1, -1,  2, 4, 4, 1},
            {4, 1, -1,  2, 4, 4, 0},
        };
        for (unsigned i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
            const Abi32A32PairRule *rule = abi32_a32_base_pair_rule(classes[i]);
            if (!rule || rule->words != 2 || rule->core_align_words != 2 ||
                rule->stack_align_words != 2) {
                printf("FAIL a32 base pair row %u\n", i);
                fails++;
                continue;
            }
            for (unsigned j = 0; j < sizeof(cases) / sizeof(cases[0]); j++) {
                int gp = cases[j][0], stack = cases[j][1], pad = -1;
                Abi32A32Pair p = abi32_a32_take_base_pair(rule, &gp, &stack, &pad);
                if (p.gpr != cases[j][2] || p.stack != cases[j][3] ||
                    gp != cases[j][4] || stack != cases[j][5] || pad != cases[j][6]) {
                    printf("FAIL a32 base pair row %u case %u\n", i, j);
                    fails++;
                }
            }
        }
        if (abi32_a32_base_pair_rule(ABI32_FP32) || abi32_a32_base_pair_rule(ABI32_WORDS)) {
            printf("FAIL a32 base pair admitted an out-of-scope class\n");
            fails++;
        }
    }
    {   /* Sprint 1024: every abi32_ret descriptor row. */
        struct { Abi32RetIn in; Abi32RetKind kind; int nwords, lanes, lane_bytes, packed; const char *name; } rows[] = {
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_VOID,0,0,0}, ABI32_RET_VOID,0,0,0,0,"a32 void"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_INT64,0,0,0}, ABI32_RET_CORE,2,0,0,0,"a32 i64"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_FP32,0,0,0}, ABI32_RET_FP,1,1,4,1,"a32 f32"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_FP32,0,0,0}, ABI32_RET_CORE,1,0,0,0,"a32 var f32"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_FP64,0,0,0}, ABI32_RET_FP,1,1,8,0,"a32 f64"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_FP64,0,0,0}, ABI32_RET_CORE,2,0,0,0,"a32 var f64"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_FP32,0,0,0}, ABI32_RET_FP,1,1,4,0,"rv f32"},
            {{ABI32_ISA_RISCV32,1,ABI32_RCLS_FP64,0,0,0}, ABI32_RET_FP,1,1,8,0,"rv var f64"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_COMPLEX_FP32,0,0,0}, ABI32_RET_FP,1,2,4,1,"a32 cfloat"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_COMPLEX_FP64,0,0,0}, ABI32_RET_SRET,0,0,0,0,"a32 var cdouble"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_COMPLEX_FP64,0,0,0}, ABI32_RET_FP,1,2,8,0,"rv cdouble"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_HFA,8,4,2}, ABI32_RET_FP,1,2,4,1,"a32 hfa2"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_HFA,32,8,4}, ABI32_RET_FP,1,4,8,0,"a32 hd4"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_HFA,8,4,2}, ABI32_RET_SRET,0,0,0,0,"a32 var hfa2"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_HFA,8,4,2}, ABI32_RET_FP,1,2,4,0,"rv hfa2"},
            {{ABI32_ISA_RISCV32,1,ABI32_RCLS_HFA,16,8,2}, ABI32_RET_FP,1,2,8,0,"rv var hd2"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_HFA,16,4,4}, ABI32_RET_SRET,0,0,0,0,"rv hfa4"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_VECTOR,8,0,0}, ABI32_RET_FP,1,1,8,0,"a32 vec8"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_VECTOR,8,0,0}, ABI32_RET_CORE,2,0,0,0,"a32 var vec8"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_VECTOR,16,0,0}, ABI32_RET_FP,1,2,8,0,"a32 vec16"},
            {{ABI32_ISA_AARCH32,1,ABI32_RCLS_VECTOR,16,0,0}, ABI32_RET_CORE,4,0,0,0,"a32 var vec16"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_VECTOR,8,0,0}, ABI32_RET_CORE,2,0,0,0,"rv vec8"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_VECTOR,16,0,0}, ABI32_RET_SRET,0,0,0,0,"rv vec16"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_WORDS,4,0,0}, ABI32_RET_CORE,1,0,0,0,"a32 words4"},
            {{ABI32_ISA_AARCH32,0,ABI32_RCLS_WORDS,8,0,0}, ABI32_RET_SRET,0,0,0,0,"a32 words8"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_WORDS,8,0,0}, ABI32_RET_CORE,2,0,0,0,"rv words8"},
            {{ABI32_ISA_RISCV32,0,ABI32_RCLS_WORDS,12,0,0}, ABI32_RET_SRET,0,0,0,0,"rv words12"},
        };
        for (unsigned i = 0; i < sizeof(rows)/sizeof(rows[0]); i++) {
            Abi32Ret r = abi32_ret(rows[i].in);
            if (r.kind != rows[i].kind || r.nwords != rows[i].nwords ||
                r.fp_lanes != rows[i].lanes || r.lane_bytes != rows[i].lane_bytes ||
                r.packed != rows[i].packed) {
                printf("FAIL ret %s: kind=%d nwords=%d lanes=%d lane_bytes=%d packed=%d\n",
                       rows[i].name, (int)r.kind, r.nwords, r.fp_lanes, r.lane_bytes, r.packed);
                fails++;
            }
        }
    }
    if (fails) { printf("abi32 layout: %d failure(s)\n", fails); return 1; }
    printf("abi32 layout test passed\n");
    return 0;
}
