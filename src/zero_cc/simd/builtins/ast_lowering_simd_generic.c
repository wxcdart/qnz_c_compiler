/* Generic 128/256-bit vendor forms: 256_ arithmetic, load128/store128, set1_, min/max, abs, fused multiply-add/sub and set_lane_.
 * Split out of lowering/builtins/builtins.c (2026-12-02); the lowering
 * blocks below are verbatim moves inside this handler wrapper. */
#include "zero_cc/simd/builtins/ast_lowering_simd.h"

static int zc_sse2_load_word(ZeroCCCompiler *c, int addr, size_t lane) {
    int value = zc_alloc_temp(c);
    ir_emit_load_16(c, value, zc_simd_lane_addr(c, addr, lane * 2));
    ir_emit_sext(c, value, 2);
    return value;
}

/* Cmp and make an all-bits mask of the result, for comparisons and selects. */
static int zc_sse2_cmp_mask(ZeroCCCompiler *c, int a, int b, int cond) {
    int pred = zc_alloc_temp(c), mask = zc_alloc_temp(c);
    ir_emit_cmp(c, a, b);
    ir_emit_cond_set(c, pred, cond);
    ir_emit_neg(c, mask, pred);
    return mask;
}

/* Select on a full-width all-ones or all-zero mask. */
static int zc_sse2_select(ZeroCCCompiler *c, int mask, int on_true, int on_false) {
    int diff = zc_alloc_temp(c), bits = zc_alloc_temp(c), result = zc_alloc_temp(c);
    ir_emit_xor(c, diff, on_true, on_false);
    ir_emit_and(c, bits, diff, mask);
    ir_emit_xor(c, result, bits, on_false);
    return result;
}

static int zc_sse2_lower_scalar_pair(ZeroCCCompiler *c, int a, int b, ZcSse2PairOp op) {
    int out = zc_simd_alloc_res128(c, NULL);
    if (op == ZC_SSE2_UNPACKLO_B) {
        for (size_t lane = 0; lane < 8; lane++) {
            int x = zc_alloc_temp(c), y = zc_alloc_temp(c);
            ir_emit_load_byte(c, x, zc_simd_lane_addr(c, a, lane));
            ir_emit_load_byte(c, y, zc_simd_lane_addr(c, b, lane));
            ir_emit_store_byte(c, x, zc_simd_lane_addr(c, out, lane * 2));
            ir_emit_store_byte(c, y, zc_simd_lane_addr(c, out, lane * 2 + 1));
        }
    } else if (op == ZC_SSE2_PACKUS_W) {
        int zero = zc_alloc_temp(c), cap = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zero, 0);
        ir_emit_mov_imm(c, cap, 255);
        for (size_t lane = 0; lane < 16; lane++) {
            int x = zc_sse2_load_word(c, lane < 8 ? a : b, lane & 7);
            int mask = zc_sse2_cmp_mask(c, x, zero, CC_GE);
            int nonnegative = zc_alloc_temp(c);
            ir_emit_and(c, nonnegative, x, mask);
            int over = zc_sse2_cmp_mask(c, nonnegative, cap, CC_GT);
            int clamped = zc_sse2_select(c, over, cap, nonnegative);
            ir_emit_store_byte(c, clamped, zc_simd_lane_addr(c, out, lane));
        }
    } else {
        for (size_t lane = 0; lane < 8; lane++) {
            int x = zc_sse2_load_word(c, a, lane), y = zc_sse2_load_word(c, b, lane);
            int less = zc_sse2_cmp_mask(c, x, y, CC_LT);
            int value = op == ZC_SSE2_MIN_W ? zc_sse2_select(c, less, x, y) : less;
            ir_emit_store_16(c, value, zc_simd_lane_addr(c, out, lane * 2));
        }
    }
    return out;
}

bool zc_simd_lower_generic(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                          ZeroCCASTNode *node, const char *suf, int *out_temp) {
    ASTRef refs[5];
    zc_simd_builtin_args(arena, node, refs);
    ASTRef arg0_ref = refs[0], arg1_ref = refs[1], arg2_ref = refs[2];

    /* 0. 256-bit AVX Operations (hardware VEX encoding on x86-64 when -mavx, else 8-lane/4-lane scalar fallback) */
    if (strncmp(suf, "256_", 4) == 0) {
        const char *s256 = suf + 4;
        if (strcmp(s256, "zeroupper") == 0) {
            if (zc_simd_has_hw256(c)) {
                c->tgt.used_avx = true;
                ir_emit(c, (Instr){.op = OP_V256_ZEROUPPER, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
            }
            int z = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z, 0);
            c->expr.is_float = 0;
            *out_temp = z;
            return true;
        }

        static const struct {
            const char *suffix;
            Opcode vop;
            uint8_t alu;   /* 0=add, 1=sub, 2=mul, 3=div, 4=and, 5=or, 6=xor */
            uint8_t is_fp; /* 1=float/double, 0=int32/bits */
            uint8_t esz;   /* 4 or 8 */
        } binops256[] = {
            {"addps", OP_V256_ADDPS,  0, 1, 4},
            {"subps", OP_V256_SUBPS,  1, 1, 4},
            {"mulps", OP_V256_MULPS,  2, 1, 4},
            {"divps", OP_V256_DIVPS,  3, 1, 4},
            {"addpd", OP_V256_ADDPD,  0, 1, 8},
            {"subpd", OP_V256_SUBPD,  1, 1, 8},
            {"mulpd", OP_V256_MULPD,  2, 1, 8},
            {"divpd", OP_V256_DIVPD,  3, 1, 8},
            {"andps", OP_V256_ANDPS,  4, 0, 4},
            {"orps",  OP_V256_VORPS,  5, 0, 4},
            {"xorps", OP_V256_VXORPS, 6, 0, 4},
        };
        for (size_t k = 0; k < sizeof(binops256) / sizeof(binops256[0]); k++) {
            if (strcmp(s256, binops256[k].suffix) != 0) continue;
            if (!arg0_ref || !arg1_ref) return false;
            int a_addr = lower_expr(c, arena, arg0_ref);
            int b_addr = lower_expr(c, arena, arg1_ref);
            int res_addr = zc_simd_alloc_res256(c, NULL);
            if (zc_simd_has_hw256(c)) {
                c->tgt.used_avx = true;
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                zc_simd_emit_v256_load(c, va, a_addr);
                zc_simd_emit_v256_load(c, vb, b_addr);
                zc_simd_emit_v256_bin(c, binops256[k].vop, vr, va, vb);
                zc_simd_emit_v256_store(c, res_addr, vr);
            } else {
                size_t esz = binops256[k].esz;
                size_t lanes = 32 / esz;
                for (size_t i = 0; i < lanes; i++) {
                    int la = zc_simd_lane_addr(c, a_addr, i * esz);
                    int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int lr = zc_simd_lane_addr(c, res_addr, i * esz);
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (binops256[k].is_fp) {
                        if (esz == 4) { ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb); }
                        else          { ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb); }
                        if (binops256[k].alu == 0)      ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops256[k].alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops256[k].alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else                            ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                        else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
                    } else {
                        ir_emit_load_32(c, va, la);
                        ir_emit_load_32(c, vb, lb);
                        if (binops256[k].alu == 4) ir_emit(c, (Instr){.op = OP_AND, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops256[k].alu == 5) ir_emit(c, (Instr){.op = OP_OR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops256[k].alu == 6) ir_emit(c, (Instr){.op = OP_XOR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_32(c, vr, lr);
                    }
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        if (strcmp(s256, "load256") == 0) {
            if (!arg1_ref) return false;
            int ptr_temp = lower_expr(c, arena, arg1_ref);
            int res_addr = zc_simd_alloc_res256(c, NULL);
            zc_simd_copy256(c, res_addr, ptr_temp);
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        if (strcmp(s256, "store256") == 0) {
            if (!arg0_ref || !arg1_ref) return false;
            int ptr_temp = lower_expr(c, arena, arg0_ref);
            int vec_addr = lower_expr(c, arena, arg1_ref);
            zc_simd_copy256(c, ptr_temp, vec_addr);
            int z = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z, 0);
            c->expr.is_float = 0;
            *out_temp = z;
            return true;
        }

        if (strncmp(s256, "set1_", 5) == 0) {
            if (!arg1_ref) return false;
            const char *ts = s256 + 5;
            bool is_fp = (strcmp(ts, "ps") == 0 || strcmp(ts, "pd") == 0);
            size_t esz = 4;
            if (strcmp(ts, "pd") == 0 || strcmp(ts, "epi64") == 0) esz = 8;
            else if (strcmp(ts, "ps") != 0 && strcmp(ts, "epi32") != 0) return false;

            c->expr.is_float = 0;
            int val = lower_expr(c, arena, arg1_ref);
            bool val_flt = (c->expr.is_float != 0);
            if (is_fp && !val_flt) {
                int tf = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)tf, (uint32_t)val);
                val = tf;
            } else if (!is_fp && val_flt) {
                int ti = zc_alloc_temp(c);
                ir_emit_cvttsd2si(c, (uint32_t)ti, (uint32_t)val);
                val = ti;
            }
            int res_addr = zc_simd_alloc_res256(c, NULL);
            size_t lanes = 32 / esz;
            for (size_t i = 0; i < lanes; i++) {
                int la = zc_simd_lane_addr(c, res_addr, i * esz);
                if (is_fp) {
                    if (esz == 4) ir_emit_vstoress(c, (uint32_t)la, (uint32_t)val);
                    else          ir_emit_vstoresd(c, (uint32_t)la, (uint32_t)val);
                } else if (esz == 4) {
                    ir_emit_store_32(c, val, la);
                } else {
                    ir_emit_store_64(c, val, la);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        return false;
    }

    /* Sprint 1591: AES-NI / PCLMULQDQ. Binary forms take two vector
     * args; aesimc takes one; the imm8 forms take the immediate as a
     * third arg that must be a compile-time constant (the virtual
     * header exposes those two as macros so the constant reaches
     * here). x86-64 only: other targets and non-constant immediates
     * are diagnosed, never scalarized or silently truncated. The
     * -maes/-mpclmul flags gate the __AES__/__PCLMUL__ macros, not
     * the intrinsic itself, matching the other immintrin forms and
     * the BearSSL #pragma GCC target path. */
    static const struct {
        const char *name; ZcCrypto128Op op; uint8_t arity; /* 1, 2, or 2+imm8 */
    } crypto128[] = {
        {"aesenc_si128", ZC_CRYPTO_AESENC, 2},
        {"aesenclast_si128", ZC_CRYPTO_AESENCLAST, 2},
        {"aesdec_si128", ZC_CRYPTO_AESDEC, 2},
        {"aesdeclast_si128", ZC_CRYPTO_AESDECLAST, 2},
        {"aesimc_si128", ZC_CRYPTO_AESIMC, 1},
        {"aeskeygenassist_si128", ZC_CRYPTO_AESKEYGENASSIST, 3},
        {"clmulepi64_si128", ZC_CRYPTO_PCLMULQDQ, 4},
    };
    for (size_t i = 0; i < sizeof(crypto128) / sizeof(crypto128[0]); i++) {
        if (strcmp(suf, crypto128[i].name) != 0) continue;
        if (!arg0_ref) return false;
        int imm8 = 0;
        ASTRef imm_ref = crypto128[i].arity == 3 ? arg1_ref : arg2_ref;
        if (crypto128[i].arity >= 3) {
            int64_t v = 0;
            if (!imm_ref || !zc_ast_const_eval(c, arena, imm_ref, &v)) {
                if (!c->diag.had_error) {
                    c->diag.had_error = 1;
                    snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                             "the immediate argument of '_mm_%s' must be a "
                             "compile-time constant", crypto128[i].name);
                }
                int z = zc_simd_alloc_res128(c, NULL);
                c->expr.is_float = 0;
                *out_temp = z;
                return true;
            }
            imm8 = (int)(v & 0xff);
        }
        if (c->tgt.isa != ISA_X86_64 || !zc_simd_has_hw128(c)) {
            if (!c->diag.had_error) {
                c->diag.had_error = 1;
                snprintf(c->diag.error_msg, sizeof(c->diag.error_msg),
                         "'_mm_%s' requires an x86-64 target with SSE2",
                         crypto128[i].name);
            }
            int z = zc_simd_alloc_res128(c, NULL);
            c->expr.is_float = 0;
            *out_temp = z;
            return true;
        }
        int a = lower_expr(c, arena, arg0_ref);
        int b = (crypto128[i].arity == 2 || crypto128[i].arity == 4)
                    ? lower_expr(c, arena, arg1_ref) : a;
        int out = zc_simd_alloc_res128(c, NULL);
        int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
        zc_simd_emit_vload(c, va, a);
        zc_simd_emit_vload(c, vb, b);
        ir_emit(c, (Instr){.op = OP_X86_CRYPTO128, .temp_dest = (uint32_t)vr,
                           .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                           .imm = (int32_t)(crypto128[i].op | (imm8 << 4)),
                           .flags_out = 0xFF, .flags_in = 0xFF});
        zc_simd_emit_vstore(c, out, vr);
        c->expr.is_float = 0;
        *out_temp = out;
        return true;
    }

    static const struct { const char *name; ZcSse2PairOp op; } sse2_pair[] = {
        {"cmplt_epi16", ZC_SSE2_CMPLT_W}, {"unpacklo_epi8", ZC_SSE2_UNPACKLO_B},
        {"min_epi16", ZC_SSE2_MIN_W}, {"packus_epi16", ZC_SSE2_PACKUS_W},
    };
    for (size_t i = 0; i < sizeof(sse2_pair) / sizeof(sse2_pair[0]); i++) {
        if (strcmp(suf, sse2_pair[i].name) != 0) continue;
        if (!arg0_ref || !arg1_ref || c->tgt.isa != ISA_X86_64) return false;
        int a = lower_expr(c, arena, arg0_ref);
        int b = lower_expr(c, arena, arg1_ref);
        if (zc_simd_has_hw128(c)) {
            int out = zc_simd_alloc_res128(c, NULL);
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_simd_emit_vload(c, va, a);
            zc_simd_emit_vload(c, vb, b);
            ir_emit(c, (Instr){.op = OP_X86_SSE2_PAIR, .temp_dest = (uint32_t)vr,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                               .imm = sse2_pair[i].op, .flags_out = 0xFF, .flags_in = 0xFF});
            zc_simd_emit_vstore(c, out, vr);
            *out_temp = out;
        } else {
            *out_temp = zc_sse2_lower_scalar_pair(c, a, b, sse2_pair[i].op);
        }
        c->expr.is_float = 0;
        return true;
    }

    if (strcmp(suf, "avg_epu8") == 0) {
        if (!arg0_ref || !arg1_ref || c->tgt.isa != ISA_X86_64 || !zc_simd_has_hw128(c)) return false;
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        int mask = zc_alloc_temp(c);
        ir_emit_mov_imm(c, mask, (int64_t)UINT64_C(0xfefefefefefefefe));
        ir_emit_store_64(c, mask, res_addr);
        ir_emit_store_64(c, mask, zc_simd_lane_addr(c, res_addr, 8));
        int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vm = zc_alloc_temp(c);
        zc_simd_emit_vload(c, va, a_addr);
        zc_simd_emit_vload(c, vb, b_addr);
        zc_simd_emit_vload(c, vm, res_addr);

        /* Per byte, ceil((a+b)/2) == (a|b) - ((a^b)>>1).
         * Clear each byte's low bit so the dword shift cannot mix lanes. */
        int diff = zc_alloc_temp(c), even = zc_alloc_temp(c), half = zc_alloc_temp(c);
        int either = zc_alloc_temp(c), avg = zc_alloc_temp(c);
        zc_simd_emit_vbin(c, OP_VXORPS, diff, va, vb);
        zc_simd_emit_vbin(c, OP_VANDPS, even, diff, vm);
        ir_emit(c, (Instr){.op = OP_V128_SHR_IMM, .temp_dest = (uint32_t)half,
                           .temp_src1 = (uint32_t)even, .temp_src2 = TEMP_NONE,
                           .imm = 1, .flags_out = 0xFF, .flags_in = 0xFF});
        zc_simd_emit_vbin(c, OP_VORPS, either, va, vb);
        zc_simd_emit_vbin(c, OP_VPSUBB, avg, either, half);
        zc_simd_emit_vstore(c, res_addr, avg);
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 1. Packed binary hardware SIMD operations (+ 32-bit scalar fallback). */
    static const struct {
        const char *suffix;
        Opcode vop;
        uint8_t alu;   /* 0=add, 1=sub, 2=mul, 3=div */
        uint8_t is_fp; /* 1=float/double, 0=int32 */
        uint8_t esz;   /* 4 or 8 */
    } binops[] = {
        {"addps",  OP_VADDPS,  0, 1, 4},
        {"subps",  OP_VSUBPS,  1, 1, 4},
        {"mulps",  OP_VMULPS,  2, 1, 4},
        {"divps",  OP_VDIVPS,  3, 1, 4},
        {"addpd",  OP_VADDPD,  0, 1, 8},
        {"subpd",  OP_VSUBPD,  1, 1, 8},
        {"mulpd",  OP_VMULPD,  2, 1, 8},
        {"divpd",  OP_VDIVPD,  3, 1, 8},
        {"paddd",  OP_VPADDD,  0, 0, 4},
        {"psubd",  OP_VPSUBD,  1, 0, 4},
        {"pmulld", OP_VPMULLD, 2, 0, 4},
        {"andps",  OP_VANDPS,  4, 0, 4},
        {"orps",   OP_VORPS,   5, 0, 4},
        {"xorps",  OP_VXORPS,  6, 0, 4},
    };
    for (size_t k = 0; k < sizeof(binops) / sizeof(binops[0]); k++) {
        if (strcmp(suf, binops[k].suffix) != 0) continue;
        if (!arg0_ref || !arg1_ref) return false;
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_hw128(c)) {
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_simd_emit_vload(c, va, a_addr);
            zc_simd_emit_vload(c, vb, b_addr);
            zc_simd_emit_vbin(c, binops[k].vop, vr, va, vb);
            zc_simd_emit_vstore(c, res_addr, vr);
        } else {
            size_t esz = binops[k].esz;
            size_t lanes = 16 / esz;
            for (size_t i = 0; i < lanes; i++) {
                int la = zc_simd_lane_addr(c, a_addr, i * esz);
                int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                int lr = zc_simd_lane_addr(c, res_addr, i * esz);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                if (binops[k].is_fp) {
                    if (esz == 4) { ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb); }
                    else          { ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb); }
                    if (binops[k].alu == 0)      ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                    else if (binops[k].alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                    else if (binops[k].alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                    else                         ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                    if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                    else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
                } else {
                    ir_emit_load_32(c, va, la);
                    ir_emit_load_32(c, vb, lb);
                    if (binops[k].alu == 0)      ir_emit_add(c, vr, va, vb);
                    else if (binops[k].alu == 1) ir_emit_sub(c, vr, va, vb);
                    else if (binops[k].alu == 2) ir_emit_mul(c, vr, va, vb);
                    else if (binops[k].alu == 4) ir_emit(c, (Instr){.op = OP_AND, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                    else if (binops[k].alu == 5) ir_emit(c, (Instr){.op = OP_OR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                    else if (binops[k].alu == 6) ir_emit(c, (Instr){.op = OP_XOR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                    ir_emit_store_32(c, vr, lr);
                }
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 2. Unaligned 128-bit load & store:
     *    vload128(proto_unused, ptr) -> vector value
     *    vstore128(ptr, vec)         -> 0 */
    if (strcmp(suf, "load128") == 0) {
        if (!arg1_ref) return false;
        int ptr_temp = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        zc_simd_copy128(c, res_addr, ptr_temp);
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }
    if (strcmp(suf, "store128") == 0) {
        if (!arg0_ref || !arg1_ref) return false;
        int ptr_temp = lower_expr(c, arena, arg0_ref);
        int vec_addr = lower_expr(c, arena, arg1_ref);
        zc_simd_copy128(c, ptr_temp, vec_addr);
        int z = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z, 0);
        c->expr.is_float = 0;
        *out_temp = z;
        return true;
    }

    /* 3. Scalar-to-vector broadcasts: vset1_*(proto_unused, scalar) */
    if (strncmp(suf, "set1_", 5) == 0) {
        if (!arg1_ref) return false;
        const char *ts = suf + 5;
        bool is_fp = (strcmp(ts, "ps") == 0 || strcmp(ts, "pd") == 0);
        size_t esz = 4;
        if (strcmp(ts, "pd") == 0 || strcmp(ts, "epi64") == 0) esz = 8;
        else if (strcmp(ts, "epi16") == 0) esz = 2;
        else if (strcmp(ts, "epi8") == 0) esz = 1;
        else if (strcmp(ts, "ps") != 0 && strcmp(ts, "epi32") != 0) return false;

        c->expr.is_float = 0;
        int val = lower_expr(c, arena, arg1_ref);
        bool val_flt = (c->expr.is_float != 0);
        if (is_fp && !val_flt) {
            int tf = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)tf, (uint32_t)val);
            val = tf;
        } else if (!is_fp && val_flt) {
            int ti = zc_alloc_temp(c);
            ir_emit_cvttsd2si(c, (uint32_t)ti, (uint32_t)val);
            val = ti;
        }
        int res_addr = zc_simd_alloc_res128(c, NULL);
        size_t lanes = 16 / esz;
        for (size_t i = 0; i < lanes; i++) {
            int la = zc_simd_lane_addr(c, res_addr, i * esz);
            if (is_fp) {
                if (esz == 4) ir_emit_vstoress(c, (uint32_t)la, (uint32_t)val);
                else          ir_emit_vstoresd(c, (uint32_t)la, (uint32_t)val);
            } else if (esz == 1) {
                ir_emit_store_byte(c, val, la);
            } else if (esz == 2) {
                ir_emit_store_16(c, val, la);
            } else if (esz == 4) {
                ir_emit_store_32(c, val, la);
            } else {
                ir_emit_store_64(c, val, la);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 4. Per-lane min/max: vmin/vmax_{ps,pd,epi32,epu32} */
    if (strncmp(suf, "min_", 4) == 0 || strncmp(suf, "max_", 4) == 0) {
        if (!arg0_ref || !arg1_ref) return false;
        bool is_max = (suf[1] == 'a');
        const char *ts = suf + 4;
        bool is_fp = (strcmp(ts, "ps") == 0 || strcmp(ts, "pd") == 0);
        bool is_u32 = (strcmp(ts, "epu32") == 0);
        if (!is_fp && !is_u32 && strcmp(ts, "epi32") != 0) return false;
        size_t esz = (strcmp(ts, "pd") == 0) ? 8 : 4;
        size_t lanes = 16 / esz;
        int cond = (is_fp || !is_u32) ? (is_max ? CC_GT : CC_LT)
                                      : (is_max ? CC_FLT_GT : CC_FLT_LT);
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        for (size_t i = 0; i < lanes; i++) {
            int la = zc_simd_lane_addr(c, a_addr, i * esz);
            int lb = zc_simd_lane_addr(c, b_addr, i * esz);
            int lr = zc_simd_lane_addr(c, res_addr, i * esz);
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
            if (is_fp) {
                if (esz == 4) { ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb); }
                else          { ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb); }
            } else {
                ir_emit_load_32(c, va, la);
                ir_emit_load_32(c, vb, lb);
                if (is_u32) { ir_emit_zext(c, va, 4); ir_emit_zext(c, vb, 4); }
                else        { ir_emit_sext(c, va, 4); ir_emit_sext(c, vb, 4); }
            }
            ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
            int cc = zc_alloc_temp(c);
            ir_emit_cond_set(c, (uint32_t)cc, cond);
            uint16_t l_sel_b = (uint16_t)c->ir.next_label++;
            uint16_t l_done = (uint16_t)c->ir.next_label++;
            int vr = zc_alloc_temp(c);
            ir_emit_je(c, (uint32_t)cc, l_sel_b);
            if (is_fp) ir_emit_fmov(c, (uint32_t)vr, (uint32_t)va);
            else       ir_emit_mov_reg(c, vr, va);
            ir_emit_jmp(c, l_done);
            ir_emit_label(c, l_sel_b);
            if (is_fp) ir_emit_fmov(c, (uint32_t)vr, (uint32_t)vb);
            else       ir_emit_mov_reg(c, vr, vb);
            ir_emit_label(c, l_done);
            if (is_fp) {
                if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
            } else {
                ir_emit_store_32(c, vr, lr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 5. Packed float/int32 absolute value: vabs_ps / vabs_epi32 */
    if (strcmp(suf, "abs_ps") == 0 || strcmp(suf, "abs_epi32") == 0) {
        if (!arg0_ref) return false;
        bool is_fp = (strcmp(suf, "abs_ps") == 0);
        int a_addr = lower_expr(c, arena, arg0_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        for (size_t i = 0; i < 4; i++) {
            int la = zc_simd_lane_addr(c, a_addr, i * 4);
            int lr = zc_simd_lane_addr(c, res_addr, i * 4);
            int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            ir_emit_load_32(c, va, la);
            if (is_fp) {
                int mask = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask, 0x7FFFFFFF);
                ir_emit_and(c, vr, va, mask);
            } else {
                ir_emit_sext(c, va, 4);
                int zero = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero, 0);
                ir_emit_cmp(c, va, zero);
                int cc = zc_alloc_temp(c);
                ir_emit_cond_set(c, (uint32_t)cc, CC_LT);
                uint16_t l_pos = (uint16_t)c->ir.next_label++;
                uint16_t l_done = (uint16_t)c->ir.next_label++;
                ir_emit_je(c, (uint32_t)cc, l_pos);
                ir_emit_neg(c, vr, va);
                ir_emit_jmp(c, l_done);
                ir_emit_label(c, l_pos);
                ir_emit_mov_reg(c, vr, va);
                ir_emit_label(c, l_done);
            }
            ir_emit_store_32(c, vr, lr);
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 6. Fused/packed multiply-accumulate & subtract: vmla/vmls_{ps,epi32}(acc, a, b) */
    if (strcmp(suf, "mla_ps") == 0 || strcmp(suf, "mls_ps") == 0 ||
        strcmp(suf, "mla_epi32") == 0 || strcmp(suf, "mls_epi32") == 0) {
        if (!arg0_ref || !arg1_ref || !arg2_ref) return false;
        bool is_sub = (suf[2] == 's');
        bool is_int = (strstr(suf, "epi32") != NULL);
        int acc_addr = lower_expr(c, arena, arg0_ref);
        int a_addr = lower_expr(c, arena, arg1_ref);
        int b_addr = lower_expr(c, arena, arg2_ref);
        int res_addr = zc_simd_alloc_res128(c, NULL);
        if (zc_simd_has_hw128(c)) {
            int vacc = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
            int vp = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            zc_simd_emit_vload(c, vacc, acc_addr);
            zc_simd_emit_vload(c, va, a_addr);
            zc_simd_emit_vload(c, vb, b_addr);
            zc_simd_emit_vbin(c, is_int ? OP_VPMULLD : OP_VMULPS, vp, va, vb);
            Opcode aop = is_int ? (is_sub ? OP_VPSUBD : OP_VPADDD)
                                : (is_sub ? OP_VSUBPS : OP_VADDPS);
            zc_simd_emit_vbin(c, aop, vr, vacc, vp);
            zc_simd_emit_vstore(c, res_addr, vr);
        } else {
            for (size_t i = 0; i < 4; i++) {
                int lacc = zc_simd_lane_addr(c, acc_addr, i * 4);
                int la = zc_simd_lane_addr(c, a_addr, i * 4);
                int lb = zc_simd_lane_addr(c, b_addr, i * 4);
                int lr = zc_simd_lane_addr(c, res_addr, i * 4);
                int vacc = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                int vp = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                if (is_int) {
                    ir_emit_load_32(c, vacc, lacc);
                    ir_emit_load_32(c, va, la);
                    ir_emit_load_32(c, vb, lb);
                    ir_emit_mul(c, vp, va, vb);
                    if (is_sub) ir_emit_sub(c, vr, vacc, vp);
                    else        ir_emit_add(c, vr, vacc, vp);
                    ir_emit_store_32(c, vr, lr);
                } else {
                    ir_emit_vloadss(c, (uint32_t)vacc, (uint32_t)lacc);
                    ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la);
                    ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb);
                    ir_emit_fmul(c, (uint32_t)vp, (uint32_t)va, (uint32_t)vb);
                    if (is_sub) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)vacc, (uint32_t)vp);
                    else        ir_emit_fadd(c, (uint32_t)vr, (uint32_t)vacc, (uint32_t)vp);
                    ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                }
            }
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    /* 7. Lane insertion: vset_lane_{f32,f64,epi32}(vec, val, idx) */
    if (strncmp(suf, "set_lane_", 9) == 0) {
        if (!arg0_ref || !arg1_ref || !arg2_ref) return false;
        const char *ts = suf + 9;
        bool is_fp = (strcmp(ts, "f32") == 0 || strcmp(ts, "f64") == 0);
        if (!is_fp && strcmp(ts, "epi32") != 0) return false;
        size_t esz = (strcmp(ts, "f64") == 0) ? 8 : 4;
        size_t lanes = 16 / esz;

        int vec_addr = lower_expr(c, arena, arg0_ref);
        c->expr.is_float = 0;
        int val = lower_expr(c, arena, arg1_ref);
        bool val_flt = (c->expr.is_float != 0);
        if (is_fp && !val_flt) {
            int tf = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)tf, (uint32_t)val);
            val = tf;
        } else if (!is_fp && val_flt) {
            int ti = zc_alloc_temp(c);
            ir_emit_cvttsd2si(c, (uint32_t)ti, (uint32_t)val);
            val = ti;
        }

        int res_addr = zc_simd_alloc_res128(c, NULL);
        zc_simd_copy128(c, res_addr, vec_addr);

        int64_t idx_const = 0;
        int dst_lane;
        if (zc_ast_const_eval(c, arena, arg2_ref, &idx_const)) {
            size_t lane = (size_t)idx_const & (lanes - 1);
            dst_lane = zc_simd_lane_addr(c, res_addr, lane * esz);
        } else {
            int idx_t = lower_expr(c, arena, arg2_ref);
            int mask = zc_alloc_temp(c), masked = zc_alloc_temp(c);
            ir_emit_mov_imm(c, mask, (int64_t)(lanes - 1));
            ir_emit_and(c, masked, idx_t, mask);
            int sz_t = zc_alloc_temp(c), off_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sz_t, (int64_t)esz);
            ir_emit_mul(c, off_t, masked, sz_t);
            dst_lane = zc_alloc_temp(c);
            ir_emit_add(c, dst_lane, res_addr, off_t);
        }

        if (is_fp) {
            if (esz == 4) ir_emit_vstoress(c, (uint32_t)dst_lane, (uint32_t)val);
            else          ir_emit_vstoresd(c, (uint32_t)dst_lane, (uint32_t)val);
        } else {
            ir_emit_store_32(c, val, dst_lane);
        }
        c->expr.is_float = 0;
        *out_temp = res_addr;
        return true;
    }

    return false;
}
