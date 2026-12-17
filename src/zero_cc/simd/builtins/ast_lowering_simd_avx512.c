/* AVX-512 512-bit forms: hardware-only ops, integer SIMD, masked binary ops, conflict/expand/compress, gather/scatter, broadcast, rounding control, embedded-broadcast arithmetic, masked loads/stores/blends and vector comparisons producing masks.
 * Split out of lowering/builtins/builtins.c (2026-12-02); the lowering
 * blocks below are verbatim moves inside this handler wrapper. */
#include "zero_cc/simd/builtins/ast_lowering_simd.h"

bool zc_simd_lower_avx512(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                         ZeroCCASTNode *node, const char *suf, int *out_temp) {
    ASTRef refs[5];
    zc_simd_builtin_args(arena, node, refs);
    ASTRef arg0_ref = refs[0], arg1_ref = refs[1], arg2_ref = refs[2], arg3_ref = refs[3], arg4_ref = refs[4];

    /* 0. 512-bit AVX-512 Operations (hardware EVEX encoding on x86-64 when -mavx512f, else 16-lane/8-lane scalar fallback) */
    if (strncmp(suf, "512_", 4) == 0) {
        const char *s512 = suf + 4;

        /* AVX-512 hardware-only ops (variable shifts, int<->float conversion, sqrt, abs).
         * The <immintrin.h> wrappers select a plain C lane loop when AVX-512 is not
         * enabled (-mavx512f), so these builtins are only reached with real EVEX. */
        {
            static const struct { const char *suffix; Opcode vop; int nin; uint8_t esz; } hwops512[] = {
                {"psllvd", OP_V512_PSLLVD, 2, 0}, {"psrlvd", OP_V512_PSRLVD, 2, 0}, {"psravd", OP_V512_PSRAVD, 2, 0},
                {"psllvq", OP_V512_PSLLVQ, 2, 0}, {"psrlvq", OP_V512_PSRLVQ, 2, 0}, {"psravq", OP_V512_PSRAVQ, 2, 0},
                {"cvtdq2ps", OP_V512_CVTDQ2PS, 1, 0}, {"cvtps2dq", OP_V512_CVTPS2DQ, 1, 0}, {"cvttps2dq", OP_V512_CVTTPS2DQ, 1, 0},
                {"sqrtps", OP_V512_SQRTPS, 1, 0}, {"sqrtpd", OP_V512_SQRTPD, 1, 0},
                {"pabsd", OP_V512_PABSD, 1, 0}, {"pabsq", OP_V512_PABSQ, 1, 0},
                {"fmadd231ph", OP_V512_FMADD231PH, 3, 2},
                {"comieqsh", OP_V512_COMIEQSH, 2, 2},
                {"comiltsh", OP_V512_COMILTSH, 2, 2},
                {"comilesh", OP_V512_COMILESH, 2, 2},
                {"comigtsh", OP_V512_COMIGTSH, 2, 2},
                {"comigesh", OP_V512_COMIGESH, 2, 2},
                {"comineqsh", OP_V512_COMINEQSH, 2, 2},
                {"cvtsi2sh", OP_V512_CVTSI2SH, 2, 2},
                {"cvtsi642sh", OP_V512_CVTSI642SH, 2, 2},
                {"cvtsh2si", OP_V512_CVTSH2SI, 2, 2},
                {"cvtsh2si64", OP_V512_CVTSH2SI64, 2, 2},
                {"cvttsh2si", OP_V512_CVTTSH2SI, 2, 2},
                {"cvttsh2si64", OP_V512_CVTTSH2SI64, 2, 2},
                {"addsh", OP_V512_ADDSH, 2, 2},
                {"subsh", OP_V512_SUBSH, 2, 2},
                {"mulsh", OP_V512_MULSH, 2, 2},
                {"divsh", OP_V512_DIVSH, 2, 2},
                {"minsh", OP_V512_MINSH, 2, 2},
                {"maxsh", OP_V512_MAXSH, 2, 2},
                {"sqrtsh", OP_V512_SQRTSH, 2, 2},
                {"cvtss2sh", OP_V512_CVTSS2SH, 2, 2},
                {"cvtsh2ss", OP_V512_CVTSH2SS, 2, 2},
                {"cvtsd2sh", OP_V512_CVTSD2SH, 2, 2},
                {"cvtsh2sd", OP_V512_CVTSH2SD, 2, 2},
                {"fmadd132sh", OP_V512_FMADD132SH, 3, 2},
                {"fmsub132sh", OP_V512_FMSUB132SH, 3, 2},
                {"fnmadd132sh", OP_V512_FNMADD132SH, 3, 2},
                {"fnmsub132sh", OP_V512_FNMSUB132SH, 3, 2},
                {"fmaddcph", OP_V512_FMADDCPH, 3, 0},
                {"fcmaddcph", OP_V512_FCMADDCPH, 3, 0},
                {"mulcph", OP_V512_MULCPH, 2, 0},
                {"cmulcph", OP_V512_CMULCPH, 2, 0},
                {"sqrtph", OP_V512_SQRTPH, 1, 2},
                {"cvtps2phx", OP_V512_CVTPS2PHX, 1, 2},
                {"cvtph2psx", OP_V512_CVTPH2PSX, 1, 2},
                {"cvtw2ph", OP_V512_CVTW2PH, 1, 2},
                {"cvtph2w", OP_V512_CVTPH2W, 1, 2},
                {"cvttph2w", OP_V512_CVTTPH2W, 1, 2},
                {"maxph", OP_V512_MAXPH, 2, 2},
                {"minph", OP_V512_MINPH, 2, 2},
                {"divph", OP_V512_DIVPH, 2, 2},
                {"mulph", OP_V512_MULPH, 2, 2},
                {"subph", OP_V512_SUBPH, 2, 2},
                {"addph", OP_V512_ADDPH, 2, 2},
                {"cvtne2ps2bf16", OP_V512_CVTNE2PS2BF16, 2, 0},
                {"cvtneps2bf16", OP_V512_CVTNEPS2BF16, 1, 0},
                {"dpbf16ps", OP_V512_DPBF16PS, 3, 0},
                {"compressw", OP_V512_COMPRESSW, 1, 2},
                {"compressb", OP_V512_COMPRESSB, 1, 1},
                {"permi2b", OP_V512_PERMI2B, 3, 1},
                {"permt2b", OP_V512_PERMT2B, 3, 1},
                {"expandw", OP_V512_EXPANDW, 1, 2},
                {"expandb", OP_V512_EXPANDB, 1, 1},
                {"multishiftqb", OP_V512_MULTISHIFTQB, 2, 1},
                {"permb", OP_V512_PERMB, 2, 1},
                {"dpwssds", OP_V512_DPWSSDS, 3, 0},
                {"dpwssd", OP_V512_DPWSSD, 3, 0},
                {"dpbusds", OP_V512_DPBUSDS, 3, 0},
                {"dpbusd", OP_V512_DPBUSD, 3, 0},
                {"madd52lo", OP_V512_MADD52LO, 3, 0},
                {"popcntq", OP_V512_POPCNTQ, 1, 0},
                {"popcntd", OP_V512_POPCNTD, 1, 0},
            };
            bool hw_mask = (strncmp(s512, "mask_", 5) == 0);
            bool hw_maskz = (strncmp(s512, "maskz_", 6) == 0);
            const char *hw_name = hw_maskz ? s512 + 6 : (hw_mask ? s512 + 5 : s512);
            /* "<op>_rnd": scalar FP16 embedded-rounding form; the last argument is a literal
             * rounding mode 0..3 (rn, rd, ru, rz) and the name before the suffix selects the op. */
            char hw_name_buf[48];
            bool hw_rnd = false;
            {
                size_t hl = strlen(hw_name);
                if (!hw_mask && !hw_maskz && hl > 4 && hl < sizeof(hw_name_buf) + 4 && strcmp(hw_name + hl - 4, "_rnd") == 0) {
                    memcpy(hw_name_buf, hw_name, hl - 4);
                    hw_name_buf[hl - 4] = 0;
                    hw_name = hw_name_buf;
                    hw_rnd = true;
                }
            }
            for (size_t k = 0; k < sizeof(hwops512) / sizeof(hwops512[0]); k++) {
                if (strcmp(hw_name, hwops512[k].suffix) != 0) continue;
                if (!zc_simd_has_hw512(c)) return false;
                if (hwops512[k].vop == OP_V512_MADD52LO && (hw_mask || hw_maskz || hw_rnd)) return false;
                int nin = hwops512[k].nin;
                /* arg order: plain (a[,b]); mask_ (src,k,a[,b]); maskz_ (a[,b],k) */
                ASTRef refs[4] = {arg0_ref, arg1_ref, arg2_ref, arg3_ref};
                ASTRef src_r = AST_NULL, k_r = AST_NULL, a_r, b_r = AST_NULL;
                /* nin == 3: accumulating op (VNNI, VPERMI2x): arg 0 is the accumulator/src,
                 * plain (acc,a,b); mask_ (acc,k,a,b); maskz_ (acc,a,b,k). */
                if (nin == 3) {
                    src_r = refs[0];
                    if (hw_mask)       { k_r = refs[1]; a_r = refs[2]; b_r = refs[3]; }
                    else if (hw_maskz) { a_r = refs[1]; b_r = refs[2]; k_r = refs[3]; }
                    else               { a_r = refs[1]; b_r = refs[2]; }
                }
                else if (hw_mask)  { src_r = refs[0]; k_r = refs[1]; a_r = refs[2]; b_r = refs[3]; }
                else if (hw_maskz) { a_r = refs[0]; b_r = (nin == 2) ? refs[1] : AST_NULL; k_r = refs[nin]; }
                else               { a_r = refs[0]; b_r = (nin == 2) ? refs[1] : AST_NULL; }
                if (!a_r || (nin >= 2 && !b_r) || ((hw_mask || hw_maskz) && !k_r) || ((hw_mask || nin == 3) && !src_r)) return false;
                int k_val = k_r ? lower_expr(c, arena, k_r) : 0;
                int src_addr = src_r ? lower_expr(c, arena, src_r) : 0;
                int a_addr = lower_expr(c, arena, a_r);
                int b_addr = b_r ? lower_expr(c, arena, b_r) : 0;
                int res_addr = zc_simd_alloc_res512(c, NULL);
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int mask_mode = hw_maskz ? 2 : (hw_mask ? 1 : 0);
                if (hw_rnd) {
                    ASTRef rr = refs[nin];
                    ZeroCCASTNode *rn = rr ? zero_cc_ast_get(arena, rr) : NULL;
                    if (!rn || rn->tag != NODE_INT) return false; /* needs a literal rounding mode */
                    mask_mode |= ((int)(rn->int_val & 3) + 1) << 2;
                }
                if ((mask_mode & 3) > 0) {
                    /* Opmask move width from element size: word elements
                     * (32 lanes) need kmovd, byte elements (64 lanes) kmovq;
                     * the default kmovw covers at most 16 lanes and silently
                     * dropped mask bits 16+ (imm: 0 = kmovw, 1 = kmovd,
                     * 2 = kmovq). */
                    int kw = (hwops512[k].esz == 1) ? 2 : (hwops512[k].esz == 2) ? 1 : 0;
                    ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .imm = kw, .flags_out = 0xFF, .flags_in = 0xFF});
                }
                int vr = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                if (mask_mode == 1 || nin == 3) zc_simd_emit_v512_load(c, vr, src_addr);
                zc_simd_emit_v512_load(c, va, a_addr);
                if (nin >= 2) zc_simd_emit_v512_load(c, vb, b_addr);
                ir_emit(c, (Instr){.op = hwops512[k].vop, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va,
                                   .temp_src2 = (nin >= 2) ? (uint32_t)vb : TEMP_NONE, .cond = (uint8_t)mask_mode,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
                c->expr.is_float = 0;
                *out_temp = res_addr;
                return true;
            }
        }

        static const struct {
            const char *suffix;
            Opcode vop;
            uint8_t alu;   /* 0=add, 1=sub, 2=mul, 3=div, 4=and, 5=or, 6=xor, 7=andnot */
            uint8_t is_fp; /* 1=float/double, 0=int32/bits */
            uint8_t esz;   /* 1, 2, 4, 8 */
        } binops512[] = {
            {"addps", OP_V512_ADDPS,  0, 1, 4},
            {"subps", OP_V512_SUBPS,  1, 1, 4},
            {"mulps", OP_V512_MULPS,  2, 1, 4},
            {"divps", OP_V512_DIVPS,  3, 1, 4},
            {"addpd", OP_V512_ADDPD,  0, 1, 8},
            {"subpd", OP_V512_SUBPD,  1, 1, 8},
            {"mulpd", OP_V512_MULPD,  2, 1, 8},
            {"divpd", OP_V512_DIVPD,  3, 1, 8},
            {"andps", OP_V512_ANDPS,  4, 0, 4},
            {"orps",  OP_V512_VORPS,  5, 0, 4},
            {"xorps", OP_V512_VXORPS, 6, 0, 4},
            /* AVX-512 Integer SIMD operations (Sprint 202) */
            {"paddd",  OP_V512_PADDD,  0, 0, 4},
            {"psubd",  OP_V512_PSUBD,  1, 0, 4},
            {"pmulld", OP_V512_PMULLD, 2, 0, 4},
            {"paddq",  OP_V512_PADDQ,  0, 0, 8},
            {"psubq",  OP_V512_PSUBQ,  1, 0, 8},
            {"pmullq", OP_V512_PMULLQ, 2, 0, 8},
            {"pandd",  OP_V512_PANDD,  4, 0, 4},
            {"pord",   OP_V512_PORD,   5, 0, 4},
            {"pxord",  OP_V512_PXORD,  6, 0, 4},
            {"pandnd", OP_V512_PANDND, 7, 0, 4},
            {"paddb",  OP_V512_PADDB,  0, 0, 1},
            {"psubb",  OP_V512_PSUBB,  1, 0, 1},
            {"paddw",  OP_V512_PADDW,  0, 0, 2},
            {"psubw",  OP_V512_PSUBW,  1, 0, 2},
            {"pmullw", OP_V512_PMULLW, 2, 0, 2},
            {"pminsd", OP_V512_PMINSD, 8, 0, 4},
            {"pmaxsd", OP_V512_PMAXSD, 9, 0, 4},
            {"pminud", OP_V512_PMINUD, 10, 0, 4},
            {"pmaxud", OP_V512_PMAXUD, 11, 0, 4},
            {"permd",  OP_V512_PERMD,  12, 0, 4},
            {"permps", OP_V512_PERMPS, 12, 0, 4},
            {"minps",  OP_V512_MINPS,  8, 1, 4},
            {"maxps",  OP_V512_MAXPS,  9, 1, 4},
            {"minpd",  OP_V512_MINPD,  8, 1, 8},
            {"maxpd",  OP_V512_MAXPD,  9, 1, 8},
            {"pminsq", OP_V512_PMINSQ, 8, 0, 8},
            {"pmaxsq", OP_V512_PMAXSQ, 9, 0, 8},
            {"pminuq", OP_V512_PMINUQ, 10, 0, 8},
            {"pmaxuq", OP_V512_PMAXUQ, 11, 0, 8},
        };
        for (size_t k = 0; k < sizeof(binops512) / sizeof(binops512[0]); k++) {
            if (strcmp(s512, binops512[k].suffix) != 0) continue;
            if (!arg0_ref || !arg1_ref) return false;
            int a_addr = lower_expr(c, arena, arg0_ref);
            int b_addr = lower_expr(c, arena, arg1_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);
            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, va, a_addr);
                zc_simd_emit_v512_load(c, vb, b_addr);
                zc_simd_emit_v512_bin(c, binops512[k].vop, vr, va, vb);
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else if (binops512[k].alu == 12) {
                zc_simd_emul_permute32(c, res_addr, a_addr, b_addr);
            } else {
                size_t esz = binops512[k].esz;
                size_t lanes = 64 / esz;
                for (size_t i = 0; i < lanes; i++) {
                    int la = zc_simd_lane_addr(c, a_addr, i * esz);
                    int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int lr = zc_simd_lane_addr(c, res_addr, i * esz);
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (binops512[k].is_fp) {
                        if (esz == 4) { ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb); }
                        else          { ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb); }
                        if (binops512[k].alu == 0)      ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops512[k].alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops512[k].alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops512[k].alu == 3) ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (binops512[k].alu == 8 || binops512[k].alu == 9) {
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)va);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)va);
                            ir_emit_cmp(c, (uint32_t)vb, (uint32_t)va);
                            int cc = zc_alloc_temp(c);
                            ir_emit_cond_set(c, (uint32_t)cc, (binops512[k].alu == 8) ? CC_LT : CC_GT);
                            uint16_t l_skip = (uint16_t)c->ir.next_label++;
                            ir_emit_je(c, (uint32_t)cc, l_skip);
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vb);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vb);
                            ir_emit_label(c, l_skip);
                        }
                        if (binops512[k].alu <= 3) {
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
                        }
                    } else if (esz == 8) {
                        ir_emit_deref(c, va, la);
                        ir_emit_deref(c, vb, lb);
                        if (binops512[k].alu == 0) ir_emit_add(c, vr, va, vb);
                        else if (binops512[k].alu == 1) ir_emit_sub(c, vr, va, vb);
                        else if (binops512[k].alu == 2) ir_emit_mul(c, vr, va, vb);
                        else if (binops512[k].alu == 4) ir_emit_and(c, vr, va, vb);
                        else if (binops512[k].alu == 5) ir_emit_or(c, vr, va, vb);
                        else if (binops512[k].alu == 6) ir_emit_xor(c, vr, va, vb);
                        else if (binops512[k].alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                        else if (binops512[k].alu >= 8 && binops512[k].alu <= 11) zc_simd_emul_minmax64(c, vr, va, vb, binops512[k].alu);
                        ir_emit_store_64(c, vr, lr);
                    } else if (esz == 4) {
                        ir_emit_load_32(c, va, la);
                        ir_emit_load_32(c, vb, lb);
                        if (binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 2) ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 4) ir_emit(c, (Instr){.op = OP_AND, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 5) ir_emit(c, (Instr){.op = OP_OR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 6) ir_emit(c, (Instr){.op = OP_XOR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                        else if (binops512[k].alu >= 8 && binops512[k].alu <= 11) zc_simd_emul_minmax32(c, vr, va, vb, binops512[k].alu);
                        ir_emit_store_32(c, vr, lr);
                    } else if (esz == 2) {
                        ir_emit_load_16(c, va, la);
                        ir_emit_load_16(c, vb, lb);
                        if (binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 2) ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_16(c, vr, lr);
                    } else if (esz == 1) {
                        ir_emit_load_byte(c, va, la);
                        ir_emit_load_byte(c, vb, lb);
                        if (binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_byte(c, vr, lr);
                    }
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Masked Binary Operations (Sprint 201 & Sprint 202) */
        static const struct {
            const char *suffix;
            Opcode vop;
            uint8_t alu;
            uint8_t is_fp;
            uint8_t esz;
        } mask_binops512[] = {
            {"addps", OP_V512_MASK_ADDPS, 0, 1, 4},
            {"subps", OP_V512_MASK_SUBPS, 1, 1, 4},
            {"mulps", OP_V512_MASK_MULPS, 2, 1, 4},
            {"divps", OP_V512_MASK_DIVPS, 3, 1, 4},
            {"addpd", OP_V512_MASK_ADDPD, 0, 1, 8},
            {"subpd", OP_V512_MASK_SUBPD, 1, 1, 8},
            {"mulpd", OP_V512_MASK_MULPD, 2, 1, 8},
            {"divpd", OP_V512_MASK_DIVPD, 3, 1, 8},
            {"paddd",  OP_V512_PADDD,  0, 0, 4},
            {"psubd",  OP_V512_PSUBD,  1, 0, 4},
            {"pmulld", OP_V512_PMULLD, 2, 0, 4},
            {"paddq",  OP_V512_PADDQ,  0, 0, 8},
            {"psubq",  OP_V512_PSUBQ,  1, 0, 8},
            {"pmullq", OP_V512_PMULLQ, 2, 0, 8},
            {"pandd",  OP_V512_PANDD,  4, 0, 4},
            {"pord",   OP_V512_PORD,   5, 0, 4},
            {"pxord",  OP_V512_PXORD,  6, 0, 4},
            {"pandnd", OP_V512_PANDND, 7, 0, 4},
            {"paddb",  OP_V512_PADDB,  0, 0, 1},
            {"psubb",  OP_V512_PSUBB,  1, 0, 1},
            {"paddw",  OP_V512_PADDW,  0, 0, 2},
            {"psubw",  OP_V512_PSUBW,  1, 0, 2},
            {"pmullw", OP_V512_PMULLW, 2, 0, 2},
            {"pminsd", OP_V512_PMINSD, 8, 0, 4},
            {"pmaxsd", OP_V512_PMAXSD, 9, 0, 4},
            {"pminud", OP_V512_PMINUD, 10, 0, 4},
            {"pmaxud", OP_V512_PMAXUD, 11, 0, 4},
            {"minps",  OP_V512_MINPS,  8, 1, 4},
            {"maxps",  OP_V512_MAXPS,  9, 1, 4},
            {"minpd",  OP_V512_MINPD,  8, 1, 8},
            {"maxpd",  OP_V512_MAXPD,  9, 1, 8},
            {"pminsq", OP_V512_PMINSQ, 8, 0, 8},
            {"pmaxsq", OP_V512_PMAXSQ, 9, 0, 8},
            {"pminuq", OP_V512_PMINUQ, 10, 0, 8},
            {"pmaxuq", OP_V512_PMAXUQ, 11, 0, 8},
        };
        for (size_t k = 0; k < sizeof(mask_binops512) / sizeof(mask_binops512[0]); k++) {
            bool is_mask = (strncmp(s512, "mask_", 5) == 0 && strcmp(s512 + 5, mask_binops512[k].suffix) == 0);
            bool is_maskz = (strncmp(s512, "maskz_", 6) == 0 && strcmp(s512 + 6, mask_binops512[k].suffix) == 0);
            if (!is_mask && !is_maskz) continue;

            int z = is_maskz ? 1 : 0;
            ASTRef src_ref = is_mask ? arg0_ref : AST_NULL;
            ASTRef k_ref   = is_mask ? arg1_ref : arg2_ref;
            ASTRef a_ref   = is_mask ? arg2_ref : arg0_ref;
            ASTRef b_ref   = AST_NULL;
            if (is_mask) {
                ZeroCCASTNode *a_node = arg2_ref ? zero_cc_ast_get(arena, arg2_ref) : NULL;
                b_ref = a_node ? a_node->next : AST_NULL;
            } else {
                b_ref = arg1_ref;
            }
            if (!k_ref || !a_ref || !b_ref) return false;

            int k_val = lower_expr(c, arena, k_ref);
            int a_addr = lower_expr(c, arena, a_ref);
            int b_addr = lower_expr(c, arena, b_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                /* Byte/word forms have 64/32 lanes: kmovd/kmovq, not kmovw. */
                int kw = (mask_binops512[k].esz == 1) ? 2 : (mask_binops512[k].esz == 2) ? 1 : 0;
                ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .imm = kw, .flags_out = 0xFF, .flags_in = 0xFF});
                int vr = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                if (!z && src_ref) {
                    int src_addr = lower_expr(c, arena, src_ref);
                    zc_simd_emit_v512_load(c, vr, src_addr);
                }
                zc_simd_emit_v512_load(c, va, a_addr);
                zc_simd_emit_v512_load(c, vb, b_addr);
                bool is_new_int = (mask_binops512[k].vop >= OP_V512_PADDD && mask_binops512[k].vop <= OP_V512_PMAXUQ);
                uint8_t m_cond = is_new_int ? (uint8_t)(z ? 2 : 1) : 0;
                int32_t m_imm = is_new_int ? 0 : (int32_t)z;
                ir_emit(c, (Instr){.op = mask_binops512[k].vop, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .imm = m_imm, .cond = m_cond, .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                size_t esz = mask_binops512[k].esz;
                size_t lanes = 64 / esz;
                if (!z && src_ref) {
                    int src_addr = lower_expr(c, arena, src_ref);
                    zc_simd_copy512(c, res_addr, src_addr);
                } else {
                    int zt = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zt, 0);
                    for (size_t i = 0; i < 16; i++) {
                        int da = zc_simd_lane_addr(c, res_addr, i * 4);
                        ir_emit_store_32(c, zt, da);
                    }
                }
                for (size_t i = 0; i < lanes; i++) {
                    int t_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
                    int t_bit = zc_alloc_temp(c);
                    ir_emit_and(c, t_bit, k_val, t_mask);
                    uint16_t l_skip = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)t_bit, l_skip);

                    int la = zc_simd_lane_addr(c, a_addr, i * esz);
                    int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int lr = zc_simd_lane_addr(c, res_addr, i * esz);
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (mask_binops512[k].is_fp) {
                        if (esz == 4) { ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb); }
                        else          { ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la); ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb); }
                        if (mask_binops512[k].alu == 0)      ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (mask_binops512[k].alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (mask_binops512[k].alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (mask_binops512[k].alu == 3) ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (mask_binops512[k].alu == 8 || mask_binops512[k].alu == 9) {
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)va);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)va);
                            ir_emit_cmp(c, (uint32_t)vb, (uint32_t)va);
                            int cc = zc_alloc_temp(c);
                            ir_emit_cond_set(c, (uint32_t)cc, (mask_binops512[k].alu == 8) ? CC_LT : CC_GT);
                            uint16_t l_s = (uint16_t)c->ir.next_label++;
                            ir_emit_je(c, (uint32_t)cc, l_s);
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vb);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vb);
                            ir_emit_label(c, l_s);
                        }
                        if (mask_binops512[k].alu <= 3) {
                            if (esz == 4) ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                            else          ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
                        }
                    } else if (esz == 8) {
                        ir_emit_deref(c, va, la);
                        ir_emit_deref(c, vb, lb);
                        if (mask_binops512[k].alu == 0) ir_emit_add(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 1) ir_emit_sub(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 2) ir_emit_mul(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 4) ir_emit_and(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 5) ir_emit_or(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 6) ir_emit_xor(c, vr, va, vb);
                        else if (mask_binops512[k].alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                        else if (mask_binops512[k].alu >= 8 && mask_binops512[k].alu <= 11) zc_simd_emul_minmax64(c, vr, va, vb, mask_binops512[k].alu);
                        ir_emit_store_64(c, vr, lr);
                    } else if (esz == 4) {
                        ir_emit_load_32(c, va, la);
                        ir_emit_load_32(c, vb, lb);
                        if (mask_binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 2) ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 4) ir_emit(c, (Instr){.op = OP_AND, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 5) ir_emit(c, (Instr){.op = OP_OR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 6) ir_emit(c, (Instr){.op = OP_XOR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                        else if (mask_binops512[k].alu >= 8 && mask_binops512[k].alu <= 11) zc_simd_emul_minmax32(c, vr, va, vb, mask_binops512[k].alu);
                        ir_emit_store_32(c, vr, lr);
                    } else if (esz == 2) {
                        ir_emit_load_16(c, va, la);
                        ir_emit_load_16(c, vb, lb);
                        if (mask_binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 2) ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 2, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_16(c, vr, lr);
                    } else if (esz == 1) {
                        ir_emit_load_byte(c, va, la);
                        ir_emit_load_byte(c, vb, lb);
                        if (mask_binops512[k].alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        else if (mask_binops512[k].alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                        ir_emit_store_byte(c, vr, lr);
                    }

                    ir_emit_label(c, l_skip);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512CD Conflict, Expand, Compress (Sprint 278) */
        bool is_conflict = (strstr(s512, "conflict") != NULL);
        bool is_expand = (strstr(s512, "expand") != NULL);
        bool is_compress = (strstr(s512, "compress") != NULL);
        if (is_conflict || is_expand || is_compress) {
            bool is_mask = (strncmp(s512, "mask_", 5) == 0);
            bool is_maskz = (strncmp(s512, "maskz_", 6) == 0);
            bool is_q = (s512[strlen(s512) - 1] == 'q');
            size_t esz = is_q ? 8 : 4;
            int mask_mode = is_maskz ? 2 : (is_mask ? 1 : 0);

            ASTRef src_ref = is_mask ? arg0_ref : AST_NULL;
            ASTRef k_ref   = is_mask ? arg1_ref : (is_maskz ? arg1_ref : AST_NULL);
            ASTRef a_ref   = is_mask ? arg2_ref : arg0_ref;
            if (!a_ref) return false;
            if ((is_mask || is_maskz) && !k_ref) return false;

            int k_val = k_ref ? lower_expr(c, arena, k_ref) : 0;
            int a_addr = lower_expr(c, arena, a_ref);
            int src_addr = src_ref ? lower_expr(c, arena, src_ref) : 0;
            int res_addr = zc_simd_alloc_res512(c, NULL);

            Opcode op;
            if (is_conflict) op = is_q ? OP_V512_CONFLICTQ : OP_V512_CONFLICTD;
            else if (is_expand) op = is_q ? OP_V512_EXPANDQ : OP_V512_EXPANDD;
            else op = is_q ? OP_V512_COMPRESSQ : OP_V512_COMPRESSD;

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                if (mask_mode > 0) {
                    ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                }
                int vr = zc_alloc_temp(c), va = zc_alloc_temp(c);
                if (mask_mode == 1 && src_addr) {
                    zc_simd_emit_v512_load(c, vr, src_addr);
                }
                zc_simd_emit_v512_load(c, va, a_addr);
                ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = TEMP_NONE, .cond = (uint8_t)mask_mode, .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                if (is_conflict) {
                    zc_simd_emul_conflict(c, res_addr, a_addr, esz, k_val, mask_mode, src_addr);
                } else if (is_expand) {
                    zc_simd_emul_expand(c, res_addr, a_addr, esz, k_val, mask_mode, src_addr);
                } else {
                    zc_simd_emul_compress(c, res_addr, a_addr, esz, k_val, mask_mode, src_addr);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Gather and Scatter (Sprint 280) */
        bool is_gather = (strstr(s512, "gather") != NULL);
        bool is_scatter = (strstr(s512, "scatter") != NULL);
        if (is_gather || is_scatter) {
            bool is_mask = (strncmp(s512, "mask_", 5) == 0);
            bool is_maskz = (strncmp(s512, "maskz_", 6) == 0);
            size_t esz = (strstr(s512, "pd") != NULL || strstr(s512, "qq") != NULL) ? 8 : 4;
            int mask_mode = is_maskz ? 2 : (is_mask ? 1 : 0);

            Opcode op;
            if (is_gather) {
                if (strstr(s512, "dps")) op = OP_V512_GATHERDPS;
                else if (strstr(s512, "dd")) op = OP_V512_PGATHERDD;
                else if (strstr(s512, "qpd")) op = OP_V512_GATHERQPD;
                else op = OP_V512_PGATHERQQ;
            } else {
                if (strstr(s512, "dps")) op = OP_V512_SCATTERDPS;
                else if (strstr(s512, "dd")) op = OP_V512_PSCATTERDD;
                else if (strstr(s512, "qpd")) op = OP_V512_SCATTERQPD;
                else op = OP_V512_PSCATTERQQ;
            }

            ASTRef base_ref = AST_NULL;
            ASTRef vidx_ref = AST_NULL;
            ASTRef vdata_ref = AST_NULL;
            ASTRef scale_ref = AST_NULL;
            ASTRef k_ref = AST_NULL;
            ASTRef src_ref = AST_NULL;

            if (is_gather) {
                if (is_mask) {
                    src_ref = arg0_ref;
                    k_ref = arg1_ref;
                    vidx_ref = arg2_ref;
                    base_ref = arg3_ref;
                    scale_ref = arg4_ref;
                } else if (is_maskz) {
                    k_ref = arg0_ref;
                    vidx_ref = arg1_ref;
                    base_ref = arg2_ref;
                    scale_ref = arg3_ref;
                } else {
                    vidx_ref = arg0_ref;
                    base_ref = arg1_ref;
                    scale_ref = arg2_ref;
                }
            } else {
                if (is_mask) {
                    base_ref = arg0_ref;
                    k_ref = arg1_ref;
                    vidx_ref = arg2_ref;
                    vdata_ref = arg3_ref;
                    scale_ref = arg4_ref;
                } else {
                    base_ref = arg0_ref;
                    vidx_ref = arg1_ref;
                    vdata_ref = arg2_ref;
                    scale_ref = arg3_ref;
                }
            }

            int scale = (int)esz;
            if (scale_ref) {
                ZeroCCASTNode *sn = zero_cc_ast_get(arena, scale_ref);
                if (sn && sn->tag == NODE_INT && sn->int_val > 0) scale = (int)sn->int_val;
            }

            int base_gpr = base_ref ? lower_expr(c, arena, base_ref) : 0;
            int idx_addr = vidx_ref ? lower_expr(c, arena, vidx_ref) : 0;
            int data_addr = vdata_ref ? lower_expr(c, arena, vdata_ref) : 0;
            int src_addr = src_ref ? lower_expr(c, arena, src_ref) : 0;

            int k_val = 0;
            if (k_ref) {
                k_val = lower_expr(c, arena, k_ref);
            } else {
                k_val = zc_alloc_temp(c);
                ir_emit_mov_imm(c, k_val, (esz == 8) ? 0xFF : 0xFFFF);
            }

            if (is_gather) {
                int res_addr = zc_simd_alloc_res512(c, NULL);
                if (zc_simd_has_hw512(c)) {
                    c->tgt.used_avx512 = true;
                    c->tgt.used_avx = true;
                    ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                    int vr = zc_alloc_temp(c);
                    if (mask_mode == 1 && src_addr) zc_simd_emit_v512_load(c, vr, src_addr);
                    int vidx = zc_alloc_temp(c);
                    zc_simd_emit_v512_load(c, vidx, idx_addr);
                    ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)base_gpr, .temp_src2 = (uint32_t)vidx, .imm = (uint32_t)scale, .flags_out = 0xFF, .flags_in = 0xFF});
                    zc_simd_emit_v512_store(c, res_addr, vr);
                } else {
                    zc_simd_emul_gather(c, res_addr, base_gpr, idx_addr, scale, esz, k_val, mask_mode, src_addr);
                }
                c->expr.is_float = 0;
                *out_temp = res_addr;
                return true;
            } else {
                if (zc_simd_has_hw512(c)) {
                    c->tgt.used_avx512 = true;
                    c->tgt.used_avx = true;
                    ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                    int vdata = zc_alloc_temp(c);
                    zc_simd_emit_v512_load(c, vdata, data_addr);
                    int vidx = zc_alloc_temp(c);
                    zc_simd_emit_v512_load(c, vidx, idx_addr);
                    ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vdata, .temp_src1 = (uint32_t)base_gpr, .temp_src2 = (uint32_t)vidx, .imm = (uint32_t)scale, .flags_out = 0xFF, .flags_in = 0xFF});
                } else {
                    zc_simd_emul_scatter(c, base_gpr, idx_addr, data_addr, scale, esz, k_val, mask_mode);
                }
                c->expr.is_float = 0;
                *out_temp = 0;
                return true;
            }
        }

        /* AVX-512 Broadcast (Sprint 281) */
        if (strcmp(s512, "broadcastss_ps") == 0 || strcmp(s512, "broadcastsd_pd") == 0) {
            bool is_pd = (strcmp(s512, "broadcastsd_pd") == 0);
            size_t esz = is_pd ? 8 : 4;
            size_t lanes = 64 / esz;
            ASTRef ptr_ref = arg1_ref ? arg1_ref : arg0_ref;
            int ptr_val = lower_expr(c, arena, ptr_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);
            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int vr = zc_alloc_temp(c);
                ir_emit(c, (Instr){.op = is_pd ? OP_V512_BROADCASTSD : OP_V512_BROADCASTSS,
                                   .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)ptr_val, .temp_src2 = TEMP_NONE,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                int val = zc_alloc_temp(c);
                if (is_pd) {
                    ir_emit_vloadsd(c, (uint32_t)val, (uint32_t)ptr_val);
                    for (size_t i = 0; i < lanes; i++) {
                        int da = zc_simd_lane_addr(c, res_addr, i * 8);
                        ir_emit_vstoresd(c, (uint32_t)da, (uint32_t)val);
                    }
                } else {
                    ir_emit_vloadss(c, (uint32_t)val, (uint32_t)ptr_val);
                    for (size_t i = 0; i < lanes; i++) {
                        int da = zc_simd_lane_addr(c, res_addr, i * 4);
                        ir_emit_vstoress(c, (uint32_t)da, (uint32_t)val);
                    }
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Rounding Control (Sprint 281) */
        if (strstr(s512, "_round_ps") != NULL || strstr(s512, "_round_pd") != NULL) {
            bool is_pd = (strstr(s512, "_round_pd") != NULL);
            size_t esz = is_pd ? 8 : 4;
            size_t lanes = 64 / esz;
            Opcode op;
            uint8_t alu = 0;
            if (strncmp(s512, "add", 3) == 0)      { op = is_pd ? OP_V512_ADDPD_ROUND : OP_V512_ADDPS_ROUND; alu = 0; }
            else if (strncmp(s512, "sub", 3) == 0) { op = is_pd ? OP_V512_SUBPD_ROUND : OP_V512_SUBPS_ROUND; alu = 1; }
            else if (strncmp(s512, "mul", 3) == 0) { op = is_pd ? OP_V512_MULPD_ROUND : OP_V512_MULPS_ROUND; alu = 2; }
            else                                   { op = is_pd ? OP_V512_DIVPD_ROUND : OP_V512_DIVPS_ROUND; alu = 3; }

            int a_addr = lower_expr(c, arena, arg0_ref);
            int b_addr = lower_expr(c, arena, arg1_ref);
            int rc_val = 0;
            if (arg2_ref) {
                ZeroCCASTNode *rn = zero_cc_ast_get(arena, arg2_ref);
                if (rn && rn->tag == NODE_INT) rc_val = (int)rn->int_val;
            }
            int res_addr = zc_simd_alloc_res512(c, NULL);
            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, va, a_addr);
                zc_simd_emit_v512_load(c, vb, b_addr);
                ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .imm = (uint32_t)(rc_val & 3), .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                for (size_t i = 0; i < lanes; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, i * esz);
                    int sb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int da = zc_simd_lane_addr(c, res_addr, i * esz);
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (is_pd) {
                        ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)sa);
                        ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)sb);
                        if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        ir_emit_vstoresd(c, (uint32_t)da, (uint32_t)vr);
                    } else {
                        ir_emit_vloadss(c, (uint32_t)va, (uint32_t)sa);
                        ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)sb);
                        if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        ir_emit_vstoress(c, (uint32_t)da, (uint32_t)vr);
                    }
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Embedded Broadcast Arithmetic (Sprint 281) */
        if (strstr(s512, "_bcast_ps") != NULL || strstr(s512, "_bcast_pd") != NULL) {
            bool is_pd = (strstr(s512, "_bcast_pd") != NULL);
            size_t esz = is_pd ? 8 : 4;
            size_t lanes = 64 / esz;
            Opcode op;
            uint8_t alu = 0;
            if (strncmp(s512, "add", 3) == 0)      { op = is_pd ? OP_V512_ADDPD_BCAST : OP_V512_ADDPS_BCAST; alu = 0; }
            else if (strncmp(s512, "sub", 3) == 0) { op = is_pd ? OP_V512_SUBPD_BCAST : OP_V512_SUBPS_BCAST; alu = 1; }
            else if (strncmp(s512, "mul", 3) == 0) { op = is_pd ? OP_V512_MULPD_BCAST : OP_V512_MULPS_BCAST; alu = 2; }
            else                                   { op = is_pd ? OP_V512_DIVPD_BCAST : OP_V512_DIVPS_BCAST; alu = 3; }

            int a_addr = lower_expr(c, arena, arg0_ref);
            int ptr_val = lower_expr(c, arena, arg1_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);
            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, va, a_addr);
                ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)ptr_val, .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                int vb = zc_alloc_temp(c);
                if (is_pd) ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)ptr_val);
                else       ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)ptr_val);
                for (size_t i = 0; i < lanes; i++) {
                    int sa = zc_simd_lane_addr(c, a_addr, i * esz);
                    int da = zc_simd_lane_addr(c, res_addr, i * esz);
                    int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                    if (is_pd) {
                        ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)sa);
                        if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        ir_emit_vstoresd(c, (uint32_t)da, (uint32_t)vr);
                    } else {
                        ir_emit_vloadss(c, (uint32_t)va, (uint32_t)sa);
                        if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                        ir_emit_vstoress(c, (uint32_t)da, (uint32_t)vr);
                    }
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Masked Load Operations (Sprint 201) */
        if (strncmp(s512, "mask", 4) == 0 && strstr(s512, "load512")) {
            bool is_z = (strncmp(s512, "maskz_", 6) == 0);
            bool is_pd = (strstr(s512, "_pd") != NULL);
            size_t esz = is_pd ? 8 : 4;
            size_t lanes = 64 / esz;
            ASTRef src_ref = is_z ? AST_NULL : arg0_ref;
            ASTRef k_ref   = arg1_ref;
            ASTRef ptr_ref = arg2_ref;
            if (!k_ref || !ptr_ref) return false;

            int k_val = lower_expr(c, arena, k_ref);
            int ptr_val = lower_expr(c, arena, ptr_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                int vr = zc_alloc_temp(c);
                if (!is_z && src_ref) {
                    int src_addr = lower_expr(c, arena, src_ref);
                    zc_simd_emit_v512_load(c, vr, src_addr);
                }
                ir_emit(c, (Instr){.op = OP_V512_MASK_LOAD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)ptr_val, .temp_src2 = TEMP_NONE, .imm = 0, .cond = (uint8_t)((is_z ? 1 : 0) | (is_pd ? 2 : 0)), .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                if (!is_z && src_ref) {
                    int src_addr = lower_expr(c, arena, src_ref);
                    zc_simd_copy512(c, res_addr, src_addr);
                } else {
                    int zt = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zt, 0);
                    for (size_t i = 0; i < 16; i++) {
                        int da = zc_simd_lane_addr(c, res_addr, i * 4);
                        ir_emit_store_32(c, zt, da);
                    }
                }
                for (size_t i = 0; i < lanes; i++) {
                    int t_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
                    int t_bit = zc_alloc_temp(c);
                    ir_emit_and(c, t_bit, k_val, t_mask);
                    uint16_t l_skip = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)t_bit, l_skip);

                    int pa = zc_simd_lane_addr(c, ptr_val, i * esz);
                    int lr = zc_simd_lane_addr(c, res_addr, i * esz);
                    int tmp = zc_alloc_temp(c);
                    if (esz == 4) {
                        ir_emit_vloadss(c, (uint32_t)tmp, (uint32_t)pa);
                        ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)tmp);
                    } else {
                        ir_emit_vloadsd(c, (uint32_t)tmp, (uint32_t)pa);
                        ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)tmp);
                    }
                    ir_emit_label(c, l_skip);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Masked Store Operations (Sprint 201) */
        if (strncmp(s512, "mask_store512", 13) == 0) {
            bool is_pd = (strstr(s512, "_pd") != NULL);
            size_t esz = is_pd ? 8 : 4;
            size_t lanes = 64 / esz;
            if (!arg0_ref || !arg1_ref || !arg2_ref) return false;

            int ptr_val = lower_expr(c, arena, arg0_ref);
            int k_val = lower_expr(c, arena, arg1_ref);
            int vec_addr = lower_expr(c, arena, arg2_ref);

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                int vt = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, vt, vec_addr);
                ir_emit(c, (Instr){.op = OP_V512_MASK_STORE, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ptr_val, .temp_src2 = (uint32_t)vt, .imm = 0, .cond = (uint8_t)(is_pd ? 1 : 0), .flags_out = 0xFF, .flags_in = 0xFF});
            } else {
                for (size_t i = 0; i < lanes; i++) {
                    int t_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
                    int t_bit = zc_alloc_temp(c);
                    ir_emit_and(c, t_bit, k_val, t_mask);
                    uint16_t l_skip = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)t_bit, l_skip);

                    int pa = zc_simd_lane_addr(c, ptr_val, i * esz);
                    int va = zc_simd_lane_addr(c, vec_addr, i * esz);
                    int tmp = zc_alloc_temp(c);
                    if (esz == 4) {
                        ir_emit_vloadss(c, (uint32_t)tmp, (uint32_t)va);
                        ir_emit_vstoress(c, (uint32_t)pa, (uint32_t)tmp);
                    } else {
                        ir_emit_vloadsd(c, (uint32_t)tmp, (uint32_t)va);
                        ir_emit_vstoresd(c, (uint32_t)pa, (uint32_t)tmp);
                    }
                    ir_emit_label(c, l_skip);
                }
            }
            int z = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z, 0);
            c->expr.is_float = 0;
            *out_temp = z;
            return true;
        }

        /* AVX-512 Masked Blend Operations (Sprint 205 - Phase 11) */
        if (strncmp(s512, "mask_blend", 10) == 0) {
            bool is_pd = (strstr(s512, "_pd") != NULL);
            bool is_q  = (strstr(s512, "_epi64") != NULL);
            size_t esz = (is_pd || is_q) ? 8 : 4;
            size_t lanes = 64 / esz;
            if (!arg0_ref || !arg1_ref || !arg2_ref) return false;

            int k_val = lower_expr(c, arena, arg0_ref);
            int a_addr = lower_expr(c, arena, arg1_ref);
            int b_addr = lower_expr(c, arena, arg2_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                int va = zc_alloc_temp(c);
                int vb = zc_alloc_temp(c);
                int vr = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, va, a_addr);
                zc_simd_emit_v512_load(c, vb, b_addr);
                Opcode op = (is_pd || is_q) ? OP_V512_BLENDPD : OP_V512_BLENDPS;
                ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .imm = 1, .flags_out = 0xFF, .flags_in = 0xFF});
                zc_simd_emit_v512_store(c, res_addr, vr);
            } else {
                for (size_t i = 0; i < lanes; i++) {
                    int t_mask = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
                    int t_bit = zc_alloc_temp(c);
                    ir_emit_and(c, t_bit, k_val, t_mask);
                    int pa = zc_simd_lane_addr(c, a_addr, i * esz);
                    int pb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int pr = zc_simd_lane_addr(c, res_addr, i * esz);

                    uint16_t l_else = (uint16_t)c->ir.next_label++;
                    uint16_t l_end = (uint16_t)c->ir.next_label++;
                    ir_emit_je(c, (uint32_t)t_bit, l_else);
                    /* k bit is 1 -> select b */
                    int val_b = zc_alloc_temp(c);
                    if (esz == 8) {
                        ir_emit_deref(c, val_b, pb);
                        ir_emit_store_64(c, val_b, pr);
                    } else {
                        ir_emit_load_32(c, val_b, pb);
                        ir_emit_store_32(c, val_b, pr);
                    }
                    ir_emit_jmp(c, l_end);
                    ir_emit_label(c, l_else);
                    /* k bit is 0 -> select a */
                    int val_a = zc_alloc_temp(c);
                    if (esz == 8) {
                        ir_emit_deref(c, val_a, pa);
                        ir_emit_store_64(c, val_a, pr);
                    } else {
                        ir_emit_load_32(c, val_a, pa);
                        ir_emit_store_32(c, val_a, pr);
                    }
                    ir_emit_label(c, l_end);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        /* AVX-512 Vector Comparisons Producing Masks (Sprint 201/202) */
        if (strncmp(s512, "cmp", 3) == 0 && strstr(s512, "_mask") != NULL) {
            bool is_pd = (strstr(s512, "_pd_") != NULL);
            bool is_epi64 = (strstr(s512, "_epi64_") != NULL);
            bool is_epu64 = (strstr(s512, "_epu64_") != NULL);
            bool is_epi32 = (strstr(s512, "_epi32_") != NULL);
            bool is_epu32 = (strstr(s512, "_epu32_") != NULL);
            bool is_64 = (is_pd || is_epi64 || is_epu64);
            size_t esz = is_64 ? 8 : 4;
            size_t lanes = 64 / esz;

            bool is_lt = (strstr(s512, "cmplt_") != NULL);
            bool is_gt = (strstr(s512, "cmpgt_") != NULL);
            int imm_pred = is_lt ? 1 : (is_gt ? 6 : 0);
            uint8_t cond = is_lt ? CC_LT : (is_gt ? CC_GT : CC_EQ);
            if (is_epu32 || is_epu64) {
                if (is_lt) cond = CC_FLT_LT;
                else if (is_gt) cond = CC_FLT_GT;
            }

            /* FP16 compare (vcmpph): predicate comes from the builtin name
             * (cmp<pred>_ph_mask); the 32-lane result needs a 32-bit kmov. */
            bool is_sh = (strstr(s512, "_sh_") != NULL); /* scalar vcmpsh: xmm width, bit 0 only */
            bool is_ph = (strstr(s512, "_ph_") != NULL) || is_sh;
            if (is_ph) {
                static const struct { const char *name; int imm; } ph_preds[] = {
                    {"cmpeq_", 0}, {"cmplt_", 1}, {"cmple_", 2}, {"cmpunord_", 3},
                    {"cmpneq_", 4}, {"cmpnlt_", 5}, {"cmpnle_", 6}, {"cmpord_", 7},
                    {"cmpge_", 0x0D}, {"cmpgt_", 0x0E},
                };
                int ph_imm = -1;
                /* Numeric form cmp<N>_{ph,sh}_mask: the full imm8 predicate range 0-31
                 * (vcmpph/vcmpsh); the named forms below keep their spelling. */
                if (s512[3] >= '0' && s512[3] <= '9') {
                    const char *np = s512 + 3;
                    int nv = 0;
                    while (*np >= '0' && *np <= '9' && nv < 1000) nv = nv * 10 + (*np++ - '0');
                    if (*np == '_' && nv <= 31) ph_imm = nv;
                }
                for (size_t pi = 0; ph_imm < 0 && pi < sizeof(ph_preds) / sizeof(ph_preds[0]); pi++)
                    if (strncmp(s512, ph_preds[pi].name, strlen(ph_preds[pi].name)) == 0) { ph_imm = ph_preds[pi].imm; break; }
                if (ph_imm < 0 || !zc_simd_has_hw512(c) || !arg0_ref || !arg1_ref) return false;
                imm_pred = ph_imm;
            }

            int cmp_type = 0;
            if (is_sh) cmp_type = 7;
            else if (is_ph) cmp_type = 6;
            else if (is_pd) cmp_type = 1;
            else if (is_epi32) cmp_type = 2;
            else if (is_epu32) cmp_type = 3;
            else if (is_epi64) cmp_type = 4;
            else if (is_epu64) cmp_type = 5;

            if (!arg0_ref || !arg1_ref) return false;
            int a_addr = lower_expr(c, arena, arg0_ref);
            int b_addr = lower_expr(c, arena, arg1_ref);

            int res_mask = zc_alloc_temp(c);

            if (zc_simd_has_hw512(c)) {
                c->tgt.used_avx512 = true;
                c->tgt.used_avx = true;
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                zc_simd_emit_v512_load(c, va, a_addr);
                zc_simd_emit_v512_load(c, vb, b_addr);
                ir_emit(c, (Instr){.op = OP_V512_CMP_MASK, .temp_dest = (uint32_t)res_mask, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .imm = imm_pred, .cond = (uint8_t)cmp_type, .flags_out = 0xFF, .flags_in = 0xFF});
            } else {
                ir_emit_mov_imm(c, res_mask, 0);
                for (size_t i = 0; i < lanes; i++) {
                    int la = zc_simd_lane_addr(c, a_addr, i * esz);
                    int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                    int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    if (cmp_type == 0) {
                        ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la);
                        ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    } else if (cmp_type == 1) {
                        ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la);
                        ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    } else if (esz == 4) {
                        ir_emit_load_32(c, va, la);
                        ir_emit_load_32(c, vb, lb);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    } else {
                        ir_emit_deref(c, va, la);
                        ir_emit_deref(c, vb, lb);
                        ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
                    }
                    int cc = zc_alloc_temp(c);
                    ir_emit_cond_set(c, (uint32_t)cc, cond);
                    if (i > 0) {
                        int t_cnt = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, t_cnt, (int32_t)i);
                        int t_sh = zc_alloc_temp(c);
                        ir_emit_shl(c, t_sh, cc, t_cnt);
                        cc = t_sh;
                    }
                    ir_emit_or(c, res_mask, res_mask, cc);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_mask;
            return true;
        }

        if (strcmp(s512, "load512") == 0) {
            if (!arg1_ref) return false;
            int ptr_temp = lower_expr(c, arena, arg1_ref);
            int res_addr = zc_simd_alloc_res512(c, NULL);
            zc_simd_copy512(c, res_addr, ptr_temp);
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        if (strcmp(s512, "store512") == 0) {
            if (!arg0_ref || !arg1_ref) return false;
            int ptr_temp = lower_expr(c, arena, arg0_ref);
            int vec_addr = lower_expr(c, arena, arg1_ref);
            zc_simd_copy512(c, ptr_temp, vec_addr);
            int z = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z, 0);
            c->expr.is_float = 0;
            *out_temp = z;
            return true;
        }

        if (strncmp(s512, "set1_", 5) == 0) {
            if (!arg1_ref) return false;
            const char *ts = s512 + 5;
            bool is_fp = (strcmp(ts, "ps") == 0 || strcmp(ts, "pd") == 0);
            size_t esz = 4;
            if (strcmp(ts, "pd") == 0 || strcmp(ts, "epi64") == 0 || strcmp(ts, "epi64x") == 0) esz = 8;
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
            int res_addr = zc_simd_alloc_res512(c, NULL);
            size_t lanes = 64 / esz;
            for (size_t i = 0; i < lanes; i++) {
                int la = zc_simd_lane_addr(c, res_addr, i * esz);
                if (is_fp) {
                    if (esz == 4) ir_emit_vstoress(c, (uint32_t)la, (uint32_t)val);
                    else          ir_emit_vstoresd(c, (uint32_t)la, (uint32_t)val);
                } else if (esz == 8) {
                    ir_emit_store_64(c, val, la);
                } else if (esz == 4) {
                    ir_emit_store_32(c, val, la);
                } else if (esz == 2) {
                    ir_emit_store_16(c, val, la);
                } else if (esz == 1) {
                    ir_emit_store_byte(c, val, la);
                }
            }
            c->expr.is_float = 0;
            *out_temp = res_addr;
            return true;
        }

        return false;
    }

    return false;
}
