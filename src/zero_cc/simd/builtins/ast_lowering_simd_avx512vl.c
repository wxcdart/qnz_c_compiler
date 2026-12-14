/* AVX-512VL 128/256-bit masked forms (Sprint 286): masked arithmetic, integer ops, blends, loads, stores and integer compares producing opmasks.
 * Split out of lowering/builtins/builtins.c (2026-12-02); the lowering
 * blocks below are verbatim moves inside this handler wrapper. */
#include "zero_cc/simd/builtins/ast_lowering_simd.h"

bool zc_simd_lower_avx512vl(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                           ZeroCCASTNode *node, const char *suf, int *out_temp) {
    ASTRef refs[5];
    zc_simd_builtin_args(arena, node, refs);
    ASTRef arg0_ref = refs[0], arg1_ref = refs[1], arg2_ref = refs[2], arg3_ref = refs[3];

    /* AVX-512VL 128-bit & 256-bit Vector Length Extensions (Sprint 286) */
    if (strncmp(suf, "128_mask", 8) == 0 || strncmp(suf, "256_mask", 8) == 0) {
        int vl = (strncmp(suf, "256_", 4) == 0) ? 1 : 0;
        const char *sm = suf + 4;
        bool is_mask = (strncmp(sm, "mask_", 5) == 0);
        bool is_maskz = (strncmp(sm, "maskz_", 6) == 0);
        const char *opname = is_mask ? (sm + 5) : (is_maskz ? (sm + 6) : NULL);
        if (opname) {
            Opcode vop = OP_NOP;
            uint8_t alu = 0;
            uint8_t esz = 4;
            if (strcmp(opname, "addps") == 0)      { vop = (vl == 0) ? OP_V128_MASK_ADDPS : OP_V256_MASK_ADDPS; alu = 0; esz = 4; }
            else if (strcmp(opname, "subps") == 0) { vop = (vl == 0) ? OP_V128_MASK_SUBPS : OP_V256_MASK_SUBPS; alu = 1; esz = 4; }
            else if (strcmp(opname, "mulps") == 0) { vop = (vl == 0) ? OP_V128_MASK_MULPS : OP_V256_MASK_MULPS; alu = 2; esz = 4; }
            else if (strcmp(opname, "divps") == 0) { vop = (vl == 0) ? OP_V128_MASK_DIVPS : OP_V256_MASK_DIVPS; alu = 3; esz = 4; }
            else if (strcmp(opname, "addpd") == 0) { vop = (vl == 0) ? OP_V128_MASK_ADDPD : OP_V256_MASK_ADDPD; alu = 0; esz = 8; }
            else if (strcmp(opname, "subpd") == 0) { vop = (vl == 0) ? OP_V128_MASK_SUBPD : OP_V256_MASK_SUBPD; alu = 1; esz = 8; }
            else if (strcmp(opname, "mulpd") == 0) { vop = (vl == 0) ? OP_V128_MASK_MULPD : OP_V256_MASK_MULPD; alu = 2; esz = 8; }
            else if (strcmp(opname, "divpd") == 0) { vop = (vl == 0) ? OP_V128_MASK_DIVPD : OP_V256_MASK_DIVPD; alu = 3; esz = 8; }

            if (vop != OP_NOP) {
                int z = is_maskz ? 1 : 0;
                ASTRef src_ref = is_maskz ? AST_NULL : arg0_ref;
                ASTRef k_ref   = is_maskz ? arg2_ref : arg1_ref;
                ASTRef a_ref   = is_maskz ? arg0_ref : arg2_ref;
                ASTRef b_ref   = is_maskz ? arg1_ref : arg3_ref;
                if (!k_ref || !a_ref || !b_ref) return false;

                int k_val = lower_expr(c, arena, k_ref);
                int a_addr = lower_expr(c, arena, a_ref);
                int b_addr = lower_expr(c, arena, b_ref);
                int res_addr = (vl == 0) ? zc_simd_alloc_res128(c, NULL) : zc_simd_alloc_res256(c, NULL);

                if (zc_simd_has_hw512(c)) {
                    c->tgt.used_avx512 = true;
                    c->tgt.used_avx = true;
                    ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                    int vr = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                    if (!z && src_ref) {
                        int src_addr = lower_expr(c, arena, src_ref);
                        if (vl == 0) zc_simd_emit_vload(c, vr, src_addr);
                        else        zc_simd_emit_v256_load(c, vr, src_addr);
                    }
                    if (vl == 0) {
                        zc_simd_emit_vload(c, va, a_addr);
                        zc_simd_emit_vload(c, vb, b_addr);
                    } else {
                        zc_simd_emit_v256_load(c, va, a_addr);
                        zc_simd_emit_v256_load(c, vb, b_addr);
                    }
                    ir_emit(c, (Instr){.op = vop, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .imm = (int32_t)z, .flags_out = 0xFF, .flags_in = 0xFF});
                    if (vl == 0) zc_simd_emit_vstore(c, res_addr, vr);
                    else        zc_simd_emit_v256_store(c, res_addr, vr);
                } else {
                    size_t lanes = (vl == 0 ? 16 : 32) / esz;
                    if (!z && src_ref) {
                        int src_addr = lower_expr(c, arena, src_ref);
                        if (vl == 0) zc_simd_copy128(c, res_addr, src_addr);
                        else {
                            for (size_t i = 0; i < 8; i++) {
                                int sa = zc_simd_lane_addr(c, src_addr, i * 4);
                                int da = zc_simd_lane_addr(c, res_addr, i * 4);
                                int tmp = zc_alloc_temp(c);
                                ir_emit_load_32(c, tmp, sa);
                                ir_emit_store_32(c, tmp, da);
                            }
                        }
                    } else {
                        int zt = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zt, 0);
                        for (size_t i = 0; i < (vl == 0 ? 4 : 8); i++) {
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
                        if (esz == 8) {
                            ir_emit_vloadsd(c, (uint32_t)va, (uint32_t)la);
                            ir_emit_vloadsd(c, (uint32_t)vb, (uint32_t)lb);
                            if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            ir_emit_vstoresd(c, (uint32_t)lr, (uint32_t)vr);
                        } else {
                            ir_emit_vloadss(c, (uint32_t)va, (uint32_t)la);
                            ir_emit_vloadss(c, (uint32_t)vb, (uint32_t)lb);
                            if (alu == 0) ir_emit_fadd(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else if (alu == 1) ir_emit_fsub(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else if (alu == 2) ir_emit_fmul(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            else ir_emit_fdiv(c, (uint32_t)vr, (uint32_t)va, (uint32_t)vb);
                            ir_emit_vstoress(c, (uint32_t)lr, (uint32_t)vr);
                        }
                        ir_emit_label(c, l_skip);
                    }
                }
                c->expr.is_float = 0;
                *out_temp = res_addr;
                return true;
            }

            /* AVX-512VL masked integer ops (epi32/epi64): arith, logic,
             * min/max (signed/unsigned) and abs, mask + maskz forms. */
            if (vop == OP_NOP) {
                static const struct { const char *n; uint8_t alu; uint8_t esz; } iops[] = {
                    {"paddd",0,4},{"psubd",1,4},{"pmulld",2,4},
                    {"paddq",0,8},{"psubq",1,8},{"pmullq",2,8},
                    {"pandd",4,4},{"pandq",4,8},{"pord",5,4},{"porq",5,8},
                    {"pxord",6,4},{"pxorq",6,8},{"pandnd",7,4},{"pandnq",7,8},
                    {"pminsd",8,4},{"pmaxsd",9,4},{"pminud",10,4},{"pmaxud",11,4},
                    {"pminsq",8,8},{"pmaxsq",9,8},{"pminuq",10,8},{"pmaxuq",11,8},
                    {"pabsd",13,4},{"pabsq",13,8},
                    {"paddb",0,1},{"psubb",1,1},
                    {"paddw",0,2},{"psubw",1,2},{"pmullw",2,2},
                    {"pminsb",8,1},{"pmaxsb",9,1},{"pminub",10,1},{"pmaxub",11,1},
                    {"pminsw",8,2},{"pmaxsw",9,2},{"pminuw",10,2},{"pmaxuw",11,2},
                    {"pabsb",13,1},{"pabsw",13,2},
                };
                uint8_t alu = 0xFF, iesz = 4;
                for (size_t k = 0; k < sizeof(iops) / sizeof(iops[0]); k++) {
                    if (strcmp(opname, iops[k].n) == 0) { alu = iops[k].alu; iesz = iops[k].esz; break; }
                }
                if (alu != 0xFF) {
                    int z = is_maskz ? 1 : 0;
                    bool is_abs = (alu == 13);
                    /* arg order: bin mask_ (src,k,a,b); bin maskz_ (a,b,k);
                     * abs mask_ (src,k,a); abs maskz_ (a,k). */
                    ASTRef src_ref = is_maskz ? AST_NULL : arg0_ref;
                    ASTRef k_ref, a_ref, b_ref = AST_NULL;
                    if (is_abs) { k_ref = arg1_ref; a_ref = is_maskz ? arg0_ref : arg2_ref; }
                    else        { k_ref = is_maskz ? arg2_ref : arg1_ref;
                                  a_ref = is_maskz ? arg0_ref : arg2_ref;
                                  b_ref = is_maskz ? arg1_ref : arg3_ref; }
                    if (!k_ref || !a_ref || (!is_abs && !b_ref)) return false;

                    int k_val = lower_expr(c, arena, k_ref);
                    int a_addr = lower_expr(c, arena, a_ref);
                    int b_addr = b_ref ? lower_expr(c, arena, b_ref) : 0;
                    int res_addr = (vl == 0) ? zc_simd_alloc_res128(c, NULL) : zc_simd_alloc_res256(c, NULL);

                    if (zc_simd_has_hw512(c)) {
                        c->tgt.used_avx512 = true;
                        c->tgt.used_avx = true;
                        /* Opmask move width from lane count: >16 lanes need
                         * kmovd (256-bit epi8 has 32 lanes), else kmovw. */
                        int kw = ((vl == 0 ? 16 : 32) / iesz > 16) ? 1 : 0;
                        ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .imm = kw, .flags_out = 0xFF, .flags_in = 0xFF});
                        int vr = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                        if (!z && src_ref) {
                            int src_addr = lower_expr(c, arena, src_ref);
                            if (vl == 0) zc_simd_emit_vload(c, vr, src_addr);
                            else        zc_simd_emit_v256_load(c, vr, src_addr);
                        }
                        if (vl == 0) {
                            zc_simd_emit_vload(c, va, a_addr);
                            if (!is_abs) zc_simd_emit_vload(c, vb, b_addr);
                        } else {
                            zc_simd_emit_v256_load(c, va, a_addr);
                            if (!is_abs) zc_simd_emit_v256_load(c, vb, b_addr);
                        }
                        ir_emit(c, (Instr){.op = (vl == 0) ? OP_V128_MASK_PINT : OP_V256_MASK_PINT,
                                           .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va,
                                           .temp_src2 = is_abs ? TEMP_NONE : (uint32_t)vb,
                                           .imm = (int32_t)(alu | (iesz == 8 ? 0x10 : 0) | (iesz == 1 ? 0x40 : 0) | (iesz == 2 ? 0x80 : 0)),
                                           .cond = (uint8_t)(z ? 2 : 1), .flags_out = 0xFF, .flags_in = 0xFF});
                        if (vl == 0) zc_simd_emit_vstore(c, res_addr, vr);
                        else        zc_simd_emit_v256_store(c, res_addr, vr);
                    } else {
                        size_t lanes = (vl == 0 ? 16 : 32) / iesz;
                        if (!z && src_ref) {
                            int src_addr = lower_expr(c, arena, src_ref);
                            if (vl == 0) zc_simd_copy128(c, res_addr, src_addr);
                            else {
                                for (size_t i = 0; i < 8; i++) {
                                    int sa = zc_simd_lane_addr(c, src_addr, i * 4);
                                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                                    int tmp = zc_alloc_temp(c);
                                    ir_emit_load_32(c, tmp, sa);
                                    ir_emit_store_32(c, tmp, da);
                                }
                            }
                        } else {
                            int zt = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, zt, 0);
                            for (size_t i = 0; i < (vl == 0 ? 4 : 8); i++) {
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

                            int la = zc_simd_lane_addr(c, a_addr, i * iesz);
                            int lr = zc_simd_lane_addr(c, res_addr, i * iesz);
                            int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
                            if (iesz == 8) {
                                ir_emit_deref(c, va, la);
                            } else if (iesz == 4) {
                                ir_emit_load_32(c, va, la);
                            } else if (iesz == 2) {
                                ir_emit_load_16(c, va, la);
                            } else {
                                ir_emit_load_byte(c, va, la);
                            }
                            /* Lanes narrower than 32 bits: extend so compares,
                             * abs and the min/max emulation see the right sign;
                             * add/sub/mul only depend on the low bits either way. */
                            bool bw_signed = (alu == 8 || alu == 9 || alu == 13);
                            if (iesz < 4) {
                                if (bw_signed) ir_emit_sext(c, va, (int)iesz);
                                else           ir_emit_zext(c, va, (int)iesz);
                            }
                            if (is_abs) {
                                if (iesz == 4) ir_emit_sext(c, va, 4);
                                int zt2 = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, zt2, 0);
                                ir_emit_cmp(c, (uint32_t)va, (uint32_t)zt2);
                                int cc = zc_alloc_temp(c);
                                ir_emit_cond_set(c, (uint32_t)cc, CC_LT);
                                uint16_t l_neg = (uint16_t)c->ir.next_label++;
                                ir_emit_je(c, (uint32_t)cc, l_neg);
                                ir_emit_neg(c, va, va);
                                ir_emit_label(c, l_neg);
                                if (iesz == 8)      ir_emit_store_64(c, va, lr);
                                else if (iesz == 4) ir_emit_store_32(c, va, lr);
                                else if (iesz == 2) ir_emit_store_16(c, va, lr);
                                else                ir_emit_store_byte(c, va, lr);
                                ir_emit_label(c, l_skip);
                                continue;
                            }
                            int lb = zc_simd_lane_addr(c, b_addr, i * iesz);
                            int vb = zc_alloc_temp(c);
                            if (iesz < 4) {
                                if (iesz == 2) ir_emit_load_16(c, vb, lb);
                                else           ir_emit_load_byte(c, vb, lb);
                                if (bw_signed) ir_emit_sext(c, vb, (int)iesz);
                                else           ir_emit_zext(c, vb, (int)iesz);
                            }
                            if (iesz == 8) {
                                ir_emit_deref(c, vb, lb);
                                if (alu == 0) ir_emit_add(c, vr, va, vb);
                                else if (alu == 1) ir_emit_sub(c, vr, va, vb);
                                else if (alu == 2) ir_emit_mul(c, vr, va, vb);
                                else if (alu == 4) ir_emit_and(c, vr, va, vb);
                                else if (alu == 5) ir_emit_or(c, vr, va, vb);
                                else if (alu == 6) ir_emit_xor(c, vr, va, vb);
                                else if (alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                                else zc_simd_emul_minmax64(c, vr, va, vb, alu);
                                ir_emit_store_64(c, vr, lr);
                            } else {
                                if (iesz == 4) ir_emit_load_32(c, vb, lb);
                                if (alu == 0) ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 1) ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 2) ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 4) ir_emit(c, (Instr){.op = OP_AND, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 5) ir_emit(c, (Instr){.op = OP_OR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 6) ir_emit(c, (Instr){.op = OP_XOR, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 4, .flags_out = 0xFF, .flags_in = 0xFF});
                                else if (alu == 7) { ir_emit_not(c, vr, va); ir_emit_and(c, vr, vr, vb); }
                                else zc_simd_emul_minmax32(c, vr, va, vb, alu);
                                if (iesz == 4)      ir_emit_store_32(c, vr, lr);
                                else if (iesz == 2) ir_emit_store_16(c, vr, lr);
                                else                ir_emit_store_byte(c, vr, lr);
                            }
                            ir_emit_label(c, l_skip);
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_addr;
                    return true;
                }

                /* AVX-512VL masked integer blend: _mm{,256}_mask_blend_epi{32,64}
                 * (k, a, b); k1 selects b lanes, unmasked lanes keep a. */
                bool is_blend = is_mask && (strncmp(opname, "blend_epi", 9) == 0);
                if (is_blend) {
                    size_t besz = (strcmp(opname, "blend_epi64") == 0) ? 8 : 4;
                    if (!arg0_ref || !arg1_ref || !arg2_ref) return false;
                    int k_val = lower_expr(c, arena, arg0_ref);
                    int a_addr = lower_expr(c, arena, arg1_ref);
                    int b_addr = lower_expr(c, arena, arg2_ref);
                    int res_addr = (vl == 0) ? zc_simd_alloc_res128(c, NULL) : zc_simd_alloc_res256(c, NULL);
                    if (zc_simd_has_hw512(c)) {
                        c->tgt.used_avx512 = true;
                        c->tgt.used_avx = true;
                        ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                        int vr = zc_alloc_temp(c), va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                        if (vl == 0) { zc_simd_emit_vload(c, va, a_addr); zc_simd_emit_vload(c, vb, b_addr); }
                        else         { zc_simd_emit_v256_load(c, va, a_addr); zc_simd_emit_v256_load(c, vb, b_addr); }
                        ir_emit(c, (Instr){.op = (vl == 0) ? OP_V128_BLEND : OP_V256_BLEND,
                                           .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va,
                                           .temp_src2 = (uint32_t)vb, .imm = (int32_t)besz,
                                           .flags_out = 0xFF, .flags_in = 0xFF});
                        if (vl == 0) zc_simd_emit_vstore(c, res_addr, vr);
                        else        zc_simd_emit_v256_store(c, res_addr, vr);
                    } else {
                        size_t lanes = (vl == 0 ? 16 : 32) / besz;
                        for (size_t i = 0; i < lanes; i++) {
                            int t_mask = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
                            int t_bit = zc_alloc_temp(c);
                            ir_emit_and(c, t_bit, k_val, t_mask);
                            int pa = zc_simd_lane_addr(c, a_addr, i * besz);
                            int pb = zc_simd_lane_addr(c, b_addr, i * besz);
                            int pr = zc_simd_lane_addr(c, res_addr, i * besz);
                            uint16_t l_else = (uint16_t)c->ir.next_label++;
                            uint16_t l_end = (uint16_t)c->ir.next_label++;
                            ir_emit_je(c, (uint32_t)t_bit, l_else);
                            int val_b = zc_alloc_temp(c);
                            if (besz == 8) { ir_emit_deref(c, val_b, pb); ir_emit_store_64(c, val_b, pr); }
                            else           { ir_emit_load_32(c, val_b, pb); ir_emit_store_32(c, val_b, pr); }
                            ir_emit_jmp(c, l_end);
                            ir_emit_label(c, l_else);
                            int val_a = zc_alloc_temp(c);
                            if (besz == 8) { ir_emit_deref(c, val_a, pa); ir_emit_store_64(c, val_a, pr); }
                            else           { ir_emit_load_32(c, val_a, pa); ir_emit_store_32(c, val_a, pr); }
                            ir_emit_label(c, l_end);
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_addr;
                    return true;
                }

                /* AVX-512VL masked loads: mask_ (src, k, p) / maskz_ (k, p);
                 * opname "load128"/"load256" with optional _pd/_epi32/_epi64 tag. */
                if (strncmp(opname, "load", 4) == 0) {
                    bool is_z = is_maskz;
                    bool is_int = (strstr(opname, "epi") != NULL);
                    size_t esz = (strstr(opname, "pd") != NULL || strstr(opname, "epi64") != NULL) ? 8 : 4;
                    size_t lanes = (vl == 0 ? 16 : 32) / esz;
                    ASTRef src_ref = is_z ? AST_NULL : arg0_ref;
                    ASTRef k_ref   = is_z ? arg0_ref : arg1_ref;
                    ASTRef ptr_ref = is_z ? arg1_ref : arg2_ref;
                    if (!k_ref || !ptr_ref) return false;
                    int k_val = lower_expr(c, arena, k_ref);
                    int ptr_val = lower_expr(c, arena, ptr_ref);
                    int res_addr = (vl == 0) ? zc_simd_alloc_res128(c, NULL) : zc_simd_alloc_res256(c, NULL);
                    if (zc_simd_has_hw512(c)) {
                        c->tgt.used_avx512 = true;
                        c->tgt.used_avx = true;
                        ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                        int vr = zc_alloc_temp(c);
                        if (!is_z && src_ref) {
                            int src_addr = lower_expr(c, arena, src_ref);
                            if (vl == 0) zc_simd_emit_vload(c, vr, src_addr);
                            else        zc_simd_emit_v256_load(c, vr, src_addr);
                        }
                        ir_emit(c, (Instr){.op = (vl == 0) ? OP_V128_MASK_LOAD : OP_V256_MASK_LOAD,
                                           .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)ptr_val, .temp_src2 = TEMP_NONE,
                                           .imm = 0,
                                           .cond = (uint8_t)((is_z ? 1 : 0) | (esz == 8 ? 2 : 0) | (is_int ? 4 : 0)),
                                           .flags_out = 0xFF, .flags_in = 0xFF});
                        if (vl == 0) zc_simd_emit_vstore(c, res_addr, vr);
                        else        zc_simd_emit_v256_store(c, res_addr, vr);
                    } else {
                        if (!is_z && src_ref) {
                            int src_addr = lower_expr(c, arena, src_ref);
                            if (vl == 0) zc_simd_copy128(c, res_addr, src_addr);
                            else {
                                for (size_t i = 0; i < 8; i++) {
                                    int sa = zc_simd_lane_addr(c, src_addr, i * 4);
                                    int da = zc_simd_lane_addr(c, res_addr, i * 4);
                                    int tmp = zc_alloc_temp(c);
                                    ir_emit_load_32(c, tmp, sa);
                                    ir_emit_store_32(c, tmp, da);
                                }
                            }
                        } else {
                            int zt = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, zt, 0);
                            for (size_t i = 0; i < (vl == 0 ? 4 : 8); i++) {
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
                                ir_emit_load_32(c, tmp, pa);
                                ir_emit_store_32(c, tmp, lr);
                            } else {
                                ir_emit_deref(c, tmp, pa);
                                ir_emit_store_64(c, tmp, lr);
                            }
                            ir_emit_label(c, l_skip);
                        }
                    }
                    c->expr.is_float = 0;
                    *out_temp = res_addr;
                    return true;
                }

                /* AVX-512VL masked stores: mask_ (p, k, a). */
                if (is_mask && strncmp(opname, "store", 5) == 0) {
                    bool is_int = (strstr(opname, "epi") != NULL);
                    size_t esz = (strstr(opname, "pd") != NULL || strstr(opname, "epi64") != NULL) ? 8 : 4;
                    size_t lanes = (vl == 0 ? 16 : 32) / esz;
                    if (!arg0_ref || !arg1_ref || !arg2_ref) return false;
                    int ptr_val = lower_expr(c, arena, arg0_ref);
                    int k_val = lower_expr(c, arena, arg1_ref);
                    int vec_addr = lower_expr(c, arena, arg2_ref);
                    if (zc_simd_has_hw512(c)) {
                        c->tgt.used_avx512 = true;
                        c->tgt.used_avx = true;
                        ir_emit(c, (Instr){.op = OP_KMOVW_TO_K1, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)k_val, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF});
                        int vt = zc_alloc_temp(c);
                        if (vl == 0) zc_simd_emit_vload(c, vt, vec_addr);
                        else        zc_simd_emit_v256_load(c, vt, vec_addr);
                        ir_emit(c, (Instr){.op = (vl == 0) ? OP_V128_MASK_STORE : OP_V256_MASK_STORE,
                                           .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ptr_val,
                                           .temp_src2 = (uint32_t)vt, .imm = 0,
                                           .cond = (uint8_t)((esz == 8 ? 1 : 0) | (is_int ? 2 : 0)),
                                           .flags_out = 0xFF, .flags_in = 0xFF});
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
                                ir_emit_load_32(c, tmp, va);
                                ir_emit_store_32(c, tmp, pa);
                            } else {
                                ir_emit_deref(c, tmp, va);
                                ir_emit_store_64(c, tmp, pa);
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
            }
        }
    }

    /* AVX-512VL integer compares producing an opmask (epi32/epi64/epu32/epu64,
     * eq/lt/gt, 128 and 256 bit). Masked compare forms are C wrappers that AND
     * the unmasked result with the incoming mask (correct: masked-off lanes
     * compare false). */
    if ((strncmp(suf, "128_cmp", 7) == 0 || strncmp(suf, "256_cmp", 7) == 0) &&
        strstr(suf, "_mask") != NULL) {
        int vl = (strncmp(suf, "256_", 4) == 0) ? 1 : 0;
        const char *sc = suf + 4;
        bool is_epu64 = (strstr(sc, "_epu64_") != NULL);
        bool is_epi64 = (strstr(sc, "_epi64_") != NULL);
        bool is_epu32 = (strstr(sc, "_epu32_") != NULL);
        size_t esz = (is_epi64 || is_epu64) ? 8 : 4;
        int cmp_type = is_epu32 ? 3 : is_epi64 ? 4 : is_epu64 ? 5 : 2;
        bool is_lt = (strncmp(sc, "cmplt_", 6) == 0);
        bool is_gt = (strncmp(sc, "cmpgt_", 6) == 0);
        int imm_pred = is_lt ? 1 : (is_gt ? 6 : 0);
        uint8_t cond = is_lt ? CC_LT : (is_gt ? CC_GT : CC_EQ);
        if (is_epu32 || is_epu64) {
            if (is_lt) cond = CC_FLT_LT;
            else if (is_gt) cond = CC_FLT_GT;
        }
        if (!arg0_ref || !arg1_ref) return false;
        int a_addr = lower_expr(c, arena, arg0_ref);
        int b_addr = lower_expr(c, arena, arg1_ref);
        int res_mask = zc_alloc_temp(c);
        if (zc_simd_has_hw512(c)) {
            c->tgt.used_avx512 = true;
            c->tgt.used_avx = true;
            int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
            if (vl == 0) { zc_simd_emit_vload(c, va, a_addr); zc_simd_emit_vload(c, vb, b_addr); }
            else         { zc_simd_emit_v256_load(c, va, a_addr); zc_simd_emit_v256_load(c, vb, b_addr); }
            ir_emit(c, (Instr){.op = (vl == 0) ? OP_V128_CMP_MASK : OP_V256_CMP_MASK,
                               .temp_dest = (uint32_t)res_mask, .temp_src1 = (uint32_t)va,
                               .temp_src2 = (uint32_t)vb, .imm = imm_pred, .cond = (uint8_t)cmp_type,
                               .flags_out = 0xFF, .flags_in = 0xFF});
        } else {
            size_t lanes = (vl == 0 ? 16 : 32) / esz;
            ir_emit_mov_imm(c, res_mask, 0);
            for (size_t i = 0; i < lanes; i++) {
                int la = zc_simd_lane_addr(c, a_addr, i * esz);
                int lb = zc_simd_lane_addr(c, b_addr, i * esz);
                int va = zc_alloc_temp(c), vb = zc_alloc_temp(c);
                if (esz == 4) {
                    ir_emit_load_32(c, va, la); ir_emit_load_32(c, vb, lb);
                    if (!is_epu32) { ir_emit_sext(c, va, 4); ir_emit_sext(c, vb, 4); }
                } else {
                    ir_emit_deref(c, va, la); ir_emit_deref(c, vb, lb);
                }
                ir_emit_cmp(c, (uint32_t)va, (uint32_t)vb);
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

    if ((strncmp(suf, "128_", 4) == 0 || strncmp(suf, "256_", 4) == 0) &&
        (strstr(suf, "_bcast_ps") != NULL || strstr(suf, "_bcast_pd") != NULL)) {
        int vl = (strncmp(suf, "256_", 4) == 0) ? 1 : 0;
        bool is_pd = (strstr(suf, "_bcast_pd") != NULL);
        size_t esz = is_pd ? 8 : 4;
        size_t lanes = (vl == 0 ? 16 : 32) / esz;
        const char *sb = suf + 4;
        Opcode op = OP_NOP;
        uint8_t alu = 0;
        if (strncmp(sb, "add", 3) == 0) {
            op = (vl == 0) ? (is_pd ? OP_V128_ADDPD_BCAST : OP_V128_ADDPS_BCAST) : (is_pd ? OP_V256_ADDPD_BCAST : OP_V256_ADDPS_BCAST);
            alu = 0;
        } else if (strncmp(sb, "sub", 3) == 0) {
            op = (vl == 0) ? (is_pd ? OP_V128_SUBPD_BCAST : OP_V128_SUBPS_BCAST) : (is_pd ? OP_V256_SUBPD_BCAST : OP_V256_SUBPS_BCAST);
            alu = 1;
        } else if (strncmp(sb, "mul", 3) == 0) {
            op = (vl == 0) ? (is_pd ? OP_V128_MULPD_BCAST : OP_V128_MULPS_BCAST) : (is_pd ? OP_V256_MULPD_BCAST : OP_V256_MULPS_BCAST);
            alu = 2;
        } else {
            op = (vl == 0) ? (is_pd ? OP_V128_DIVPD_BCAST : OP_V128_DIVPS_BCAST) : (is_pd ? OP_V256_DIVPD_BCAST : OP_V256_DIVPS_BCAST);
            alu = 3;
        }

        int a_addr = lower_expr(c, arena, arg0_ref);
        int ptr_val = lower_expr(c, arena, arg1_ref);
        int res_addr = (vl == 0) ? zc_simd_alloc_res128(c, NULL) : zc_simd_alloc_res256(c, NULL);
        if (zc_simd_has_hw512(c)) {
            c->tgt.used_avx512 = true;
            c->tgt.used_avx = true;
            int va = zc_alloc_temp(c), vr = zc_alloc_temp(c);
            if (vl == 0) zc_simd_emit_vload(c, va, a_addr);
            else        zc_simd_emit_v256_load(c, va, a_addr);
            ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)ptr_val, .flags_out = 0xFF, .flags_in = 0xFF});
            if (vl == 0) zc_simd_emit_vstore(c, res_addr, vr);
            else        zc_simd_emit_v256_store(c, res_addr, vr);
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

    return false;
}
