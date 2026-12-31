/* vec_ops.c: scalar-to-vector opcode tables, splat helpers, base-identity and clone-temp helpers for the auto-vectorizer, split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"

int get_rvv_op(int scalar_op) {
    switch (scalar_op) {
        case OP_ADD:  case OP_FADD: return OP_RVV_VADD;
        case OP_SUB:  case OP_FSUB: return OP_RVV_VSUB;
        case OP_MUL:  case OP_FMUL: return OP_RVV_VMUL;
        case OP_DIV:  case OP_FDIV: return OP_RVV_VDIV;
        case OP_MOD:  return OP_RVV_VREM;
        case OP_AND:  return OP_RVV_VAND;
        case OP_OR:   return OP_RVV_VOR;
        case OP_XOR:  return OP_RVV_VXOR;
        default:      return scalar_op;
    }
}

int get_sve_op(int scalar_op) {
    switch (scalar_op) {
        case OP_ADD:  case OP_FADD: return OP_SVE_ADD;
        case OP_SUB:  case OP_FSUB: return OP_SVE_SUB;
        case OP_MUL:  case OP_FMUL: return OP_SVE_MUL;
        case OP_DIV:  case OP_FDIV: return OP_SVE_DIV;
        case OP_AND:  return OP_SVE_AND;
        case OP_OR:   return OP_SVE_ORR;
        case OP_XOR:  return OP_SVE_EOR;
        default:      return scalar_op;
    }
}

/**
 * Get vector operation for scalar operation
 */
int get_vec_op(int scalar_op, bool is_double, bool is_int32, bool is_int16, bool is_int8, bool is_256, bool is_512) {
    if (is_512) {
        if (is_double) {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V512_ADDPD;
                case OP_SUB:
                case OP_FSUB: return OP_V512_SUBPD;
                case OP_MUL:
                case OP_FMUL: return OP_V512_MULPD;
                case OP_DIV:
                case OP_FDIV: return OP_V512_DIVPD;
                case OP_AND:  return OP_V512_ANDPS;
                case OP_OR:   return OP_V512_VORPS;
                case OP_XOR:  return OP_V512_VXORPS;
                default:      return scalar_op;
            }
        } else if (is_int32) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V512_PADDD;
                case OP_SUB:  return OP_V512_PSUBD;
                case OP_MUL:  return OP_V512_PMULLD;
                case OP_AND:  return OP_V512_PANDD;
                case OP_OR:   return OP_V512_PORD;
                case OP_XOR:  return OP_V512_PXORD;
                default:      return scalar_op;
            }
        } else {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V512_ADDPS;
                case OP_SUB:
                case OP_FSUB: return OP_V512_SUBPS;
                case OP_MUL:
                case OP_FMUL: return OP_V512_MULPS;
                case OP_DIV:
                case OP_FDIV: return OP_V512_DIVPS;
                case OP_AND:  return OP_V512_ANDPS;
                case OP_OR:   return OP_V512_VORPS;
                case OP_XOR:  return OP_V512_VXORPS;
                default:      return scalar_op;
            }
        }
    }
    if (is_256) {
        if (is_double) {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V256_ADDPD;
                case OP_SUB:
                case OP_FSUB: return OP_V256_SUBPD;
                case OP_MUL:
                case OP_FMUL: return OP_V256_MULPD;
                case OP_DIV:
                case OP_FDIV: return OP_V256_DIVPD;
                case OP_AND:  return OP_V256_ANDPS;
                case OP_OR:   return OP_VORPS;
                case OP_XOR:  return OP_VXORPS;
                default:      return scalar_op;
            }
        } else if (is_int32) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDD;
                case OP_SUB:  return OP_V256_PSUBD;
                case OP_MUL:  return OP_V256_PMULLD;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else if (is_int16) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDW;
                case OP_SUB:  return OP_V256_PSUBW;
                case OP_MUL:  return OP_V256_PMULLW;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else if (is_int8) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDB;
                case OP_SUB:  return OP_V256_PSUBB;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V256_ADDPS;
                case OP_SUB:
                case OP_FSUB: return OP_V256_SUBPS;
                case OP_MUL:
                case OP_FMUL: return OP_V256_MULPS;
                case OP_DIV:
                case OP_FDIV: return OP_V256_DIVPS;
                case OP_AND:  return OP_V256_ANDPS;
                case OP_OR:   return OP_VORPS;
                case OP_XOR:  return OP_VXORPS;
                default:      return scalar_op;
            }
        }
    }
    if (is_double) {
        switch (scalar_op) {
            case OP_ADD:
            case OP_FADD: return OP_VADDPD;
            case OP_SUB:
            case OP_FSUB: return OP_VSUBPD;
            case OP_MUL:
            case OP_FMUL: return OP_VMULPD;
            case OP_DIV:
            case OP_FDIV: return OP_VDIVPD;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int8) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDB;
            case OP_SUB:  return OP_VPSUBB;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int16) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDW;
            case OP_SUB:  return OP_VPSUBW;
            case OP_MUL:  return OP_VPMULLW;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int32) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDD;
            case OP_SUB:  return OP_VPSUBD;
            case OP_MUL:  return OP_VPMULLD;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else {
        switch (scalar_op) {
            case OP_ADD:
            case OP_FADD: return OP_VADDPS;
            case OP_SUB:
            case OP_FSUB: return OP_VSUBPS;
            case OP_MUL:
            case OP_FMUL: return OP_VMULPS;
            case OP_DIV:
            case OP_FDIV: return OP_VDIVPS;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    }
}


/* Sprint 1418: the scalable runtime-bound branch never ran reduction
 * detection, so `for (i = 0; i < n; i++) s += a[i]` stayed scalar
 * under -mrvv while the fixed-trip twin vectorized. */
void vec_detect_scalable_reduction(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                                   int start, int end, const uint8_t *skip_mask,
                                   int loop_var, int32_t counter_slot,
                                   bool *has_fp, bool *has_double) {
    int rl = -1, rld = -1, rst = -1, rar = -1;
    int32_t rslot = 0x7fffffff;
    int rtemp = -1, rop = 0;
    bool rfp = false, rdbl = false;
    if (!detect_loop_reduction(c, start, end, skip_mask, loop_var, counter_slot,
                               &rl, &rld, &rst, &rar, &rslot, &rtemp, &rop,
                               &rfp, &rdbl, 2))
        return;
    vinfo->is_reduction = true;
    vinfo->reduction_op = rop;
    vinfo->reduction_slot = rslot;
    vinfo->reduction_temp = rtemp;
    vinfo->red_load_idx = rld;
    vinfo->red_store_idx = rst;
    vinfo->red_arith_idx = rar;
    vinfo->is_reduction_fp = rfp;
    *has_double = rdbl;
    *has_fp = rfp;
}

/* Integer negate -> 0 - x with the zero vector. Sprint 1418: the
 * scalable (RVV) form was excluded, so a negated diamond arm or
 * compare operand kept no vector mapping and the select read the
 * zero vector (test/rvv_qemu/rvv_autovec_neg_diamond.c). */
bool vec_rewrite_neg(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                     Instr *instr, int i, int v_zero, int esz,
                     bool is_256, bool is_512, int *scalar_to_vec_map,
                     LoopCondDiamond *diamonds, int diamond_count) {
    if (instr->op != OP_NEG || instr->width != 4 || v_zero < 0 ||
        !zc_temp_is_user(instr->temp_dest) || instr->temp_dest >= 65536 ||
        !zc_temp_is_user(instr->temp_src1) || instr->temp_src1 >= 65536 ||
        scalar_to_vec_map[instr->temp_src1] < 0 || vinfo->is_double)
        return false;
    int vec_src = scalar_to_vec_map[instr->temp_src1];
    int vec_op = vinfo->is_scalable
        ? (vinfo->is_rvv ? get_rvv_op(OP_SUB) : get_sve_op(OP_SUB))
        : get_vec_op(OP_SUB, vinfo->is_double, vinfo->is_int32, vinfo->is_int16,
                     vinfo->is_int8, is_256, is_512);
    int vec_dest = zc_alloc_temp(c);
    scalar_to_vec_map[instr->temp_dest] = vec_dest;
    for (int d = 0; d < diamond_count; d++) {
        if (i >= diamonds[d].then_start && i <= diamonds[d].then_end &&
            instr->temp_dest == (uint32_t)diamonds[d].then_val)
            diamonds[d].vec_then = vec_dest;
        if (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start &&
            i <= diamonds[d].else_end &&
            instr->temp_dest == (uint32_t)diamonds[d].else_val)
            diamonds[d].vec_else = vec_dest;
    }
    instr->op = (uint16_t)vec_op;
    instr->temp_dest = (uint32_t)vec_dest;
    instr->temp_src1 = (uint32_t)v_zero;
    instr->temp_src2 = (uint32_t)vec_src;
    instr->imm = vinfo->is_scalable ? (int16_t)esz : 0;
    instr->imm64 = 0;
    instr->label_idx = 0;
    instr->cond = 0;
    instr->width = 0;
    instr->flags_out = 0xFF;
    instr->flags_in = 0xFF;
    return true;
}

/* Sprint 1418/1429: in-body FP runtime-splat slot load proof (see
 * vec_runtime_splat_leaf): VLOADSS/SD through a LEA of a private
 * slot, or FLOAD with the slot in imm; slot unwritten in the body
 * and its address never escapes (every LEA of it feeds only FP
 * loads, within the address temp's live range). Fixed-width mode 2
 * also admits a float slot feeding double lanes (exact widening,
 * materialized via a converted spill slot); a double slot feeding
 * float lanes would narrow the scalar and refuses. */
bool vec_fp_splat_slot_leaf(ZeroCCCompiler *c, int start, int end,
                            const uint8_t *skip_mask, int def_idx, int elem_size,
                            int fp_mode, int *def_out, int32_t *slot_out,
                            int *scalar_esz_out) {
    const Instr *d = ir_get(c, def_idx);
    int32_t slot = 0;
    int scalar_esz = (d->op == OP_VLOADSS) ? 4 : 8;
    if ((d->op == OP_VLOADSS && (elem_size == 4 || (elem_size == 8 && fp_mode == 2))) ||
        (d->op == OP_VLOADSD && elem_size == 8)) {
        int da = (d->temp_src1 == TEMP_NONE) ? -1
                 : find_def_backward_any(c, def_idx, d->temp_src1);
        const Instr *lea = (da >= 0) ? ir_get(c, da) : NULL;
        if (!lea || lea->op != OP_LEA || lea->imm >= 0) return false;
        slot = lea->imm;
    } else if (d->op == OP_FLOAD && elem_size == 8 && d->temp_src1 == TEMP_NONE && d->imm < 0) {
        slot = d->imm;
    } else {
        return false;
    }
    for (int k = start; k <= end; k++) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *ins = ir_get(c, k);
        if (!ins) continue;
        if ((ins->op == OP_MOV_MEM || ins->op == OP_FSTORE) && ins->imm == slot) return false;
        if ((ins->op == OP_VSTORESS || ins->op == OP_VSTORESD) &&
            ins->temp_src1 != TEMP_NONE) {
            int da = find_def_backward_any(c, k, ins->temp_src1);
            const Instr *lea = (da >= 0) ? ir_get(c, da) : NULL;
            if (lea && lea->op == OP_LEA && lea->imm == slot) return false;
        }
        if ((ins->op == OP_STORE_32 || ins->op == OP_STORE_64) &&
            ins->temp_src2 != TEMP_NONE) {
            int da = find_def_backward_any(c, k, ins->temp_src2);
            const Instr *lea = (da >= 0) ? ir_get(c, da) : NULL;
            if (lea && lea->op == OP_LEA && lea->imm == slot) return false;
        }
    }
    int count = (int)ir_get_count(c);
    for (int k = 0; k < count; k++) {
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op != OP_LEA || ins->imm != slot) continue;
        for (int u = k + 1; u < count; u++) {
            const Instr *use = ir_get(c, u);
            if (!use || use->op == OP_NOP || use->op == OP_DEAD) continue;
            if (use->temp_src1 == ins->temp_dest &&
                use->op != OP_VLOADSS && use->op != OP_VLOADSD &&
                use->op != OP_LOAD_32 &&
                /* Sprint 1429: storing the scalar to its own slot
                 * outside the body (float local init) is not an
                 * escape; in-body slot writes refused above. */
                !((use->op == OP_VSTORESS || use->op == OP_VSTORESD) &&
                  (u < start || u > end))) return false;
            /* sNaN fixup stores quieted bits back to the slot
             * outside the body; in-body writes refused above. */
            if (use->temp_src2 == ins->temp_dest &&
                !((use->op == OP_STORE_32 || use->op == OP_STORE_64) &&
                  (u < start || u > end))) return false;
            if (instr_writes_temp(use, ins->temp_dest)) break;
        }
    }
    if (def_out) *def_out = def_idx;
    if (slot_out) *slot_out = slot;
    if (scalar_esz_out) *scalar_esz_out = scalar_esz;
    return true;
}

/* Sprint 1418: true when the FP load at index i addresses `slot`
 * (the transform's runtime-reload test; the carrier temp alone is
 * recycled for array loads). */
bool vec_fp_load_is_slot(ZeroCCCompiler *c, int i, const Instr *instr, int32_t slot) {
    if (instr->op == OP_FLOAD) return instr->imm == slot;
    if (instr->temp_src1 == TEMP_NONE) return false;
    int da = find_def_backward_any(c, i, instr->temp_src1);
    const Instr *lea = (da >= 0) ? ir_get(c, da) : NULL;
    return lea && lea->op == OP_LEA && lea->imm == slot;
}

/* Find the splat operands that feed a vectorizable arithmetic op, a
 * store value (Sprint 616 store-constant loops), or a diamond compare
 * operand, and must be splatted into a vector: in-body/pre-loop
 * constant definitions (MOV_IMM / FMOV_IMM) and Sprint 1410 invariant
 * runtime scalars. Returns the count, or -1 when an operand cannot be
 * splatted for this loop's element type (the loop is then left
 * scalar). */
int collect_splat_defs(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                              int start, int end, VecSplatDef *defs) {
    int n = 0;
    /* Sprint 1418/1429: FP runtime scalars on scalable RVV and on
     * fixed-width targets; mixed-width and reduction splats are
     * fixed-width only (scalable forms keep refusing). */
    bool fixed_new = !vinfo->is_scalable;
    bool fp_runtime_ok = (fixed_new || vinfo->is_rvv) &&
                         !vinfo->is_int32 && !vinfo->is_int16 && !vinfo->is_int8 &&
                         (vinfo->elem_size == 4 || vinfo->elem_size == 8) &&
                         (!vinfo->has_mixed_width || fixed_new) &&
                         (!vinfo->is_reduction || fixed_new);
    bool runtime_ok = ((vinfo->is_int32 || vinfo->is_int16 || vinfo->is_int8) ||
                       fp_runtime_ok) &&
                      (!vinfo->has_mixed_width || fixed_new) &&
                      (!vinfo->is_reduction || fixed_new);
    VecChainCtx vc = { .allow_const_splat = true, .allow_divmod = true,
                       .allow_runtime_splat = runtime_ok,
                       .allow_fp_runtime_splat = fp_runtime_ok ? (fixed_new ? 2 : 1) : 0,
                       .body_end = end, .elem_size = vinfo->elem_size };
    int result = 0;
    int span = end - start + 1;
    if (span <= 0) return 0;
    uint8_t *sk = (uint8_t *)calloc((size_t)span, 1);
    if (!sk) return -1;
    mark_snan_fixup_ranges(c, start, end, sk);
    for (int i = start; i <= end && result == 0; i++) {
        if (sk[i - start]) continue;
        Instr *ar = ir_get(c, i);
        if (!ar || ar->op == OP_NOP || ar->op == OP_DEAD) continue;
        bool is_store = (ar->op == OP_STORE_BYTE || ar->op == OP_STORE_16 ||
                         ar->op == OP_STORE_32 || ar->op == OP_FSTORE ||
                         ar->op == OP_VSTORESS || ar->op == OP_VSTORESD);
        if (!is_vec_arith(ar) && !is_store && ar->op != OP_CMP) continue;
        int nsrc = is_store ? 1 : 2;
        uint32_t srcs[2];
        if (is_store) {
            bool int_st = (ar->op == OP_STORE_BYTE || ar->op == OP_STORE_16 ||
                           ar->op == OP_STORE_32);
            srcs[0] = int_st ? ar->temp_src1 : ar->temp_src2;
            srcs[1] = TEMP_NONE;
        } else {
            srcs[0] = ar->temp_src1;
            srcs[1] = ar->temp_src2;
        }
        VecSplatDef cand[2] = {{-1, TEMP_NONE, 0, false, false, 0}, {-1, TEMP_NONE, 0, false, false, 0}};
        bool is_splat[2] = {false, false};
        for (int q = 0; q < nsrc; q++) {
            /* Trace the operand through copies/extends to its constant
             * definition, if any (the transform forwards the splat map
             * through the same copies). */
            uint32_t t = srcs[q];
            int pos = i;
            for (int depth = 0; depth < 8 && t != TEMP_NONE; depth++) {
                int def = -1;
                /* Sprint 646: the constant definition may sit before
                 * the loop (LICM-hoisted); search the preheader too,
                 * bounded like resolve_const_at. */
                int limit = start > 512 ? start - 512 : 0;
                for (int k = pos - 1; k >= limit; k--) {
                    if (k >= start && sk[k - start]) continue;
                    const Instr *d = ir_get(c, k);
                    if (!d || d->op == OP_NOP || d->op == OP_DEAD) continue;
                    if (instr_writes_temp(d, t)) { def = k; break; }
                }
                if (def < 0) break;
                const Instr *d = ir_get(c, def);
                if (d->op == OP_MOV_IMM || d->op == OP_FMOV_IMM) {
                    is_splat[q] = true;
                    cand[q].def_idx = def;
                    cand[q].scalar_temp = t;
                    break;
                }
                if (d->op == OP_MOV_REG || d->op == OP_FMOV ||
                    d->op == OP_CVTSS2SD || d->op == OP_CVTSD2SS ||
                    d->op == OP_SEXT8 || d->op == OP_SEXT16 || d->op == OP_SEXT32 ||
                    d->op == OP_ZEXT8 || d->op == OP_ZEXT16 || d->op == OP_ZEXT32) {
                    if (d->temp_src1 == TEMP_NONE) break;
                    t = d->temp_src1;
                    pos = def;
                    continue;
                }
                break;
            }
            if (is_splat[q] || !runtime_ok) continue;
            /* Sprint 1410: trace through copies/extends to an invariant
             * runtime scalar leaf. */
            t = srcs[q];
            pos = i;
            for (int depth = 0; depth < 8 && t != TEMP_NONE; depth++) {
                int rdef = -1;
                int32_t rslot = 0;
                int resz = 0;
                if (vec_runtime_splat_leaf(c, start, end, pos, sk, t,
                                           vinfo->elem_size, vc.allow_fp_runtime_splat,
                                           &rdef, &rslot, &resz)) {
                    is_splat[q] = true;
                    cand[q].def_idx = rdef;
                    cand[q].scalar_temp = t;
                    cand[q].slot = rslot;
                    cand[q].is_runtime = true;
                    cand[q].scalar_esz = resz;
                    cand[q].is_fp =
                        zc_tag_class(zc_temp_tag(c, t)) == ZC_TAGCLS_FLOAT;
                    break;
                }
                int def = find_def_backward_in_loop(c, start, pos, sk, t);
                if (def < 0) break;
                const Instr *d = ir_get(c, def);
                if (!d || (d->op != OP_MOV_REG && d->op != OP_FMOV &&
                           d->op != OP_CVTSS2SD && d->op != OP_CVTSD2SS &&
                           d->op != OP_SEXT8 && d->op != OP_SEXT16 && d->op != OP_SEXT32 &&
                           d->op != OP_ZEXT8 && d->op != OP_ZEXT16 && d->op != OP_ZEXT32) ||
                    d->temp_src1 == TEMP_NONE || d->temp_src1 == t) break;
                t = d->temp_src1;
                pos = def;
            }
        }
        if (!is_splat[0] && !is_splat[1]) continue;
        /* Only consumers whose operands are all vector-chain values count
         * (this excludes address math on the induction variable and the
         * loop test compare, whose counter operand is not a chain).
         * Sprint 671: an arithmetic/compare consumer must also be
         * load-fed. A constant-by-constant operation is invariant
         * scalar math -- the row term `3 * 256` of a constant-cloned
         * `a[i][j]` reduction -- and splatting both operands let the
         * transform vectorize it, so the scalar row offset feeding
         * the address was never written. A store consumer may still
         * be a pure constant fill (Sprint 616) or runtime fill. */
        vc.saw_load = false;
        vc.saw_runtime_splat = false;
        bool chains = value_is_vec_chain(c, start, i, sk, srcs[0], 0, &vc);
        if (chains && nsrc == 2)
            chains = value_is_vec_chain(c, start, i, sk, srcs[1], 0, &vc);
        if (!chains) continue;
        if (!is_store && !vc.saw_load) continue;
        for (int q = 0; q < 2; q++) {
            if (!is_splat[q]) continue;
            /* Sprint 1429: an FP scalar splatted into integer lanes
             * (or the reverse) would broadcast raw bits of the wrong
             * model; conversion shapes reach here only through a
             * converted temp, whose tag matches the consumer. */
            if (cand[q].is_runtime && ar->op != OP_CMP) {
                bool fp_consumer = (ar->op == OP_FADD || ar->op == OP_FSUB ||
                                    ar->op == OP_FMUL || ar->op == OP_FDIV ||
                                    ar->op == OP_FSTORE || ar->op == OP_VSTORESS ||
                                    ar->op == OP_VSTORESD);
                if (fp_consumer != cand[q].is_fp) { result = -1; break; }
            }
            if (!cand[q].is_runtime) {
                const Instr *d = ir_get(c, cand[q].def_idx);
                if (d->op == OP_FMOV_IMM) {
                    size_t off = (size_t)d->imm64;
                    if (vinfo->is_int32 || vinfo->is_int16 || vinfo->is_int8 || off + 8 > c->out.rodata_section.length) { result = -1; break; }
                    double v; memcpy(&v, c->out.rodata_section.data + off, sizeof v);
                    if (!vinfo->is_double && (double)(float)v != v) { result = -1; break; }
                } else {
                    /* Sprint 616: narrow integer splats repeat the low
                     * 1/2 bytes, exact for the truncating store and for
                     * lane arithmetic modulo 2^8 / 2^16. */
                    int64_t v = d->imm64 ? d->imm64 : d->imm;
                    if ((!vinfo->is_int32 && !vinfo->is_int16 && !vinfo->is_int8) ||
                        v < INT32_MIN || v > (int64_t)UINT32_MAX) { result = -1; break; } /* Sprint 657: lane bits exact up to UINT32_MAX */
                }
            }
            bool dup = false;
            for (int z = 0; z < n; z++) {
                if (defs[z].is_runtime != cand[q].is_runtime) continue;
                if (cand[q].is_runtime
                        ? (defs[z].scalar_temp == cand[q].scalar_temp && defs[z].slot == cand[q].slot)
                        : defs[z].def_idx == cand[q].def_idx) dup = true;
            }
            if (dup) continue;
            if (n >= VEC_MAX_SPLATS) { result = -1; break; }
            defs[n++] = cand[q];
        }
    }
    free(sk);
    return result < 0 ? -1 : n;
}

/* Append a splat constant of `bytes` (16, 32 or 64) to rodata; returns its offset. */
size_t splat_rodata(ZeroCCCompiler *c, const VectorizationInfo *vinfo, const Instr *d, int bytes) {
    uint8_t b[64];
    uint8_t e[8];
    int esz;
    if (d->op == OP_FMOV_IMM) {
        double v; memcpy(&v, c->out.rodata_section.data + (size_t)d->imm64, sizeof v);
        if (vinfo->is_double) { memcpy(e, &v, 8); esz = 8; }
        else { float f = (float)v; memcpy(e, &f, 4); esz = 4; }
    } else {
        int32_t v = (int32_t)(d->imm64 ? d->imm64 : d->imm);
        esz = vinfo->is_int8 ? 1 : vinfo->is_int16 ? 2 : 4;
        memcpy(e, &v, (size_t)esz);
    }
    for (int k = 0; k + esz <= bytes; k += esz) memcpy(b + k, e, (size_t)esz);
    size_t pad = (16 - (c->out.rodata_section.length % 16)) % 16;
    if (pad) { uint8_t z[16] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z, pad); }
    size_t off = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, b, (size_t)bytes);
    return off;
}

/* Sprint 657: Granlund-Montgomery unsigned magic division parameters
 * for a non-power-of-two divisor ad > 1: q = mulhu(n, magic) >> shift,
 * or with add set, q = (((n - mulhu(n, magic)) >> 1) + mulhu) >>
 * (shift - 1). Verified against scalar division over boundary and
 * random dividends/divisors. */
static void vec_magic_params(uint32_t ad, uint32_t *magic, int *shift, int *add) {
    int l = 32 - __builtin_clz(ad - 1); /* ceil(log2(ad)) */
    unsigned __int128 num = (unsigned __int128)1 << (32 + l);
    uint64_t m = (uint64_t)((num + ad - 1) / ad);
    *add = 0;
    if (m > 0xFFFFFFFFull) { m -= 0x100000000ull; *add = 1; }
    *magic = (uint32_t)m;
    *shift = l;
}

/* Sprint 657: materialize synthetic div/mod splats before the loop
 * (mask / magic / divisor), keyed by divisor scalar temp + width. */
void vec_collect_divmod_splats(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                               int *start_idx, int *end_idx, VecSplatDef *splat_def, int splat_n,
                               bool is_256, bool is_512,
                               int *mask_temp, uint32_t *mask_val, int *mask_vec, int *mask_n,
                               int *magic_temp, int *magic_width, uint32_t *magic_val,
                               int *magic_vec, int *magic_n,
                               int *divs_temp, int *divs_width, uint32_t *divs_val,
                               int *divs_vec, int *divs_n, bool *need_zero_vec) {
    if (vinfo->is_scalable) return;
    for (int i = (*start_idx); i <= (*end_idx); i++) {
        const Instr *dptr = ir_get(c, i);
        if (!dptr || (dptr->op != OP_DIV && dptr->op != OP_MOD)) continue;
        Instr dcopy = *dptr; /* inserts below may realloc the IR array */
        const Instr *d = &dcopy;
        int64_t cv = 0;
        if (!resolve_const(c, i, d->temp_src2, &cv)) continue;
        uint32_t d32 = (uint32_t)cv;
        if (d->op == OP_MOD && d32 == 1) *need_zero_vec = true;
        /* want[k]: 0 = mask, 1 = magic, 2 = divisor; value = splat bits */
        int want_kind[2];
        uint32_t want_val[2];
        int want_n = 0;
        if (d->op == OP_MOD && d->width == 12 && d32 >= 2 && (d32 & (d32 - 1)) == 0) {
            want_kind[want_n] = 0; want_val[want_n++] = d32 - 1;
        } else if (d32 > 1 && (d->width == 4 || d->width == 12)) {
            bool uns = (d->width == 12);
            uint32_t ad = uns ? d32 : (d32 & 0x80000000u) ? (uint32_t)(0u - d32) : d32;
            if (!uns) *need_zero_vec = true;
            if (ad > 1 && (ad & (ad - 1)) != 0) {
                uint32_t magic; int shift, add;
                vec_magic_params(ad, &magic, &shift, &add);
                want_kind[want_n] = 1; want_val[want_n++] = magic;
            }
            if (d->op == OP_MOD) {
                want_kind[want_n] = 2; want_val[want_n++] = d32;
            }
        }
        int inserted = 0;
        for (int w = 0; w < want_n; w++) {
            int *temps = want_kind[w] == 0 ? mask_temp : want_kind[w] == 1 ? magic_temp : divs_temp;
            int *widths = want_kind[w] == 0 ? NULL : want_kind[w] == 1 ? magic_width : divs_width;
            uint32_t *vals = want_kind[w] == 0 ? mask_val : want_kind[w] == 1 ? magic_val : divs_val;
            int *vecs = want_kind[w] == 0 ? mask_vec : want_kind[w] == 1 ? magic_vec : divs_vec;
            int *np = want_kind[w] == 0 ? mask_n : want_kind[w] == 1 ? magic_n : divs_n;
            bool dup = false;
            for (int z = 0; z < *np; z++)
                if (temps[z] == (int)d->temp_src2 && vals[z] == d32 &&
                    (!widths || widths[z] == d->width)) dup = true;
            if (dup || *np >= VEC_MAX_SPLATS) continue;
            Instr fake = *d;
            fake.op = OP_MOV_IMM;
            fake.imm = (int16_t)(int32_t)want_val[w];
            fake.imm64 = (int64_t)(int32_t)want_val[w];
            size_t off = splat_rodata(c, vinfo, &fake, is_512 ? 64 : (is_256 ? 32 : 16));
            int addr_t = zc_alloc_temp(c);
            int vec_t = zc_alloc_temp(c);
            temps[*np] = (int)d->temp_src2;
            vals[*np] = d32;
            if (widths) widths[*np] = d->width;
            vecs[*np] = vec_t;
            (*np)++;
            Instr lea = {.op = OP_LEA_RIP, .temp_dest = (uint32_t)addr_t, .temp_src1 = TEMP_NONE,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = (int64_t)off, .label_idx = 0};
            Instr vld = {.op = is_512 ? OP_V512_LOAD : (is_256 ? OP_V256_LOAD : OP_VLOAD), .temp_dest = (uint32_t)vec_t, .temp_src1 = (uint32_t)addr_t,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = 0, .label_idx = 0};
            ir_insert_at(c, (size_t)(*start_idx), vld);
            ir_insert_at(c, (size_t)(*start_idx), lea);
            (*start_idx) += 2;
            (*end_idx) += 2;
            inserted += 2;
            for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - 2) splat_def[z2].def_idx += 2;
            if (vinfo->inc_instr_idx >= (*start_idx) - 2) vinfo->inc_instr_idx += 2;
            if (vinfo->test_instr_idx >= (*start_idx) - 2) vinfo->test_instr_idx += 2;
            if (vinfo->cmp_instr_idx >= (*start_idx) - 2) vinfo->cmp_instr_idx += 2;
            if (vinfo->red_load_idx >= (*start_idx) - 2) vinfo->red_load_idx += 2;
            if (vinfo->red_store_idx >= (*start_idx) - 2) vinfo->red_store_idx += 2;
            if (vinfo->red_arith_idx >= (*start_idx) - 2) vinfo->red_arith_idx += 2;
        }
        i += inserted;
    }
}

/* Sprint 657: build the magic-division instruction sequence for one
 * div/mod by constant (signed via absolute value, mod via quotient
 * r = n - q*d) into seq[]; returns the result vector temp. */
int vec_build_magic_divmod(ZeroCCCompiler *c, int vec_src1, uint32_t d32, bool uns,
                           bool is_mod, int magic_v, int divisor_v, int v_zero,
                           Instr *seq, int *out_sn) {
    uint32_t ad = uns ? d32 : (d32 & 0x80000000u) ? (uint32_t)(0u - d32) : d32;
    int sn = 0;
    int vadd = get_vec_op(OP_ADD, false, true, false, false, false, false);
    int vsub = get_vec_op(OP_SUB, false, true, false, false, false, false);
    int vmul = get_vec_op(OP_MUL, false, true, false, false, false, false);
    int vxor = get_vec_op(OP_XOR, false, true, false, false, false, false);
    #define VEC657_EMIT(op_, d_, s1_, s2_, imm_) \
    seq[sn++] = (Instr){.op = (uint16_t)(op_), .temp_dest = (uint32_t)(d_), \
        .temp_src1 = (uint32_t)(s1_), .temp_src2 = (uint32_t)(s2_), \
        .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, \
        .imm = (int16_t)(imm_), .imm64 = 0, .label_idx = 0, .width = 0}
    int cur = vec_src1;
    int sign_v = -1;
    if (!uns) {
        sign_v = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_SHR_IMM, sign_v, cur, TEMP_NONE, 31 | (1 << 8));
        int t = zc_alloc_temp(c);
        VEC657_EMIT(vxor, t, cur, sign_v, 0);
        cur = zc_alloc_temp(c);
        VEC657_EMIT(vsub, cur, t, sign_v, 0);
    }
    int qu;
    if (ad == 1) {
        qu = cur;
    } else if ((ad & (ad - 1)) == 0) {
        int sh = __builtin_ctz(ad);
        qu = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_SHR_IMM, qu, cur, TEMP_NONE, sh);
    } else {
        uint32_t magic; int shift, add;
        vec_magic_params(ad, &magic, &shift, &add);
        int t = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_MULHI, t, cur, magic_v, 1);
        if (add) {
            int t2 = zc_alloc_temp(c);
            VEC657_EMIT(vsub, t2, cur, t, 0);
            int t3 = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, t3, t2, TEMP_NONE, 1);
            int t4 = zc_alloc_temp(c);
            VEC657_EMIT(vadd, t4, t3, t, 0);
            qu = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, qu, t4, TEMP_NONE, shift - 1);
        } else {
            qu = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, qu, t, TEMP_NONE, shift);
        }
    }
    int q = qu;
    if (!uns) {
        int t = zc_alloc_temp(c);
        VEC657_EMIT(vxor, t, qu, sign_v, 0);
        q = zc_alloc_temp(c);
        VEC657_EMIT(vsub, q, t, sign_v, 0);
        if (d32 & 0x80000000u) {
            int nq = zc_alloc_temp(c);
            VEC657_EMIT(vsub, nq, v_zero, q, 0);
            q = nq;
        }
    }
    int result = q;
    if (is_mod) {
        int prod = zc_alloc_temp(c);
        VEC657_EMIT(vmul, prod, q, divisor_v, 0);
        result = zc_alloc_temp(c);
        VEC657_EMIT(vsub, result, vec_src1, prod, 0);
    }
    #undef VEC657_EMIT
    *out_sn = sn;
    return result;
}

/* Sprint 603: base identity of an indexed address, for the single-load
 * overlap check. kind: 0 unknown temp, 1 global/rodata, 2 stack array
 * (LEA slot: distinct slots are disjoint objects), 3 pointer slot
 * (same slot = same pointer; distinct slots prove nothing).
 * Sprint 671: `inv` identifies the invariant part of the address (the
 * row base of `a[i][j]`); on the same base, a different or unknown row
 * term is a shifted access of unknown magnitude and refuses like a
 * constant shift, while distinct objects stay disjoint regardless. */

/* Constant byte offset inside an indexed operand: (i + 1) * esz, (i + 1) << 2. */
static int64_t vec_index_const_off(ZeroCCCompiler *c, int start, int pos,
                                   const uint8_t *skip_mask, uint32_t t, int depth) {
    if (depth > 8 || t == TEMP_NONE) return 0;
    int def = find_def_backward_in_loop(c, start, pos, skip_mask, t);
    if (def < 0) return 0;
    const Instr *d = ir_get(c, def);
    if (!d) return 0;
    if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE)
        return vec_index_const_off(c, start, def, skip_mask, d->temp_src1, depth + 1);
    if (d->op == OP_SEXT8 || d->op == OP_SEXT16 || d->op == OP_SEXT32 ||
        d->op == OP_ZEXT8 || d->op == OP_ZEXT16 || d->op == OP_ZEXT32)
        return vec_index_const_off(c, start, def, skip_mask,
                                   (d->temp_src1 != TEMP_NONE) ? d->temp_src1 : d->temp_dest,
                                   depth + 1);
    if (d->op == OP_ADD || d->op == OP_ADD_IMM) {
        uint32_t ops[2] = { (d->temp_src1 != TEMP_NONE) ? d->temp_src1 : d->temp_dest,
                            d->temp_src2 };
        int64_t sum = 0;
        for (int oi = 0; oi < 2; oi++) {
            if (ops[oi] == TEMP_NONE) continue;
            int64_t cv = 0;
            if (resolve_const(c, def, ops[oi], &cv)) sum += cv;
            else sum += vec_index_const_off(c, start, def, skip_mask, ops[oi], depth + 1);
        }
        return sum;
    }
    if (d->op == OP_SUB) {
        /* Sprint 606: stencil index i - 1 contributes -esz. */
        int64_t cv = 0;
        int64_t sub = resolve_const(c, def, d->temp_src2, &cv) ? cv
                    : vec_index_const_off(c, start, def, skip_mask, d->temp_src2, depth + 1);
        return vec_index_const_off(c, start, def, skip_mask, d->temp_src1, depth + 1) - sub;
    }
    if (d->op == OP_SHL) {
        int64_t sh = 0;
        if (resolve_const(c, def, d->temp_src2, &sh) && sh >= 0 && sh <= 4)
            return vec_index_const_off(c, start, def, skip_mask, d->temp_src1, depth + 1) << sh;
        return 0;
    }
    if (d->op == OP_MUL) {
        int64_t m = 0;
        if (resolve_const(c, def, d->temp_src2, &m) && m > 0 && m <= 16)
            return vec_index_const_off(c, start, def, skip_mask, d->temp_src1, depth + 1) * m;
        if (resolve_const(c, def, d->temp_src1, &m) && m > 0 && m <= 16)
            return vec_index_const_off(c, start, def, skip_mask, d->temp_src2, depth + 1) * m;
        return 0;
    }
    return 0;
}

static VecBaseId vec_base_identity_rec(ZeroCCCompiler *c, int start, int end, int pos,
                                       const uint8_t *skip_mask, uint32_t addr,
                                       int loop_var, int32_t counter_slot, int depth) {
    VecBaseId r = { 0, (int64_t)addr, NULL, 0, 0, false };
    if (depth > 8) { r.inv_unknown = true; return r; }
    r.inv = vec_invariant_part_id(c, start, end, pos, skip_mask, addr,
                                  loop_var, counter_slot, &r.inv_unknown);
    uint32_t t = addr;
    int p = pos;
    for (int hop = 0; hop < 16; hop++) {
        int def = find_def_backward_in_loop(c, start, p, skip_mask, t);
        const Instr *d = NULL;
        if (def >= 0) {
            d = ir_get(c, def);
        } else {
            int scan = (start > 256) ? (start - 256) : 0;
            for (int k = start - 1; k >= scan; k--) {
                const Instr *pre = ir_get(c, k);
                if (!pre || pre->op == OP_DEAD || pre->op == OP_NOP) continue;
                if ((int)pre->temp_dest == (int)t) { d = pre; def = k; break; }
            }
            if (!d) { r.id = (int64_t)t; return r; }
        }
        if (!d) return r;
        if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE) {
            t = d->temp_src1; p = def; continue;
        }
        if (d->op == OP_ADD || d->op == OP_ADD_IMM) {
            uint32_t ops[2] = { (d->temp_src1 != TEMP_NONE) ? d->temp_src1 : d->temp_dest,
                                d->temp_src2 };
            /* Sprint 671: an invariant operand may itself be a row base
             * (`A + i * 256`): the base carrier is whichever invariant
             * operand resolves to a global/stack/pointer identity; a
             * pure row term resolves to kind 0 and only contributes its
             * constant offset. Two carriers prove nothing. */
            VecBaseId carrier = { 0, 0, NULL, 0, 0, false };
            bool bad = false;
            for (int oi = 0; oi < 2; oi++) {
                if (ops[oi] == TEMP_NONE) continue;
                int64_t cv = 0;
                if (resolve_const(c, def, ops[oi], &cv)) { r.off += cv; continue; }
                int sc = 0;
                int cls = classify_addr_temp(c, start, end, def, skip_mask, ops[oi],
                                             loop_var, counter_slot, 0, &sc, NULL, NULL);
                if (cls == 1 || cls == 2) { /* indexed part: keep its const offset */
                    r.off += vec_index_const_off(c, start, def, skip_mask, ops[oi], 0);
                    continue;
                }
                if (cls != 0) { bad = true; continue; }
                VecBaseId sub = vec_base_identity_rec(c, start, end, def, skip_mask,
                                                      ops[oi], loop_var, counter_slot,
                                                      depth + 1);
                r.off += sub.off;
                if (sub.kind != 0) {
                    if (carrier.kind != 0) bad = true;
                    else carrier = sub;
                }
            }
            if (bad || carrier.kind == 0) { r.kind = 0; r.id = (int64_t)t; return r; }
            r.kind = carrier.kind;
            r.id = carrier.id;
            r.name = carrier.name;
            return r;
        }
        if (d->op == OP_MOV_GLOBAL) {
            const char *sym = (const char *)(intptr_t)d->imm64;
            r.kind = 1; r.name = (sym && (uintptr_t)sym > 0x10000) ? sym : "?";
            return r;
        }
        if (d->op == OP_LEA_RIP) { r.kind = 1; r.name = ".Lrodata"; r.off += d->imm64; return r; }
        if (d->op == OP_LEA) { r.kind = 2; r.id = d->imm64 ? d->imm64 : d->imm; return r; }
        if (d->op == OP_MOV && d->temp_src1 == TEMP_NONE) {
            r.kind = 3; r.id = d->imm; return r;
        }
        if (d->op == OP_PARAM_LOAD) { r.kind = 3; r.id = d->imm; return r; }
        r.kind = 0; r.id = (int64_t)t; return r;
    }
    return r;
}

VecBaseId vec_base_identity(ZeroCCCompiler *c, int start, int end, int pos,
                                   const uint8_t *skip_mask, uint32_t addr,
                                   int loop_var, int32_t counter_slot) {
    return vec_base_identity_rec(c, start, end, pos, skip_mask, addr,
                                 loop_var, counter_slot, 0);
}

/* 0 unknown, 1 disjoint, 2 identical element, 3 same base shifted.
 * Sprint 671: on the same base, differing/unknown invariant row terms
 * are a shift of unknown magnitude (3), never identical. */
int vec_base_relation(VecBaseId a, VecBaseId b) {
    bool same_row = !a.inv_unknown && !b.inv_unknown && a.inv == b.inv;
    if (a.kind == 1 && b.kind == 1 && a.name && b.name) {
        if (strcmp(a.name, b.name) != 0) return 1;
        return (same_row && a.off == b.off) ? 2 : 3;
    }
    if (a.kind == 2 && b.kind == 2) {
        if (a.id != b.id) return 1;
        return (same_row && a.off == b.off) ? 2 : 3;
    }
    if (a.kind == b.kind && a.kind != 0 && a.id == b.id)
        return (same_row && a.off == b.off) ? 2 : 3;
    if (a.kind == 0 && b.kind == 0 && a.id == b.id && a.off == b.off && same_row) return 2;
    return 0;
}

/* Sprint 646: rename temps first defined inside the scalar remainder
 * clone to fresh ids. The clone otherwise shares temp ids with the
 * vector loop, and a recycled id (counter load redefined by a narrow
 * truncation chain) lets late local promotion forward a promoted value
 * across that redefinition in the clone, miscompiling narrow-store
 * tails. Temps first used (live-in invariants, in-place extends) keep
 * their ids; a renamed temp is indistinguishable from one in a
 * separately written remainder loop. */
bool vec_clone_inplace_op(Opcode op) {
    switch (op) {
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
        case OP_INC: case OP_DEC:
            return true;
        default:
            return false;
    }
}


uint32_t vec_clone_map_temp(ZeroCCCompiler *c, VecCloneTemp *map,
                                   int *map_n, int map_cap, uint32_t id,
                                   bool is_def) {
    if (id == TEMP_NONE || id < 16) return id;
    for (int i = 0; i < *map_n; i++) {
        if (map[i].orig == id) {
            return map[i].fresh == TEMP_NONE ? id : map[i].fresh;
        }
    }
    if (*map_n >= map_cap) return id;
    uint32_t fresh = TEMP_NONE;
    if (is_def) {
        fresh = (uint32_t)zc_alloc_temp(c);
        zc_temp_tag_set(c, fresh, zc_temp_tag(c, id));
    }
    map[*map_n].orig = id;
    map[*map_n].fresh = fresh;
    (*map_n)++;
    return fresh == TEMP_NONE ? id : fresh;
}

/* Collect and materialize splat operands before the loop (Sprint 646
 * scalable, Sprint 1410 runtime scalars): fixed-width constants load
 * from rodata, runtime scalars broadcast via a stride-0 load, and
 * scalable broadcasts are deferred to in-loop dup/vmv emission by the
 * transform (splat_scalar carries the scalar temp). Returns splat_n. */
int vec_materialize_splats(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                           int *start_idx, int *end_idx, bool is_256, bool is_512,
                           VecSplatDef *splat_def, int *splat_vec,
                           int *splat_scalar, int *splat_is_fp) {
    /* 1.9 Loop-invariant constants feeding vector arithmetic: load a 16-byte splat
     *     from rodata once, before the loop, and map the scalar constant to it. */
    int splat_n = 0;
    if (vinfo->is_scalable) {
        /* Sprint 646 scalable splats: materialize the scalar constant
         * before the loop; the broadcast itself (SVE dup/cpy, RVV
         * vmv.v.x/vfmv.v.f) is emitted inside the loop after the
         * whilelt/vsetvli control below, so it covers exactly the
         * active lanes. Float constants convert double->float first:
         * the scalar model holds them as doubles. */
        splat_n = collect_splat_defs(c, vinfo, (*start_idx), (*end_idx), splat_def);
        if (splat_n < 0) splat_n = 0;
        for (int z = 0; z < splat_n; z++) {
            if (splat_def[z].is_runtime) {
                /* Sprint 1410: broadcast the invariant scalar itself;
                 * a slot-load leaf is loaded once before the loop.
                 * Sprint 1418: FP scalars reload via LEA + VLOADSS/SD. */
                splat_is_fp[z] = splat_def[z].is_fp ? 1 : 0;
                splat_vec[z] = zc_alloc_temp(c);
                if (splat_def[z].slot != 0) {
                    int scalar_t = zc_alloc_temp(c);
                    int n_ins = 1;
                    if (splat_def[z].is_fp) {
                        int addr_t = zc_alloc_temp(c);
                        Instr lea = {.op = OP_LEA, .temp_dest = (uint32_t)addr_t,
                                     .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                                     .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                                     .imm = (int16_t)splat_def[z].slot,
                                     .imm64 = splat_def[z].slot, .label_idx = 0};
                        Instr ld = {.op = vinfo->is_double ? OP_VLOADSD : OP_VLOADSS,
                                    .temp_dest = (uint32_t)scalar_t,
                                    .temp_src1 = (uint32_t)addr_t, .temp_src2 = TEMP_NONE,
                                    .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                                    .imm = 0, .imm64 = 0, .label_idx = 0};
                        ir_insert_at(c, (size_t)(*start_idx), ld);
                        ir_insert_at(c, (size_t)(*start_idx), lea);
                        n_ins = 2;
                    } else {
                        Instr ld = {.op = OP_MOV, .temp_dest = (uint32_t)scalar_t,
                                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                                    .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                                    .imm = (int16_t)splat_def[z].slot,
                                    .imm64 = splat_def[z].slot, .label_idx = 0};
                        ir_insert_at(c, (size_t)(*start_idx), ld);
                    }
                    (*start_idx) += n_ins;
                    (*end_idx) += n_ins;
                    for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - n_ins) splat_def[z2].def_idx += n_ins;
                    if (vinfo->inc_instr_idx >= (*start_idx) - n_ins) vinfo->inc_instr_idx += n_ins;
                    if (vinfo->test_instr_idx >= (*start_idx) - n_ins) vinfo->test_instr_idx += n_ins;
                    if (vinfo->cmp_instr_idx >= (*start_idx) - n_ins) vinfo->cmp_instr_idx += n_ins;
                    if (vinfo->red_load_idx >= (*start_idx) - n_ins) vinfo->red_load_idx += n_ins;
                    if (vinfo->red_store_idx >= (*start_idx) - n_ins) vinfo->red_store_idx += n_ins;
                    if (vinfo->red_arith_idx >= (*start_idx) - n_ins) vinfo->red_arith_idx += n_ins;
                    splat_scalar[z] = scalar_t;
                } else {
                    splat_scalar[z] = (int)splat_def[z].scalar_temp;
                }
                continue;
            }
            const Instr *cd = ir_get(c, splat_def[z].def_idx);
            splat_is_fp[z] = (cd->op == OP_FMOV_IMM);
            int scalar_t = zc_alloc_temp(c);
            splat_vec[z] = zc_alloc_temp(c);
            Instr mk = *cd;
            mk.temp_dest = (uint32_t)scalar_t;
            mk.temp_src1 = TEMP_NONE;
            mk.temp_src2 = TEMP_NONE;
            mk.label_idx = 0;
            mk.cond = 0;
            mk.flags_out = 0xFF;
            mk.flags_in = 0xFF;
            ir_insert_at(c, (size_t)(*start_idx), mk);
            (*start_idx)++;
            (*end_idx)++;
            for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - 1) splat_def[z2].def_idx++;
            if (vinfo->inc_instr_idx >= (*start_idx) - 1) vinfo->inc_instr_idx++;
            if (vinfo->test_instr_idx >= (*start_idx) - 1) vinfo->test_instr_idx++;
            if (vinfo->cmp_instr_idx >= (*start_idx) - 1) vinfo->cmp_instr_idx++;
            if (vinfo->red_load_idx >= (*start_idx) - 1) vinfo->red_load_idx++;
            if (vinfo->red_store_idx >= (*start_idx) - 1) vinfo->red_store_idx++;
            if (vinfo->red_arith_idx >= (*start_idx) - 1) vinfo->red_arith_idx++;
            /* SVE cpy takes the float in an s register; the RVV
             * vfmv.v.f emitters convert the double-model scalar
             * themselves, so pre-converting here double-converted. */
            if (splat_is_fp[z] && !vinfo->is_double && vinfo->is_sve) {
                int f32_t = zc_alloc_temp(c);
                Instr cvt = {.op = OP_CVTSD2SS, .temp_dest = (uint32_t)f32_t,
                             .temp_src1 = (uint32_t)scalar_t, .temp_src2 = TEMP_NONE,
                             .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                             .imm = 0, .imm64 = 0, .label_idx = 0};
                ir_insert_at(c, (size_t)(*start_idx), cvt);
                (*start_idx)++;
                (*end_idx)++;
                for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - 1) splat_def[z2].def_idx++;
                if (vinfo->inc_instr_idx >= (*start_idx) - 1) vinfo->inc_instr_idx++;
                if (vinfo->test_instr_idx >= (*start_idx) - 1) vinfo->test_instr_idx++;
                if (vinfo->cmp_instr_idx >= (*start_idx) - 1) vinfo->cmp_instr_idx++;
                if (vinfo->red_load_idx >= (*start_idx) - 1) vinfo->red_load_idx++;
                if (vinfo->red_store_idx >= (*start_idx) - 1) vinfo->red_store_idx++;
                if (vinfo->red_arith_idx >= (*start_idx) - 1) vinfo->red_arith_idx++;
                scalar_t = f32_t;
            }
            splat_scalar[z] = scalar_t;
        }
    } else {
        splat_n = collect_splat_defs(c, vinfo, (*start_idx), (*end_idx), splat_def);
        if (splat_n < 0) splat_n = 0;
        for (int z = 0; z < splat_n; z++) {
            if (splat_def[z].is_runtime) {
                /* Sprint 1410/1429: broadcast the invariant scalar
                 * with a stride-0 128-bit load before the loop. A
                 * slot-load leaf loads from its own private slot; a
                 * pre-loop temp (or a float slot widening to double
                 * lanes) is stored to a fresh frame slot first (the
                 * opt_escape frame-growth pattern), converting the
                 * double-model FP scalar to the lane width. Zero-trip
                 * loops only touch their own frame. */
                int32_t slot = splat_def[z].slot;
                bool widen_slot = splat_def[z].is_fp && slot != 0 &&
                                  splat_def[z].scalar_esz == 4 &&
                                  vinfo->elem_size == 8;
                Instr seq[7];
                int seq_n = 0;
                if (slot == 0 || widen_slot) {
                    /* loc.stack_frame does not cover the callee-save
                     * reserve or every existing slot at vectorize
                     * time (a promoted-params function has frame 0,
                     * and slot -16 landed on the saved-r12 slot).
                     * Allocate below the reserve and below every
                     * slot the IR already references. */
                    int32_t base = c->loc.stack_frame;
                    if (BE(c) && base < BE(c)->callee_save_frame_reserve)
                        base = BE(c)->callee_save_frame_reserve;
                    int ic = (int)ir_get_count(c);
                    for (int k = 0; k < ic; k++) {
                        const Instr *ins = ir_get(c, k);
                        if (!ins) continue;
                        if ((ins->op == OP_MOV || ins->op == OP_MOV_MEM ||
                             ins->op == OP_FSTORE || ins->op == OP_LEA) &&
                            ins->imm < 0 && -ins->imm > base)
                            base = -ins->imm;
                    }
                    c->loc.stack_frame = ((base + 15) & ~15) + 16;
                    int32_t fresh = -c->loc.stack_frame;
                    if (widen_slot) {
                        /* VLOADSS already widens float to the double
                         * scalar model; store it directly. */
                        int a0 = zc_alloc_temp(c), dt = zc_alloc_temp(c);
                        seq[seq_n++] = (Instr){.op = OP_LEA, .temp_dest = (uint32_t)a0,
                            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = (int16_t)slot, .imm64 = slot, .label_idx = 0};
                        seq[seq_n++] = (Instr){.op = OP_VLOADSS, .temp_dest = (uint32_t)dt,
                            .temp_src1 = (uint32_t)a0, .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = 0, .imm64 = 0, .label_idx = 0};
                        seq[seq_n++] = (Instr){.op = OP_FSTORE, .temp_dest = TEMP_NONE,
                            .temp_src1 = (uint32_t)dt, .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = (int16_t)fresh, .imm64 = fresh, .label_idx = 0};
                    } else if (splat_def[z].is_fp && vinfo->elem_size == 4) {
                        int a0 = zc_alloc_temp(c);
                        seq[seq_n++] = (Instr){.op = OP_LEA, .temp_dest = (uint32_t)a0,
                            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = (int16_t)fresh, .imm64 = fresh, .label_idx = 0};
                        seq[seq_n++] = (Instr){.op = OP_VSTORESS, .temp_dest = TEMP_NONE,
                            .temp_src1 = (uint32_t)a0,
                            .temp_src2 = splat_def[z].scalar_temp,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = 0, .imm64 = 0, .label_idx = 0};
                    } else {
                        seq[seq_n++] = (Instr){.op = splat_def[z].is_fp ? OP_FSTORE : OP_MOV_MEM,
                            .temp_dest = TEMP_NONE,
                            .temp_src1 = splat_def[z].scalar_temp, .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = (int16_t)fresh, .imm64 = fresh, .label_idx = 0};
                    }
                    slot = fresh;
                }
                int addr_t = zc_alloc_temp(c);
                int vec_t = zc_alloc_temp(c);
                splat_vec[z] = vec_t;
                splat_is_fp[z] = splat_def[z].is_fp ? 1 : 0;
                seq[seq_n++] = (Instr){.op = OP_LEA, .temp_dest = (uint32_t)addr_t,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)slot, .imm64 = slot, .label_idx = 0};
                seq[seq_n++] = (Instr){.op = OP_V128_LOAD_STRIDED, .temp_dest = (uint32_t)vec_t,
                    .temp_src1 = (uint32_t)addr_t, .temp_src2 = TEMP_NONE,
                    .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = 0, .imm64 = vinfo->elem_size, .label_idx = 0};
                for (int q = 0; q < seq_n; q++)
                    ir_insert_at(c, (size_t)(*start_idx) + (size_t)q, seq[q]);
                (*start_idx) += seq_n;
                (*end_idx) += seq_n;
                for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - seq_n) splat_def[z2].def_idx += seq_n;
                if (vinfo->inc_instr_idx >= (*start_idx) - seq_n) vinfo->inc_instr_idx += seq_n;
                if (vinfo->test_instr_idx >= (*start_idx) - seq_n) vinfo->test_instr_idx += seq_n;
                if (vinfo->cmp_instr_idx >= (*start_idx) - seq_n) vinfo->cmp_instr_idx += seq_n;
                if (vinfo->red_load_idx >= (*start_idx) - seq_n) vinfo->red_load_idx += seq_n;
                if (vinfo->red_store_idx >= (*start_idx) - seq_n) vinfo->red_store_idx += seq_n;
                if (vinfo->red_arith_idx >= (*start_idx) - seq_n) vinfo->red_arith_idx += seq_n;
                continue;
            }
            const Instr *cd = ir_get(c, splat_def[z].def_idx);
            size_t off = splat_rodata(c, vinfo, cd, is_512 ? 64 : (is_256 ? 32 : 16));
            int addr_t = zc_alloc_temp(c);
            int vec_t = zc_alloc_temp(c);
            splat_vec[z] = vec_t;
            Instr lea = {.op = OP_LEA_RIP, .temp_dest = (uint32_t)addr_t, .temp_src1 = TEMP_NONE,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = (int64_t)off, .label_idx = 0};
            Instr vld = {.op = is_512 ? OP_V512_LOAD : (is_256 ? OP_V256_LOAD : OP_VLOAD), .temp_dest = (uint32_t)vec_t, .temp_src1 = (uint32_t)addr_t,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = 0, .label_idx = 0};
            ir_insert_at(c, (size_t)(*start_idx), vld);
            ir_insert_at(c, (size_t)(*start_idx), lea);
            (*start_idx) += 2;
            (*end_idx) += 2;
            for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2].def_idx >= (*start_idx) - 2) splat_def[z2].def_idx += 2;
            if (vinfo->inc_instr_idx >= (*start_idx) - 2) vinfo->inc_instr_idx += 2;
            if (vinfo->test_instr_idx >= (*start_idx) - 2) vinfo->test_instr_idx += 2;
            if (vinfo->cmp_instr_idx >= (*start_idx) - 2) vinfo->cmp_instr_idx += 2;
            if (vinfo->red_load_idx >= (*start_idx) - 2) vinfo->red_load_idx += 2;
            if (vinfo->red_store_idx >= (*start_idx) - 2) vinfo->red_store_idx += 2;
            if (vinfo->red_arith_idx >= (*start_idx) - 2) vinfo->red_arith_idx += 2;
        }
    }

    return splat_n;
}

/* Sprint 1410 rotated form: insert `cmp counter, bound; condset; JE
 * target` at pos (jump when the loop condition is false). */
void vec_insert_cmp_guard(ZeroCCCompiler *c, int pos,
                          const VectorizationInfo *vinfo, uint32_t bound_t,
                          int target_label) {
    int flag_t = zc_alloc_temp(c);
    int cc = vinfo->bound_is_src2 ? (vinfo->rt_le ? CC_LE : CC_LT)
                                  : (vinfo->rt_le ? CC_GE : CC_GT);
    Instr guard[3];
    guard[0] = (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE,
        .temp_src1 = vinfo->bound_is_src2 ? (uint32_t)vinfo->loop_var_temp : bound_t,
        .temp_src2 = vinfo->bound_is_src2 ? bound_t : (uint32_t)vinfo->loop_var_temp,
        .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
    guard[1] = (Instr){.op = OP_COND_SET, .temp_dest = (uint32_t)flag_t,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
        .cond = (uint8_t)cc, .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
    guard[2] = (Instr){.op = OP_JE, .temp_dest = TEMP_NONE,
        .temp_src1 = (uint32_t)flag_t, .temp_src2 = TEMP_NONE,
        .cond = (uint8_t)flag_t, .flags_out = 0xFF, .flags_in = 0xFF,
        .label_idx = (uint16_t)target_label};
    for (int q = 0; q < 3; q++) ir_insert_at(c, (size_t)(pos + q), guard[q]);
}

static int vec_emit_guard_base(ZeroCCCompiler *c, Instr *seq, int n,
                               int kind, int64_t id, int64_t off,
                               uint32_t *out_base) {
    uint32_t base_t;
    if (kind == 3) {
        int t = zc_alloc_temp(c);
        seq[n++] = (Instr){.op = OP_MOV, .temp_dest = (uint32_t)t,
            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
            .flags_out = 0xFF, .flags_in = 0xFF,
            .imm = (int16_t)id, .imm64 = id, .label_idx = 0};
        base_t = (uint32_t)t;
    } else {
        base_t = (uint32_t)id;
    }
    if (off != 0) {
        int ct = zc_alloc_temp(c);
        int t = zc_alloc_temp(c);
        seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)ct,
            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
            .flags_out = 0xFF, .flags_in = 0xFF,
            .imm = (int16_t)off, .imm64 = off, .label_idx = 0};
        seq[n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)t,
            .temp_src1 = base_t, .temp_src2 = (uint32_t)ct,
            .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
        base_t = (uint32_t)t;
    }
    *out_base = base_t;
    return n;
}

/* Sprint 1410/1429/1491 runtime alias guard:
 * Emits one overlap check per recorded unknown-alias pair ahead of the vector
 * loop, jumping to target_label (the scalar fallback clone) if any pair
 * overlaps unsafely.
 * - Same-width load-before-store forward loop: chunking breaks sequential
 *   semantics iff 0 < dst - src < trip * esz, checked as
 *   (dst - src - 1) unsigned < (trip * esz - 1).
 * - Mixed-width, store-before-load, or store-store: any byte-range overlap
 *   goes scalar:
 *   (dst - src + trip * sesz - 1) unsigned < (trip * (lesz + sesz) - 1). */
int vec_insert_alias_guard(ZeroCCCompiler *c, int pos,
                           const VectorizationInfo *vinfo, int target_label) {
    if (!c || !vinfo || vinfo->alias_guard_count <= 0) return 0;

    int total = 0;
    Instr hdr[16];
    int hn = 0;
    int one_t = zc_alloc_temp(c);
    hdr[hn++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)one_t,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
        .flags_out = 0xFF, .flags_in = 0xFF,
        .imm = 1, .imm64 = 1, .label_idx = 0};

    uint32_t trip_t = TEMP_NONE;
    if (vinfo->rt_bound) {
        uint32_t cur = vinfo->rt_bound_temp;
        bool fresh = false;
        if (vinfo->bound_slot < 0) {
            int t = zc_alloc_temp(c);
            hdr[hn++] = (Instr){.op = OP_MOV, .temp_dest = (uint32_t)t,
                .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                .flags_out = 0xFF, .flags_in = 0xFF,
                .imm = (int16_t)vinfo->bound_slot, .imm64 = vinfo->bound_slot,
                .label_idx = 0};
            cur = (uint32_t)t;
            fresh = true;
        }
        uint8_t btag = zc_temp_tag(c, vinfo->rt_bound_temp);
        if (zc_tag_width_bytes(btag) == 4) {
            /* Slot reload / pre-extension temp may carry garbage high bits. */
            uint32_t dst = fresh ? cur : (uint32_t)zc_alloc_temp(c);
            hdr[hn++] = (Instr){.op = (zc_tag_class(btag) == ZC_TAGCLS_UINT) ? OP_ZEXT32 : OP_SEXT32,
                .temp_dest = dst, .temp_src1 = cur, .temp_src2 = TEMP_NONE,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            cur = dst;
        }
        int64_t delta = (vinfo->rt_le ? 1 : 0) - vinfo->rt_init;
        if (delta != 0) {
            int ct = zc_alloc_temp(c);
            int t = zc_alloc_temp(c);
            hdr[hn++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)ct,
                .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                .flags_out = 0xFF, .flags_in = 0xFF,
                .imm = (int16_t)delta, .imm64 = delta, .label_idx = 0};
            hdr[hn++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)t,
                .temp_src1 = cur, .temp_src2 = (uint32_t)ct,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            cur = (uint32_t)t;
        }
        trip_t = cur;
    }
    for (int q = 0; q < hn; q++) ir_insert_at(c, (size_t)(pos + total + q), hdr[q]);
    total += hn;

    for (int p = 0; p < vinfo->alias_guard_count; p++) {
        const VecAliasGuardPair *g = &vinfo->alias_guards[p];
        Instr seq[32];
        int n = 0;
        uint32_t load_base = TEMP_NONE, store_base = TEMP_NONE;
        n = vec_emit_guard_base(c, seq, n, g->load_kind, g->load_id, g->load_off, &load_base);
        n = vec_emit_guard_base(c, seq, n, g->store_kind, g->store_id, g->store_off, &store_base);

        int diff_t = zc_alloc_temp(c);
        seq[n++] = (Instr){.op = OP_SUB, .temp_dest = (uint32_t)diff_t,
            .temp_src1 = store_base, .temp_src2 = load_base,
            .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};

        int lesz = g->load_esz > 0 ? g->load_esz : vinfo->elem_size;
        int sesz = g->store_esz > 0 ? g->store_esz : vinfo->elem_size;
        bool full = g->full_overlap || (lesz != sesz);
        uint32_t lhs_t, rhs_t;

        if (!vinfo->rt_bound) {
            int64_t lrange = vinfo->known_trip * (int64_t)lesz;
            int64_t srange = vinfo->known_trip * (int64_t)sesz;
            if (full) {
                int64_t srm1 = srange - 1;
                if (srm1 != 0) {
                    int ct = zc_alloc_temp(c), lt = zc_alloc_temp(c);
                    seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)ct,
                        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                        .flags_out = 0xFF, .flags_in = 0xFF,
                        .imm = (int16_t)srm1, .imm64 = srm1, .label_idx = 0};
                    seq[n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)lt,
                        .temp_src1 = (uint32_t)diff_t, .temp_src2 = (uint32_t)ct,
                        .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                    lhs_t = (uint32_t)lt;
                } else {
                    lhs_t = (uint32_t)diff_t;
                }
                int64_t tot1 = lrange + srange - 1;
                rhs_t = (uint32_t)zc_alloc_temp(c);
                seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = rhs_t,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)tot1, .imm64 = tot1, .label_idx = 0};
            } else {
                int diff1_t = zc_alloc_temp(c);
                seq[n++] = (Instr){.op = OP_SUB, .temp_dest = (uint32_t)diff1_t,
                    .temp_src1 = (uint32_t)diff_t, .temp_src2 = (uint32_t)one_t,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                lhs_t = (uint32_t)diff1_t;
                int64_t r1 = lrange - 1;
                rhs_t = (uint32_t)zc_alloc_temp(c);
                seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = rhs_t,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)r1, .imm64 = r1, .label_idx = 0};
            }
        } else if (full) {
            uint32_t ranges[2];
            int eszs[2] = { lesz, sesz };
            for (int q = 0; q < 2; q++) {
                int sh = (eszs[q] == 8) ? 3 : (eszs[q] == 4) ? 2 : (eszs[q] == 2) ? 1 : 0;
                if (sh == 0) { ranges[q] = trip_t; continue; }
                int ct = zc_alloc_temp(c), t = zc_alloc_temp(c);
                seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)ct,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)sh, .imm64 = sh, .label_idx = 0};
                seq[n++] = (Instr){.op = OP_SHL, .temp_dest = (uint32_t)t,
                    .temp_src1 = trip_t, .temp_src2 = (uint32_t)ct,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                ranges[q] = (uint32_t)t;
            }
            int lt = zc_alloc_temp(c), rt = zc_alloc_temp(c), r1 = zc_alloc_temp(c);
            seq[n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)lt,
                .temp_src1 = (uint32_t)diff_t, .temp_src2 = ranges[1],
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            seq[n++] = (Instr){.op = OP_SUB, .temp_dest = (uint32_t)rt,
                .temp_src1 = (uint32_t)lt, .temp_src2 = (uint32_t)one_t,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            lhs_t = (uint32_t)rt;
            seq[n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)r1,
                .temp_src1 = ranges[0], .temp_src2 = ranges[1],
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            rhs_t = (uint32_t)zc_alloc_temp(c);
            seq[n++] = (Instr){.op = OP_SUB, .temp_dest = rhs_t,
                .temp_src1 = (uint32_t)r1, .temp_src2 = (uint32_t)one_t,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
        } else {
            int diff1_t = zc_alloc_temp(c);
            seq[n++] = (Instr){.op = OP_SUB, .temp_dest = (uint32_t)diff1_t,
                .temp_src1 = (uint32_t)diff_t, .temp_src2 = (uint32_t)one_t,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            lhs_t = (uint32_t)diff1_t;
            uint32_t range_t = trip_t;
            int shift = (lesz == 8) ? 3 : (lesz == 4) ? 2 : (lesz == 2) ? 1 : 0;
            if (shift != 0) {
                int ct = zc_alloc_temp(c), t = zc_alloc_temp(c);
                seq[n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)ct,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)shift, .imm64 = shift, .label_idx = 0};
                seq[n++] = (Instr){.op = OP_SHL, .temp_dest = (uint32_t)t,
                    .temp_src1 = trip_t, .temp_src2 = (uint32_t)ct,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                range_t = (uint32_t)t;
            }
            rhs_t = (uint32_t)zc_alloc_temp(c);
            seq[n++] = (Instr){.op = OP_SUB, .temp_dest = rhs_t,
                .temp_src1 = range_t, .temp_src2 = (uint32_t)one_t,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
        }

        int flag_t = zc_alloc_temp(c);
        seq[n++] = (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE,
            .temp_src1 = lhs_t, .temp_src2 = rhs_t,
            .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
        seq[n++] = (Instr){.op = OP_COND_SET, .temp_dest = (uint32_t)flag_t,
            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
            .cond = CC_FLT_LT, .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
        seq[n++] = (Instr){.op = OP_JNE, .temp_dest = TEMP_NONE,
            .temp_src1 = (uint32_t)flag_t, .temp_src2 = TEMP_NONE,
            .cond = (uint8_t)flag_t, .flags_out = 0xFF, .flags_in = 0xFF,
            .label_idx = (uint16_t)target_label};
        for (int q = 0; q < n; q++) ir_insert_at(c, (size_t)(pos + total + q), seq[q]);
        total += n;
    }
    return total;
}
