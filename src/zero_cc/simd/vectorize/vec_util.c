/* vec_util.c: shared helpers for the loop auto-vectorizer: constant resolution, address classification, reduction detection, split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"

/* Check if instruction is a vectorizable arithmetic operation. */
/* ZC_VEC_DEBUG=1 prints why a loop was not vectorized (one stderr line per
 * refusal: function, line, reason). No effect on code generation. */
void zc_vec_refuse(const char *fn, int line, const char *reason) {
    static int enabled = -1;
    if (enabled < 0) enabled = getenv("ZC_VEC_DEBUG") != NULL;
    if (enabled) fprintf(stderr, "vec-refuse: %s:%d %s\n", fn, line, reason);
}

bool is_vec_arith(Instr *instr) {
    if (!instr) return false;

    switch (instr->op) {
        case OP_ADD:
        case OP_SUB:
        case OP_MUL:
        case OP_AND:
        case OP_OR:
        case OP_XOR:
        case OP_FADD:
        case OP_FSUB:
        case OP_FMUL:
        case OP_FDIV:
        case OP_DIV:  /* Sprint 619: shape-validated in analysis */
        case OP_MOD:
            return true;
        default:
            return false;
    }
}

bool instr_writes_temp(const Instr *ins, uint32_t t) {
    if (!ins || t == TEMP_NONE) return false;
    if (ins->op == OP_NOP || ins->op == OP_DEAD ||
        ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT ||
        ins->op == OP_CALL_ARG || ins->op == OP_CALL_FPSLOT || ins->op == OP_CALL_RANGE || ins->op == OP_SYSCALL ||
        ins->op == OP_CLONE || ins->op == OP_ASM ||
        ins->op == OP_ASM_ARG || ins->op == OP_ASM_LABEL ||
        ins->op == OP_OVF_TRAP) {
        return false;
    }
    return ins->temp_dest == t;
}

bool is_inplace_ext_on(const Instr *ins, uint32_t t) {
    if (!ins || t == TEMP_NONE) return false;
    switch (ins->op) {
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
            return ins->temp_src1 == t || ins->temp_dest == t;
        default:
            return false;
    }
}

bool resolve_const_at(ZeroCCCompiler *c, int from_idx, uint32_t temp, int64_t *out, int *def_idx_out) {
    if (!c || temp == TEMP_NONE || !zc_temp_is_user(temp) || !out) return false;
    uint32_t cur = temp;
    int pos = from_idx;
    for (int hop = 0; hop < 16; hop++) {
        bool killed = false;
        bool traced = false;
        int limit = (pos > 512) ? (pos - 512) : 0;
        for (int i = pos - 1; i >= limit; i--) {
            const Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            if (is_inplace_ext_on(ins, cur)) continue;
            if (!instr_writes_temp(ins, cur)) continue;
            if (ins->op == OP_MOV_IMM) {
                *out = ins->imm64;
                if (def_idx_out) *def_idx_out = i;
                return true;
            }
            if (ins->op == OP_MOV_REG && ins->temp_src1 != TEMP_NONE) {
                cur = ins->temp_src1;
                pos = i;
                traced = true;
                break;
            }
            killed = true;
            break;
        }
        if (killed) return false;
        if (!traced) {
            if (cur < 65536 && ir_is_constant((int)cur)) {
                *out = ir_get_constant((int)cur);
                if (def_idx_out) *def_idx_out = -1;
                return true;
            }
            return false;
        }
    }
    return false;
}

bool resolve_const(ZeroCCCompiler *c, int from_idx, uint32_t temp, int64_t *out) {
    return resolve_const_at(c, from_idx, temp, out, NULL);
}

/*
 * Recognize compiler-generated float sNaN fixup diamonds emitted by
 * ir_emit_vloadss / ir_emit_vstoress (lowering/builtins/helpers.c):
 * packed OP_VLOAD / OP_VSTORE + OP_VADDPS operate directly on 32-bit IEEE-754
 * floats without double widening, so the scalar sNaN bit-fixup sequences are
 * unnecessary when vectorized and must be ignored during analysis / NOP'd
 * during transform.
 */
void mark_snan_fixup_ranges(ZeroCCCompiler *c, int start, int end, uint8_t *skip_mask) {
    int span = end - start + 1;
    if (!c || !skip_mask || span <= 0) return;
    memset(skip_mask, 0, (size_t)span);
    for (int idx = start; idx <= end; idx++) {
        const Instr *ins = ir_get(c, idx);
        if (!ins) continue;
        if (ins->op == OP_VLOADSS) {
            if (idx >= start + 20 && idx + 8 <= end) {
                const Instr *ld = ir_get(c, idx - 20);
                const Instr *je = ir_get(c, idx + 1);
                const Instr *fs = ir_get(c, idx + 2);
                const Instr *fl = ir_get(c, idx + 7);
                const Instr *lb = ir_get(c, idx + 8);
                if (ld && je && fs && fl && lb &&
                    ld->op == OP_LOAD_32 && ld->temp_src1 == ins->temp_src1 &&
                    (je->op == OP_JE || je->op == OP_JCOND) &&
                    fs->op == OP_FSTORE && fs->temp_src1 == ins->temp_dest &&
                    fl->op == OP_FLOAD && fl->temp_dest == ins->temp_dest &&
                    lb->op == OP_LABEL && lb->label_idx == je->label_idx) {
                    for (int k = idx - 20; k < idx; k++) skip_mask[k - start] = 1;
                    for (int k = idx + 1; k <= idx + 8; k++) skip_mask[k - start] = 1;
                }
            }
        } else if (ins->op == OP_VSTORESS) {
            if (idx + 31 <= end) {
                const Instr *fs = ir_get(c, idx + 1);
                const Instr *ld = ir_get(c, idx + 3);
                const Instr *je = ir_get(c, idx + 25);
                const Instr *st = ir_get(c, idx + 30);
                const Instr *lb = ir_get(c, idx + 31);
                if (fs && ld && je && st && lb &&
                    fs->op == OP_FSTORE && fs->temp_src1 == ins->temp_src2 &&
                    ld->op == OP_LOAD_32 && ld->temp_src1 == ins->temp_src1 &&
                    (je->op == OP_JE || je->op == OP_JCOND) &&
                    st->op == OP_STORE_32 && st->temp_src2 == ins->temp_src1 &&
                    lb->op == OP_LABEL && lb->label_idx == je->label_idx) {
                    for (int k = idx + 1; k <= idx + 31; k++) skip_mask[k - start] = 1;
                }
            }
        }
    }
}

bool temp_redefined_in_span(ZeroCCCompiler *c, int start, int end,
                                   const uint8_t *skip_mask, uint32_t t) {
    for (int k = start; k <= end; k++) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *ins = ir_get(c, k);
        if (!ins || is_inplace_ext_on(ins, t)) continue;
        if (instr_writes_temp(ins, t)) return true;
    }
    return false;
}

int find_def_backward_in_loop(ZeroCCCompiler *c, int start, int pos,
                                     const uint8_t *skip_mask, uint32_t t) {
    for (int k = pos - 1; k >= start; k--) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (is_inplace_ext_on(ins, t)) continue;
        if (instr_writes_temp(ins, t)) return k;
    }
    return -1;
}

/* Sprint 1418: nearest definition before pos, no skip mask (the mask
 * is indexed from the loop start, so searching from 0 with it read
 * out of bounds and could skip the real definition, landing on a
 * stale LEA of a recycled temp: FP reduction accumulator loads were
 * misidentified as the array load). */
int find_def_backward_any(ZeroCCCompiler *c, int pos, uint32_t t) {
    for (int k = pos - 1; k >= 0; k--) {
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (is_inplace_ext_on(ins, t)) continue;
        if (instr_writes_temp(ins, t)) return k;
    }
    return -1;
}

bool is_temp_or_slot_invariant_bound(ZeroCCCompiler *c, int start, int end, int cmp_idx,
                                            const uint8_t *skip_mask, uint32_t t,
                                            int32_t *out_slot) {
    if (t == TEMP_NONE) return false;
    if (out_slot) *out_slot = 0x7fffffff;
    if (!temp_redefined_in_span(c, start, end, skip_mask, t)) {
        return true;
    }
    /* Sprint 1400: extension of a LICM-hoisted slot load writes the
     * bound temp in the header (SEXT32 old, fresh); find_def_backward
     * skips extensions, so scan for it directly. */
    for (int k = cmp_idx - 1; k >= start; k--) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *ins = ir_get(c, k);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        if (ins->temp_dest != t) continue;
        if ((ins->op == OP_SEXT8 || ins->op == OP_SEXT16 ||
             ins->op == OP_SEXT32 || ins->op == OP_ZEXT8 ||
             ins->op == OP_ZEXT16 || ins->op == OP_ZEXT32) &&
            ins->temp_src1 != TEMP_NONE && ins->temp_src1 != t)
            return is_temp_or_slot_invariant_bound(c, start, end, k,
                                                   skip_mask, ins->temp_src1,
                                                   out_slot);
        break;
    }
    int def_idx = find_def_backward_in_loop(c, start, cmp_idx, skip_mask, t);
    if (def_idx >= start) {
        const Instr *ld = ir_get(c, def_idx);
        /* Sprint 606: bound computed in the header from an invariant
         * plus/minus a constant (`i < n - 1`): the temp's value is the
         * bound itself, recomputed identically every iteration, and the
         * scalar clone keeps the computation. Every write must share that shape. */
        if (ld && (ld->op == OP_ADD || ld->op == OP_SUB || ld->op == OP_ADD_IMM || ld->op == OP_AND ||
                   ld->op == OP_MOV_REG)) {
            /* The bound temp may be recomputed identically (e.g. shared
             * with an a[i+1] address temp): every write must be the same
             * invariant-plus-constant shape, checked below per write by
             * requiring the defining write's operands invariant and no
             * other pre-compare write of a different shape (later writes
             * are temp reuse; the bound is recomputed before the compare). */
            bool shape_ok = true;
            for (int k = start; k < cmp_idx; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                const Instr *ins = ir_get(c, k);
                if (!ins || is_inplace_ext_on(ins, t) || !instr_writes_temp(ins, t)) continue;
                if (ins->op != ld->op || ins->temp_src1 != ld->temp_src1 ||
                    ins->temp_src2 != ld->temp_src2) shape_ok = false;
            }
            if (shape_ok) {
                uint32_t ops[2] = { ld->temp_src1, ld->temp_src2 };
                bool ok = false;
                if (ld->op == OP_MOV_REG) {
                    ok = ops[0] != TEMP_NONE &&
                         is_temp_or_slot_invariant_bound(c, start, end, def_idx, skip_mask, ops[0], NULL);
                } else if (ld->op == OP_ADD_IMM) {
                    uint32_t o = (ops[0] != TEMP_NONE) ? ops[0] : ld->temp_dest;
                    ok = o != t && is_temp_or_slot_invariant_bound(c, start, end, def_idx, skip_mask, o, NULL);
                } else {
                    int64_t cv = 0;
                    /* width-mask operand of the AND is a folded constant
                     * temp (not a user temp): also constant here */
                    if (ops[0] != TEMP_NONE && ops[1] != TEMP_NONE &&
                        (resolve_const(c, def_idx, ops[1], &cv) || !zc_temp_is_user(ops[1])))
                        ok = is_temp_or_slot_invariant_bound(c, start, end, def_idx, skip_mask, ops[0], NULL);
                    else if ((ld->op == OP_ADD || ld->op == OP_AND) && ops[0] != TEMP_NONE && ops[1] != TEMP_NONE &&
                             (resolve_const(c, def_idx, ops[0], &cv) || !zc_temp_is_user(ops[0])))
                        ok = is_temp_or_slot_invariant_bound(c, start, end, def_idx, skip_mask, ops[1], NULL);
                }
                if (ok) return true;
            }
        }
        /* Sprint 1400: bound is the in-loop extension of a LICM-hoisted
         * slot load (SEXT32 old, fresh); invariant iff its source is. */
        if (ld && (ld->op == OP_SEXT8 || ld->op == OP_SEXT16 ||
                   ld->op == OP_SEXT32 || ld->op == OP_ZEXT8 ||
                   ld->op == OP_ZEXT16 || ld->op == OP_ZEXT32) &&
            ld->temp_src1 != TEMP_NONE && ld->temp_src1 != t) {
            return is_temp_or_slot_invariant_bound(c, start, end, def_idx,
                                                   skip_mask, ld->temp_src1,
                                                   out_slot);
        }
        if (ld && ld->op == OP_MOV && ld->temp_src1 == TEMP_NONE && ld->imm < 0) {
            int32_t slot = ld->imm;
            bool written = false;
            for (int k = start; k <= end; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                const Instr *ins = ir_get(c, k);
                if (ins && ins->op == OP_MOV_MEM && ins->imm == slot) {
                    written = true;
                    break;
                }
            }
            if (!written) {
                if (out_slot) *out_slot = slot;
                return true;
            }
        }
    }
    return false;
}


/*
 * Detect indexed memory address pattern: addr = base + (idx << scale_shift) or base + (idx * scale)
 * where base is loop-invariant (cls == 0) and idx was loaded from an affine array load in the loop.
 * Returns true if indexed access, with out_base_temp, out_idx_temp, out_scale.
 */
bool is_indexed_add(ZeroCCCompiler *c, int start, int end, int add_idx,
                           const uint8_t *skip_mask, int loop_var, int32_t counter_slot,
                           int *out_base_temp, int *out_idx_temp, int *out_scale) {
    if (add_idx < 0) return false;
    const Instr *d = ir_get(c, add_idx);
    if (!d || d->op != OP_ADD) return false;
    uint32_t op1 = d->temp_src1;
    uint32_t op2 = d->temp_src2;
    if (op1 == TEMP_NONE || op2 == TEMP_NONE) return false;

    /* Try (op1=base, op2=offset) and (op2=base, op1=offset) */
    for (int pass = 0; pass < 2; pass++) {
        uint32_t base = (pass == 0) ? op1 : op2;
        uint32_t offset = (pass == 0) ? op2 : op1;

        int sc_base = 0;
        int cls_base = classify_addr_temp(c, start, end, add_idx, skip_mask, base,
                                          loop_var, counter_slot, 0, &sc_base, NULL, NULL);
        if (cls_base != 0) continue;

        /* Analyze offset */
        int scale = 0;
        uint32_t cand = offset;

        int def_off = find_def_backward_in_loop(c, start, add_idx, skip_mask, offset);
        if (def_off >= 0) {
            const Instr *oi = ir_get(c, def_off);
            if (oi->op == OP_SHL) {
                int64_t sh = 0;
                if (resolve_const(c, def_off, oi->temp_src2, &sh) && sh >= 0 && sh <= 4) {
                    scale = 1 << (int)sh;
                    cand = oi->temp_src1;
                }
            } else if (oi->op == OP_MUL) {
                int64_t m = 0;
                if (resolve_const(c, def_off, oi->temp_src2, &m) && m > 0 && m <= 16) {
                    scale = (int)m;
                    cand = oi->temp_src1;
                } else if (resolve_const(c, def_off, oi->temp_src1, &m) && m > 0 && m <= 16) {
                    scale = (int)m;
                    cand = oi->temp_src2;
                }
            }
        }

        if (scale == 0) continue;

        /* Trace candidate backwards past in-place SEXT/ZEXT and copies */
        uint32_t cur = cand;
        int cur_pos = add_idx;
        for (int depth = 0; depth < 8; depth++) {
            int dc = find_def_backward_in_loop(c, start, cur_pos, skip_mask, cur);
            if (dc < 0) break;
            const Instr *ci = ir_get(c, dc);
            if (!ci) break;
            if (ci->op == OP_SEXT8 || ci->op == OP_SEXT16 || ci->op == OP_SEXT32 ||
                ci->op == OP_ZEXT8 || ci->op == OP_ZEXT16 || ci->op == OP_ZEXT32) {
                if (ci->temp_src1 != TEMP_NONE && ci->temp_src1 != cur) {
                    cur = ci->temp_src1;
                }
                cur_pos = dc;
                continue;
            }
            if (ci->op == OP_MOV_REG && ci->temp_src1 != TEMP_NONE) {
                cur = ci->temp_src1;
                cur_pos = dc;
                continue;
            }
            break;
        }

        /* Verify that cur was loaded from an array in the loop */
        int def_load = find_def_backward_in_loop(c, start, cur_pos, skip_mask, cur);
        if (def_load >= 0) {
            const Instr *li = ir_get(c, def_load);
            if (li->op == OP_LOAD_32 || li->op == OP_FLOAD ||
                li->op == OP_VLOADSS || li->op == OP_VLOADSD) {
                int sc_load = 0;
                int cls_load = classify_addr_temp(c, start, end, def_load, skip_mask, li->temp_src1,
                                                  loop_var, counter_slot, 0, &sc_load, NULL, NULL);
                if (cls_load == 1) {
                    if (out_base_temp) *out_base_temp = (int)base;
                    if (out_idx_temp) *out_idx_temp = (int)li->temp_dest;
                    if (out_scale) *out_scale = scale;
                    return true;
                }
            }
        }
    }
    return false;
}

bool get_indexed_info(ZeroCCCompiler *c, int start, int end, int pos,
                             const uint8_t *skip_mask, uint32_t addr,
                             int loop_var, int32_t counter_slot,
                             int *out_base_temp, int *out_idx_temp, int *out_scale) {
    if (addr == TEMP_NONE) return false;
    int def_idx = find_def_backward_in_loop(c, start, pos, skip_mask, addr);
    if (def_idx < 0) return false;
    const Instr *d = ir_get(c, def_idx);
    if (!d) return false;

    if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE) {
        return get_indexed_info(c, start, end, def_idx, skip_mask, d->temp_src1,
                                loop_var, counter_slot, out_base_temp, out_idx_temp, out_scale);
    }
    return is_indexed_add(c, start, end, def_idx, skip_mask, loop_var, counter_slot,
                          out_base_temp, out_idx_temp, out_scale);
}

/*
 * Classify a temp's definition strictly before consumer index `pos`:
 *   0  = loop-invariant (constant, or invariant pointer/base defined before loop)
 *   1  = affine loop index expression loop_var * S (*scale_out = S)
 *  <0  = not affine
 *
 * Sprint 671 (leading-dimension rows): a pure expression over invariant
 * operands is invariant, so the row base of `a[i][j]` -- global/pointer
 * plus `i * row_bytes`, or `i * ld` for a runtime leading dimension --
 * classifies 0 and the inner access is unit-stride in `j`. The row term
 * is recomputed per vector chunk from the same invariant inputs, exactly
 * as the scalar loop recomputes it per element; a slot feeding it must
 * therefore not be written inside the loop (checked at the OP_MOV leaf),
 * or later elements of a chunk would see a stale row.
 */
int classify_addr_temp(ZeroCCCompiler *c, int start, int end, int pos,
                              const uint8_t *skip_mask, uint32_t t,
                              int loop_var, int32_t counter_slot, int depth,
                              int *scale_out, int32_t *out_base, bool *have_base) {
    if (depth > 8) return -1;
    *scale_out = 0;
    if (t == TEMP_NONE) return -1;

    int def_idx = find_def_backward_in_loop(c, start, pos, skip_mask, t);
    if (def_idx < 0) {
        if (counter_slot == 0x7fffffff && loop_var >= 0 && (int)t == loop_var) {
            *scale_out = 1;
            return 1;
        }
        if (temp_redefined_in_span(c, start, end, skip_mask, t)) {
            if (loop_var >= 0 && (int)t == loop_var) {
                *scale_out = 1;
                return 1;
            }
            return -1;
        }
        if (t < 65536 && ir_is_constant((int)t)) return 0;
        /* Defined before loop header: allow invariant LEA / param / global / slot load */
        int start_scan = (start > 256) ? (start - 256) : 0;
        for (int k = start - 1; k >= start_scan; k--) {
            const Instr *pre = ir_get(c, k);
            if (!pre || is_inplace_ext_on(pre, t)) continue;
            if (!instr_writes_temp(pre, t)) continue;
            if (pre->op == OP_LEA) {
                if (out_base) *out_base = (int32_t)pre->imm64;
                if (have_base) *have_base = true;
                return 0;
            }
            if (pre->op == OP_LEA_RIP || pre->op == OP_MOV_GLOBAL ||
                pre->op == OP_PARAM_LOAD || pre->op == OP_MOV ||
                pre->op == OP_MOV_IMM || pre->op == OP_MOV_REG) {
                return 0;
            }
            break;
        }
        return 0;
    }

    const Instr *d = ir_get(c, def_idx);
    uint32_t s1 = d->temp_src1;
    uint32_t s2 = d->temp_src2;
    int sc1 = 0, sc2 = 0;

    switch (d->op) {
        case OP_MOV_REG:
            return classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                      loop_var, counter_slot, depth + 1, scale_out,
                                      out_base, have_base);
        case OP_MOV:
            if (counter_slot != 0x7fffffff && s1 == TEMP_NONE && d->imm == counter_slot) {
                *scale_out = 1;
                return 1;
            }
            /* A non-counter slot reload is invariant only if the slot is
             * not written in the loop: `for (j) { c[i][j] = ...; i++; }`
             * changes row per element, and a vector chunk computed from
             * the first row would store every lane there (Sprint 671).
             * The same guard covers a pointer slot advanced in the body. */
            if (s1 == TEMP_NONE) {
                for (int k = start; k <= end; k++) {
                    if (skip_mask && skip_mask[k - start]) continue;
                    const Instr *w = ir_get(c, k);
                    if (w && w->op == OP_MOV_MEM && w->imm == d->imm) return -1;
                }
            }
            return 0;  /* loop-invariant local pointer/index reload */
        case OP_LEA:
            if (out_base) *out_base = (int32_t)d->imm64;
            if (have_base) *have_base = true;
            return 0;
        case OP_MOV_IMM:
        case OP_LEA_RIP:
        case OP_MOV_GLOBAL:
        case OP_PARAM_LOAD:
            return 0;
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: {
            /* Copy-form extend (the in-place form is skipped by the def
             * search): invariant stays invariant; an extended counter is
             * still unit-scale. An extend of a scaled affine value can
             * wrap at a width boundary inside a chunk, so refuse it. */
            if (s1 == TEMP_NONE || s1 == t) return -1;
            int cls = classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                         loop_var, counter_slot, depth + 1, &sc1,
                                         NULL, NULL);
            if (cls == 0) return 0;
            if (cls == 1 && sc1 == 1) { *scale_out = 1; return 1; }
            return -1;
        }
        case OP_SHL: {
            int cls = classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                         loop_var, counter_slot, depth + 1, &sc1,
                                         NULL, NULL);
            if (cls == 0) {
                /* Invariant shifted by an invariant amount (`i << k`). */
                int cls2 = classify_addr_temp(c, start, end, def_idx, skip_mask, s2,
                                              loop_var, counter_slot, depth + 1, &sc2,
                                              NULL, NULL);
                return (cls2 == 0) ? 0 : -1;
            }
            int64_t cval = 0;
            if (!resolve_const(c, def_idx, s2, &cval)) return -1;
            if (cval < 0 || cval > 30) return -1;
            if (cls == 1) { *scale_out = sc1 << (int)cval; return 1; }
            return -1;
        }
        case OP_MUL: {
            int64_t cs = -1;
            uint32_t other = TEMP_NONE;
            int64_t cval = 0;
            if (resolve_const(c, def_idx, s1, &cval)) { cs = cval; other = s2; }
            else if (resolve_const(c, def_idx, s2, &cval)) { cs = cval; other = s1; }
            if (cs >= 0 && cs <= (1LL << 20) && other != TEMP_NONE) {
                int cls = classify_addr_temp(c, start, end, def_idx, skip_mask, other,
                                             loop_var, counter_slot, depth + 1, &sc1,
                                             NULL, NULL);
                if (cls == 1) { *scale_out = sc1 * (int)cs; return 1; }
                if (cls == 0) return 0;
                return -1;
            }
            /* Runtime leading dimension: `i * ld`, both invariant. An
             * affine value times a runtime factor is a runtime stride,
             * which the transform cannot emit, so only 0*0 is admitted. */
            int cls1 = classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                          loop_var, counter_slot, depth + 1, &sc1,
                                          NULL, NULL);
            int cls2 = classify_addr_temp(c, start, end, def_idx, skip_mask, s2,
                                          loop_var, counter_slot, depth + 1, &sc2,
                                          NULL, NULL);
            return (cls1 == 0 && cls2 == 0) ? 0 : -1;
        }
        case OP_AND:
        case OP_OR:
        case OP_XOR: {
            /* Masked/wrapped row index (`a[i & 7][j]`): invariant only. */
            int cls1 = classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                          loop_var, counter_slot, depth + 1, &sc1,
                                          NULL, NULL);
            int cls2 = classify_addr_temp(c, start, end, def_idx, skip_mask, s2,
                                          loop_var, counter_slot, depth + 1, &sc2,
                                          NULL, NULL);
            return (cls1 == 0 && cls2 == 0) ? 0 : -1;
        }
        case OP_SUB: {
            /* Sprint 606: stencil index `i - 1` (affine minus invariant).
             * Sprint 671: invariant minus invariant is a row base too
             * (`base - i * row_bytes` style offsets). */
            int cls1 = classify_addr_temp(c, start, end, def_idx, skip_mask, s1,
                                          loop_var, counter_slot, depth + 1, &sc1,
                                          out_base, have_base);
            if (s2 == TEMP_NONE) {
                if (cls1 == 1) { *scale_out = sc1; return 1; }
                return (cls1 == 0) ? 0 : -1;
            }
            int cls2 = classify_addr_temp(c, start, end, def_idx, skip_mask, s2,
                                          loop_var, counter_slot, depth + 1, &sc2,
                                          NULL, NULL);
            if (cls1 == 1 && cls2 == 0) { *scale_out = sc1; return 1; }
            if (cls1 == 0 && cls2 == 0) return 0;
            return -1;
        }
        case OP_ADD:
        case OP_ADD_IMM: {
            uint32_t op1 = (s1 != TEMP_NONE) ? s1 : d->temp_dest;
            int cls1 = classify_addr_temp(c, start, end, def_idx, skip_mask, op1,
                                          loop_var, counter_slot, depth + 1, &sc1,
                                          out_base, have_base);
            if (s2 == TEMP_NONE) {
                if (cls1 == 1) { *scale_out = sc1; return 1; }
                if (cls1 == 0) return 0;
                return -1;
            }
            int cls2 = classify_addr_temp(c, start, end, def_idx, skip_mask, s2,
                                          loop_var, counter_slot, depth + 1, &sc2,
                                          out_base, have_base);
            if (cls1 == 1 && cls2 == 0) { *scale_out = sc1; return 1; }
            if (cls2 == 1 && cls1 == 0) { *scale_out = sc2; return 1; }
            /* Sprint 671: invariant + invariant is the row base itself
             * (`A + i * 256`); refusing it kept every leading-dimension
             * row loop scalar even though the access is unit-stride. */
            if (cls1 == 0 && cls2 == 0) return 0;
            int b_t = -1, i_t = -1, sc_idx = 0;
            if (is_indexed_add(c, start, end, def_idx, skip_mask, loop_var, counter_slot, &b_t, &i_t, &sc_idx)) {
                *scale_out = sc_idx;
                return 2;
            }
            return -1;
        }
        default:
            return -1;
    }
}

/* ---- Sprint 671: invariant-part identity of an address expression ----
 * The overlap check must tell `a[i][j]` from `a[i][j + 1]` and from
 * `a[i + 1][j]` on the same base: the first pair is a shifted in-place
 * access a vector chunk breaks, the second has an unknown row shift.
 * This hashes the invariant part of the address tree (row base, leading
 * dimension term) canonically -- slot/global/constant leaves, commutative
 * operands sorted -- so syntactically equal row terms match across the
 * load and the store even though each access recomputes them into fresh
 * temps. A pure counter part contributes 0. Anything unrecognized sets
 * *unknown; the caller treats that as no proven identity. */
static uint64_t vec_inv_mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h ? h : 1;
}

static uint64_t vec_inv_part_rec(ZeroCCCompiler *c, int start, int end, int pos,
                                 const uint8_t *skip_mask, uint32_t t,
                                 int loop_var, int32_t counter_slot,
                                 int depth, bool *unknown) {
    if (depth > 12 || t == TEMP_NONE) { *unknown = true; return 0; }
    int scale = 0;
    int cls = classify_addr_temp(c, start, end, pos, skip_mask, t,
                                 loop_var, counter_slot, 0, &scale, NULL, NULL);
    if (cls < 0 || cls == 2) { *unknown = true; return 0; }
    int def_idx = find_def_backward_in_loop(c, start, pos, skip_mask, t);
    if (def_idx < 0) {
        if (loop_var >= 0 && (int)t == loop_var) return 0;  /* counter leaf */
        if (t < 65536 && ir_is_constant((int)t))
            return vec_inv_mix(0xC0ULL, (uint64_t)ir_get_constant((int)t));
        if (temp_redefined_in_span(c, start, end, skip_mask, t)) {
            *unknown = true;
            return 0;
        }
        /* Hoisted invariant temp: identify by its pre-loop definition when
         * visible, else by the shared temp id itself. */
        int scan = (start > 256) ? (start - 256) : 0;
        for (int k = start - 1; k >= scan; k--) {
            const Instr *pre = ir_get(c, k);
            if (!pre || is_inplace_ext_on(pre, t)) continue;
            if (!instr_writes_temp(pre, t)) continue;
            if (pre->op == OP_LEA) return vec_inv_mix(0x1EAULL, (uint64_t)pre->imm64);
            if (pre->op == OP_MOV && pre->temp_src1 == TEMP_NONE)
                return vec_inv_mix(0x5107ULL, (uint64_t)(int64_t)pre->imm);
            if (pre->op == OP_MOV_GLOBAL) {
                const char *sym = (const char *)(intptr_t)pre->imm64;
                uint64_t h = 0x610BULL;
                if (sym && (uintptr_t)sym > 0x10000)
                    for (const char *p = sym; *p; p++) h = vec_inv_mix(h, (uint8_t)*p);
                return h;
            }
            if (pre->op == OP_MOV_IMM) return vec_inv_mix(0xC0ULL, (uint64_t)pre->imm64);
            if (pre->op == OP_PARAM_LOAD) return vec_inv_mix(0x9A9ULL, (uint64_t)(int64_t)pre->imm);
            break;
        }
        return vec_inv_mix(0x7E99ULL, t);
    }
    const Instr *d = ir_get(c, def_idx);
    uint32_t s1 = d->temp_src1;
    uint32_t s2 = d->temp_src2;
    switch (d->op) {
        case OP_MOV_REG:
            return vec_inv_part_rec(c, start, end, def_idx, skip_mask, s1,
                                    loop_var, counter_slot, depth + 1, unknown);
        case OP_MOV:
            if (s1 == TEMP_NONE && d->imm == counter_slot) return 0;
            return vec_inv_mix(0x5107ULL, (uint64_t)(int64_t)d->imm);
        case OP_LEA:
            return vec_inv_mix(0x1EAULL, (uint64_t)d->imm64);
        case OP_LEA_RIP:
            return vec_inv_mix(0x819ULL, (uint64_t)d->imm64);
        case OP_MOV_IMM:
            return vec_inv_mix(0xC0ULL, (uint64_t)d->imm64);
        case OP_PARAM_LOAD:
            return vec_inv_mix(0x9A9ULL, (uint64_t)(int64_t)d->imm);
        case OP_MOV_GLOBAL: {
            const char *sym = (const char *)(intptr_t)d->imm64;
            uint64_t h = 0x610BULL;
            if (sym && (uintptr_t)sym > 0x10000)
                for (const char *p = sym; *p; p++) h = vec_inv_mix(h, (uint8_t)*p);
            else
                *unknown = true;
            return h;
        }
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: {
            uint64_t a = vec_inv_part_rec(c, start, end, def_idx, skip_mask, s1,
                                          loop_var, counter_slot, depth + 1, unknown);
            return a ? vec_inv_mix(0xE57ULL + (uint64_t)d->op, a) : 0;
        }
        case OP_ADD: case OP_ADD_IMM: case OP_SUB: case OP_MUL:
        case OP_AND: case OP_OR: case OP_XOR: case OP_SHL: {
            uint32_t op1 = (s1 != TEMP_NONE) ? s1 : d->temp_dest;
            uint64_t a = vec_inv_part_rec(c, start, end, def_idx, skip_mask, op1,
                                          loop_var, counter_slot, depth + 1, unknown);
            uint64_t b = 0;
            if (s2 != TEMP_NONE)
                b = vec_inv_part_rec(c, start, end, def_idx, skip_mask, s2,
                                     loop_var, counter_slot, depth + 1, unknown);
            else if (d->op == OP_ADD_IMM)
                b = vec_inv_mix(0xC0ULL, (uint64_t)d->imm64);
            if (!a && !b) return 0;  /* pure counter arithmetic */
            bool comm = (d->op == OP_ADD || d->op == OP_MUL || d->op == OP_AND ||
                         d->op == OP_OR || d->op == OP_XOR);
            if (comm && a > b) { uint64_t tmp = a; a = b; b = tmp; }
            return vec_inv_mix(vec_inv_mix(0xB10ULL + (uint64_t)d->op, a), b);
        }
        default:
            *unknown = true;
            return 0;
    }
}

uint64_t vec_invariant_part_id(ZeroCCCompiler *c, int start, int end, int pos,
                               const uint8_t *skip_mask, uint32_t t,
                               int loop_var, int32_t counter_slot, bool *unknown) {
    bool unk = false;
    uint64_t id = vec_inv_part_rec(c, start, end, pos, skip_mask, t,
                                   loop_var, counter_slot, 0, &unk);
    if (unknown) *unknown = unk;
    return unk ? 0 : id;
}

/* Sprint 1410: see opt_vectorize_internal.h. The splat is materialized
 * once before the loop, so the scalar must hold one value for every
 * iteration: a pre-loop temp the body never rewrites (in-place extends
 * of it are idempotent and keep the low bytes), or a load of a private
 * stack slot the body never writes. A slot whose address is taken
 * anywhere could be written through the loop's array store
 * (`d = &k`), so that refuses; a never-address-taken slot cannot be
 * reached by a legal array store. Complex/vector/128-bit temps
 * refuse. Sprint 1418: with allow_fp (scalable RVV only) an FP temp
 * whose tag width matches elem_size is admitted: the materialization
 * reloads the slot with VLOADSS/SD (or broadcasts the pre-loop temp)
 * and vfmv.v.f broadcasts it. */
bool vec_runtime_splat_leaf(ZeroCCCompiler *c, int start, int end, int pos,
                            const uint8_t *skip_mask, uint32_t t, int elem_size,
                            bool allow_fp, int *def_out, int32_t *slot_out) {
    if (def_out) *def_out = -1;
    if (slot_out) *slot_out = 0;
    if (!zc_temp_is_user(t) || end <= start) return false;
    uint8_t tag = zc_temp_tag(c, t);
    uint8_t cls = zc_tag_class(tag);
    bool is_fp = (cls == ZC_TAGCLS_FLOAT);
    if (is_fp) {
        /* The scalar model holds floats widened to double, so the tag
         * width may be 8 in a float loop (and 4 for a float scalar
         * widened into a double loop); vfmv.v.f converts exactly as
         * the scalar CVT would. The slot-load form below still pins
         * the load width to elem_size. */
        if (!allow_fp || (elem_size != 4 && elem_size != 8) ||
            (zc_tag_width_bytes(tag) != 4 && zc_tag_width_bytes(tag) != 8)) return false;
    } else {
        if (elem_size != 1 && elem_size != 2 && elem_size != 4) return false;
        if (cls == ZC_TAGCLS_COMPLEX || cls == ZC_TAGCLS_VECTOR ||
            cls == ZC_TAGCLS_INT128 || cls == ZC_TAGCLS_UINT128) return false;
    }

    /* Only a true in-place extend (source is t itself, or implicit)
     * keeps t's value; is_inplace_ext_on also matches an extend that
     * defines t from a different temp, which is a real definition
     * (the fill_bytes shape: slot load to one temp, SEXT8 into the
     * store operand temp). Skipping that misread the operand as a
     * pre-loop temp and broadcast an unwritten frame slot. */
    int def_idx = -1;
    for (int k = pos - 1; k >= start; k--) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *d = ir_get(c, k);
        if (!d || d->op == OP_NOP || d->op == OP_DEAD) continue;
        if (is_inplace_ext_on(d, t) && d->temp_dest == t &&
            (d->temp_src1 == t || d->temp_src1 == TEMP_NONE)) continue;
        if (instr_writes_temp(d, t)) { def_idx = k; break; }
    }
    if (def_idx < 0) {
        /* Pre-loop temp: no body instruction may rewrite it, or a later
         * iteration would read a different scalar than the splat. */
        for (int k = start; k <= end; k++) {
            if (skip_mask && skip_mask[k - start]) continue;
            const Instr *d = ir_get(c, k);
            if (!d) continue;
            if (is_inplace_ext_on(d, t) && d->temp_dest == t &&
                (d->temp_src1 == t || d->temp_src1 == TEMP_NONE)) continue;
            if (instr_writes_temp(d, t)) return false;
        }
        return true;
    }
    const Instr *d = ir_get(c, def_idx);
    if (is_fp) return vec_fp_splat_slot_leaf(c, start, end, skip_mask, def_idx,
                                             elem_size, def_out, slot_out);
    if (d->op != OP_MOV || d->temp_src1 != TEMP_NONE || d->imm >= 0) return false;
    int32_t slot = d->imm;
    /* The slot's low elem_size bytes must be the whole scalar value:
     * a narrower integer local leaves the upper slot bytes stale, and
     * an untagged temp proves nothing about the slot width. */
    if (cls == ZC_TAGCLS_PTR) {
        /* pointer slot is stored whole; low bytes are exact */
    } else if ((cls == ZC_TAGCLS_INT || cls == ZC_TAGCLS_UINT) &&
               zc_tag_width_bytes(tag) >= elem_size) {
    } else {
        return false;
    }
    for (int k = start; k <= end; k++) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *ins = ir_get(c, k);
        if (!ins) continue;
        if ((ins->op == OP_MOV_MEM || ins->op == OP_FSTORE) && ins->imm == slot)
            return false;
        /* The carrier temp may be recycled after the consumer (the
         * copy_loop shape reuses k's temp for the ADD result): the
         * value source is the slot, the nearest write before the
         * consumer is this slot load, and every iteration reloads it.
         * Only a write to the slot itself changes the scalar. */
    }
    int count = (int)ir_get_count(c);
    for (int k = 0; k < count; k++) {
        const Instr *ins = ir_get(c, k);
        if (ins && ins->op == OP_LEA && ins->imm == slot) return false;
    }
    if (def_out) *def_out = def_idx;
    if (slot_out) *slot_out = slot;
    return true;
}

/*
 * True when `t` at consumer index `pos` is a pure element-wise arithmetic
 * chain (ADD/SUB/MUL/FADD/FSUB/FMUL/FDIV) built only from loop array loads.
 */
bool value_is_vec_chain(ZeroCCCompiler *c, int start, int pos,
                               const uint8_t *skip_mask, uint32_t t, int depth, VecChainCtx *vc) {
    if (depth > 24 || t == TEMP_NONE) return false;

    int def_idx = -1;
    for (int k = pos - 1; k >= start; k--) {
        if (skip_mask && skip_mask[k - start]) continue;
        const Instr *d = ir_get(c, k);
        if (!d || d->op == OP_NOP || d->op == OP_DEAD) continue;
        if ((d->op == OP_SEXT8 || d->op == OP_SEXT16 || d->op == OP_SEXT32 ||
             d->op == OP_ZEXT8 || d->op == OP_ZEXT16 || d->op == OP_ZEXT32) &&
            (d->temp_src1 == t || d->temp_dest == t)) {
            if (d->temp_src1 != TEMP_NONE && d->temp_dest != d->temp_src1) {
                return value_is_vec_chain(c, start, k, skip_mask, d->temp_src1, depth + 1, vc);
            }
            continue;
        }
        if (instr_writes_temp(d, t)) { def_idx = k; break; }
    }
    if (def_idx < 0) {
        /* Sprint 646: a constant defined before the loop (LICM-hoisted
         * divisor/splat operand) is a loop-invariant splat operand. */
        int64_t cv = 0;
        if (vc->allow_const_splat &&
            resolve_const_at(c, pos, t, &cv, NULL) &&
            cv >= INT32_MIN && cv <= INT32_MAX) return true;
        /* Sprint 1410: a runtime scalar defined before the loop. */
        if (vc->allow_runtime_splat && vc->body_end > start &&
            vec_runtime_splat_leaf(c, start, vc->body_end, pos, skip_mask, t,
                                   vc->elem_size, vc->allow_fp_runtime_splat, NULL, NULL)) {
            vc->saw_runtime_splat = true;
            return true;
        }
        return false;
    }

    const Instr *d = ir_get(c, def_idx);
    /* Sprint 1418: an FP slot load is a runtime splat, not an array
     * load; the leaf proof (private slot, never written) decides. */
    if (vc->allow_runtime_splat && vc->allow_fp_runtime_splat && vc->body_end > start &&
        (d->op == OP_VLOADSS || d->op == OP_VLOADSD || d->op == OP_FLOAD) &&
        vec_runtime_splat_leaf(c, start, vc->body_end, pos, skip_mask, t,
                               vc->elem_size, true, NULL, NULL)) {
        vc->saw_runtime_splat = true;
        return true;
    }
    if (d->op == OP_LOAD_BYTE || d->op == OP_LOAD_16 ||
        d->op == OP_LOAD_32 || d->op == OP_FLOAD ||
        d->op == OP_VLOADSS || d->op == OP_VLOADSD) {
        vc->saw_load = true;
        return true;
    }
    if (d->op == OP_MOV_REG || d->op == OP_FMOV || d->op == OP_CVTSS2SD || d->op == OP_CVTSD2SS) {
        return value_is_vec_chain(c, start, def_idx, skip_mask, d->temp_src1, depth + 1, vc);
    }
    if (d->op == OP_SEXT8 || d->op == OP_SEXT16 || d->op == OP_SEXT32 ||
        d->op == OP_ZEXT8 || d->op == OP_ZEXT16 || d->op == OP_ZEXT32) {
        return value_is_vec_chain(c, start, def_idx, skip_mask, d->temp_src1, depth + 1, vc);
    }

    /* Integer negate becomes 0 - x only when x has a vector mapping.
     * NEG is not a splat consumer, so a constant-only operand is not
     * sufficient even if another part of the same arm reads a load. */
    if (d->op == OP_NEG && d->width == 4) {
        VecChainCtx operand = *vc;
        operand.saw_load = false;
        if (!value_is_vec_chain(c, start, def_idx, skip_mask, d->temp_src1,
                                depth + 1, &operand) || !operand.saw_load) return false;
        vc->saw_neg = vc->saw_load = true;
        if (operand.saw_runtime_splat) vc->saw_runtime_splat = true;
        return true;
    }

    /* Sprint 1410: an in-body load of an invariant private slot. */
    if (vc->allow_runtime_splat && vc->body_end > start &&
        d->op == OP_MOV && d->temp_src1 == TEMP_NONE &&
        vec_runtime_splat_leaf(c, start, vc->body_end, pos, skip_mask, t,
                               vc->elem_size, vc->allow_fp_runtime_splat, NULL, NULL)) {
        vc->saw_runtime_splat = true;
        return true;
    }

    /* A constant defined in the body is a loop-invariant splat operand. */
    if (vc->allow_const_splat && (d->op == OP_MOV_IMM || d->op == OP_FMOV_IMM)) {
        if (d->op == OP_FMOV_IMM) return true;
        int64_t v = d->imm64 ? d->imm64 : d->imm;
        return v >= INT32_MIN && v <= INT32_MAX;
    }

    bool arith = (d->op == OP_ADD || d->op == OP_SUB || d->op == OP_MUL ||
                  d->op == OP_AND || d->op == OP_OR || d->op == OP_XOR ||
                  d->op == OP_FADD || d->op == OP_FSUB || d->op == OP_FMUL ||
                  d->op == OP_FDIV ||
                  (vc->allow_divmod && (d->op == OP_DIV || d->op == OP_MOD)));
    if (!arith) return false;

    VecChainCtx lhs = *vc, rhs = *vc;
    lhs.saw_load = lhs.saw_runtime_splat = false;
    rhs.saw_load = rhs.saw_runtime_splat = false;
    if (!value_is_vec_chain(c, start, def_idx, skip_mask, d->temp_src1, depth + 1, &lhs) ||
        !value_is_vec_chain(c, start, def_idx, skip_mask, d->temp_src2, depth + 1, &rhs))
        return false;
    /* Sprint 1410: invariant arithmetic recomputed in the body
     * (`a[i] + x * y`, constant or runtime operands alike) must stay
     * scalar: the transform keeps splat-by-splat arithmetic scalar
     * (Sprint 671, its result may feed address math), so the outer
     * load-fed op would read the scalar result temp under a vector
     * mapping and miscompile. LICM normally hoists the invariant to
     * a pre-loop temp leaf, which is admitted as a splat. */
    if (!lhs.saw_load && !rhs.saw_load) return false;
    if (lhs.saw_load || rhs.saw_load) vc->saw_load = true;
    if (lhs.saw_runtime_splat || rhs.saw_runtime_splat) vc->saw_runtime_splat = true;
    if (lhs.saw_neg || rhs.saw_neg) vc->saw_neg = true;
    return true;
}

bool trace_temp_to_slot_load(ZeroCCCompiler *c, int start, int pos,
                                    const uint8_t *skip_mask, uint32_t t,
                                    int32_t counter_slot) {
    uint32_t cur = t;
    int cur_pos = pos;
    for (int depth = 0; depth < 8; depth++) {
        int def_idx = find_def_backward_in_loop(c, start, cur_pos, skip_mask, cur);
        if (def_idx < 0) return false;
        const Instr *d = ir_get(c, def_idx);
        if (d->op == OP_MOV && d->temp_src1 == TEMP_NONE && d->imm == counter_slot) {
            return true;
        }
        if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE) {
            cur = d->temp_src1;
            cur_pos = def_idx;
            continue;
        }
        return false;
    }
    return false;
}

/**
 * Detect horizontal vector reduction in loop
 */
/* True when `t` (read at `pos`) is the plain accumulator value: a load or a
 * copy/extend of one, not the result of arithmetic. A step like
 * `s = s * 31 + a[i]` feeds the add with a MUL result, and treating that as
 * a horizontal sum reduction silently drops the multiply. */
bool acc_operand_is_plain(ZeroCCCompiler *c, int start, int pos,
                                 const uint8_t *skip_mask, uint32_t t, int depth) {
    if (depth > 8) return false;
    if (t == TEMP_NONE) return false;
    int def = find_def_backward_in_loop(c, start, pos, skip_mask, t);
    if (def < 0) return true; /* defined before the loop */
    const Instr *d = ir_get(c, def);
    if (!d) return false;
    switch (d->op) {
        case OP_LOAD_32: case OP_FLOAD: case OP_VLOADSS: case OP_VLOADSD:
        case OP_MOV: case OP_MOV_MEM:
            return true;
        case OP_MOV_REG: case OP_SEXT32: case OP_ZEXT32: case OP_CVTSS2SD: case OP_CVTSD2SS:
            return acc_operand_is_plain(c, start, def, skip_mask,
                                        d->temp_src1 != TEMP_NONE ? d->temp_src1 : d->temp_dest,
                                        depth + 1);
        default:
            return false;
    }
}

/* Reused temps may now hold arithmetic results. Match the reaching load,
 * not its numeric temp ID; a single value-forwarding op is supported. */
static bool reduction_operand_from_load(ZeroCCCompiler *c, int start, int use,
                                        const uint8_t *skip_mask, uint32_t temp,
                                        int load_idx) {
    if (!zc_temp_is_user(temp)) return false;
    int def = find_def_backward_in_loop(c, start, use, skip_mask, temp);
    if (def == load_idx) return true;
    if (def <= load_idx) return false;
    const Instr *i = ir_get(c, def);
    if (!i || (i->op != OP_SEXT32 && i->op != OP_ZEXT32 &&
               i->op != OP_MOV_REG && i->op != OP_CVTSS2SD)) return false;
    uint32_t src = i->temp_src1 != TEMP_NONE ? i->temp_src1 : i->temp_dest;
    return zc_temp_is_user(src) &&
           find_def_backward_in_loop(c, start, def, skip_mask, src) == load_idx;
}

/* Sprint 1418: dot-product reduction operand: an element-wise chain
 * over the array loads (`s += a[i] * b[i]`), no invariant leaves. */
static bool reduction_operand_from_chain(ZeroCCCompiler *c, int start, int use,
                                         const uint8_t *skip_mask, uint32_t temp,
                                         const int *arr_loads, int arr_n, int depth) {
    if (!zc_temp_is_user(temp) || depth > 8) return false;
    int def = find_def_backward_in_loop(c, start, use, skip_mask, temp);
    if (def < 0) return false;
    for (int q = 0; q < arr_n; q++) if (def == arr_loads[q]) return true;
    const Instr *i = ir_get(c, def);
    if (!i) return false;
    if (i->op == OP_SEXT32 || i->op == OP_ZEXT32 || i->op == OP_MOV_REG ||
        i->op == OP_FMOV || i->op == OP_CVTSS2SD || i->op == OP_CVTSD2SS) {
        uint32_t src = i->temp_src1 != TEMP_NONE ? i->temp_src1 : i->temp_dest;
        return reduction_operand_from_chain(c, start, def, skip_mask, src,
                                            arr_loads, arr_n, depth + 1);
    }
    if (i->op == OP_ADD || i->op == OP_SUB || i->op == OP_MUL ||
        i->op == OP_FADD || i->op == OP_FSUB || i->op == OP_FMUL || i->op == OP_FDIV) {
        return reduction_operand_from_chain(c, start, def, skip_mask, i->temp_src1,
                                            arr_loads, arr_n, depth + 1) &&
               reduction_operand_from_chain(c, start, def, skip_mask, i->temp_src2,
                                            arr_loads, arr_n, depth + 1);
    }
    return false;
}

bool detect_loop_reduction(
    ZeroCCCompiler *c,
    int start, int end,
    const uint8_t *skip_mask,
    int loop_var,
    int32_t counter_slot,
    int *out_arr_load_idx,
    int *out_red_load_idx,
    int *out_red_store_idx,
    int *out_red_arith_idx,
    int32_t *out_red_slot,
    int *out_red_temp,
    int *out_red_op,
    bool *out_is_fp,
    bool *out_is_double,
    bool allow_chain_operand
) {
    int arr_load_idx = -1;
    int arr_loads[2] = {-1, -1};
    int arr_load_count = 0;
    int elem_size = 4;
    (void)elem_size;
    bool is_fp = false;
    bool is_double = false;

    /* 1. Find the single array load and check for NO array stores */
    for (int i = start; i <= end; i++) {
        if (skip_mask && skip_mask[i - start]) continue;
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_DEAD || ins->op == OP_NOP) continue;

        bool is_load = (ins->op == OP_LOAD_32 || ins->op == OP_FLOAD ||
                        ins->op == OP_VLOADSS || ins->op == OP_VLOADSD);
        bool is_store = (ins->op == OP_STORE_32 || ins->op == OP_FSTORE ||
                         ins->op == OP_VSTORESS || ins->op == OP_VSTORESD);

        if (is_load || is_store) {
            uint32_t addr = (ins->op == OP_STORE_32) ? ins->temp_src2 : ins->temp_src1;
            int scale = 0;
            int32_t base_off = 0;
            bool have_base = false;
            int cls = classify_addr_temp(c, start, end, i, skip_mask, addr,
                                         loop_var, counter_slot, 0, &scale,
                                         &base_off, &have_base);
            if (cls == 1) {
                if (is_store) {
                    /* Array store found - not a pure reduction loop */
                    ZC_VEC_REFUSE("reduction: array store in loop");
                    return false;
                }
                bool is_dbl = (ins->op == OP_VLOADSD || ins->op == OP_FLOAD);
                int esz_req = is_dbl ? 8 : 4;
                if (scale <= 0 || (scale % esz_req) != 0) { ZC_VEC_REFUSE("reduction: element scale does not match width"); return false; }
                arr_load_idx = i;
                if (arr_load_count < 2) arr_loads[arr_load_count] = i;
                arr_load_count++;
                elem_size = esz_req;
                if (is_dbl) {
                    is_double = true;
                    is_fp = true;
                } else if (ins->op == OP_VLOADSS) {
                    is_fp = true;
                }
            }
        }
    }

    if (arr_load_idx < 0 || arr_load_count > (allow_chain_operand ? 2 : 1)) { ZC_VEC_REFUSE("reduction: not exactly one array load"); return false; }

    /* 2. Find reduction arithmetic that consumes the indexed load. */
    int red_arith_idx = -1;
    int red_op = 0;
    uint32_t acc_in_temp = TEMP_NONE;
    uint32_t acc_out_temp = TEMP_NONE;

    for (int i = arr_load_idx + 1; i <= end; i++) {
        if (skip_mask && skip_mask[i - start]) continue;
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_DEAD || ins->op == OP_NOP) continue;

        if (ins->op == OP_ADD || ins->op == OP_FADD) {
            bool src1_matches = allow_chain_operand
                ? reduction_operand_from_chain(c, start, i, skip_mask, ins->temp_src1, arr_loads, arr_load_count, 0)
                : reduction_operand_from_load(c, start, i, skip_mask, ins->temp_src1, arr_load_idx);
            bool src2_matches = allow_chain_operand
                ? reduction_operand_from_chain(c, start, i, skip_mask, ins->temp_src2, arr_loads, arr_load_count, 0)
                : reduction_operand_from_load(c, start, i, skip_mask, ins->temp_src2, arr_load_idx);

            if (src1_matches || src2_matches) {
                red_arith_idx = i;
                red_op = ins->op;
                acc_in_temp = src1_matches ? ins->temp_src2 : ins->temp_src1;
                acc_out_temp = ins->temp_dest;
                if (ins->op == OP_FADD) is_fp = true;
                break;
            }
        }
    }

    if (red_arith_idx < 0) { ZC_VEC_REFUSE("reduction: no accumulating arithmetic"); return false; }
    if (!acc_operand_is_plain(c, start, red_arith_idx, skip_mask, acc_in_temp, 0)) { ZC_VEC_REFUSE("reduction: accumulator operand not plain"); return false; }

    /* Widening integer reduction (Sprint 657 probe): a 64-bit accumulator
     * over 32-bit elements cannot accumulate in 32-bit lanes -- the lane
     * sums and the horizontal total wrap mod 2^32 while the scalar loop
     * keeps the full 64-bit sum, so totals outside int32 come back off by
     * a multiple of 2^32 (test/isa_qemu/89_vec_widening_reduction.c).
     * Refuse until a widening (i64-lane) reduction exists. The widening
     * shows either as an OP_SEXT32/OP_ZEXT32 between the element load and
     * the add, or as an 8/16-byte integer tag on the accumulator temps. */
    if (red_op == OP_ADD) {
        const Instr *add = ir_get(c, red_arith_idx);
        uint32_t elem_temp = (add->temp_src1 == acc_in_temp) ? add->temp_src2 : add->temp_src1;
        int elem_def = find_def_backward_in_loop(c, start, red_arith_idx, skip_mask, elem_temp);
        bool widened = false;
        if (elem_def > arr_load_idx) {
            const Instr *ed = ir_get(c, elem_def);
            if (ed && (ed->op == OP_SEXT32 || ed->op == OP_ZEXT32)) widened = true;
        }
        uint8_t acc_tag = zc_temp_tag(c, acc_out_temp);
        if (zc_tag_width_bytes(acc_tag) > 4 &&
            (zc_tag_class(acc_tag) == ZC_TAGCLS_INT || zc_tag_class(acc_tag) == ZC_TAGCLS_UINT ||
             zc_tag_class(acc_tag) == ZC_TAGCLS_INT128 || zc_tag_class(acc_tag) == ZC_TAGCLS_UINT128))
            widened = true;
        if (widened) { ZC_VEC_REFUSE("reduction: widening integer accumulator"); return false; }
    }

    /* 3. Find accumulator store and load */
    int red_store_idx = -1;
    int32_t red_slot = 0x7fffffff;
    int red_temp = -1;

    /* Find store that writes acc_out_temp */
    for (int i = red_arith_idx + 1; i <= end; i++) {
        if (skip_mask && skip_mask[i - start]) continue;
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_DEAD || ins->op == OP_NOP) continue;

        if (ins->op == OP_MOV_MEM && ins->imm < 0 && ins->imm != counter_slot) {
            if (ins->temp_src1 == acc_out_temp) {
                red_store_idx = i;
                red_slot = ins->imm;
                break;
            }
            int def = find_def_backward_in_loop(c, start, i, skip_mask, ins->temp_src1);
            if (def == red_arith_idx) {
                red_store_idx = i;
                red_slot = ins->imm;
                break;
            }
        } else if (ins->op == OP_VSTORESS || ins->op == OP_VSTORESD || ins->op == OP_FSTORE) {
            uint32_t val = (ins->op == OP_FSTORE) ? ins->temp_src1 : ins->temp_src2;
            if (val == acc_out_temp) {
                /* Sprint 1418 (RVV only; FP reassociation must not
                 * newly admit fixed-width): FSTORE value=src1, slot=imm. */
                uint32_t addr = (allow_chain_operand && ins->op == OP_FSTORE) ? TEMP_NONE : ins->temp_src1;
                int def_addr = (addr == TEMP_NONE) ? -1 : allow_chain_operand
                    ? find_def_backward_any(c, i, addr)
                    : find_def_backward_in_loop(c, start, i, skip_mask, addr);
                if (def_addr >= 0) {
                    Instr *da = ir_get(c, def_addr);
                    if (da && da->op == OP_LEA && da->imm < 0 && da->imm != counter_slot) {
                        red_store_idx = i;
                        red_slot = da->imm;
                        break;
                    }
                } else if (ins->imm < 0 && ins->imm != counter_slot) {
                    red_store_idx = i;
                    red_slot = ins->imm64 ? (int32_t)ins->imm64 : ins->imm;
                    break;
                }
            }
        }
    }

    int red_load_idx = -1;
    if (red_slot != 0x7fffffff) {
        /* Find accumulator load from red_slot */
        for (int i = start; i <= end; i++) {
            if (skip_mask && skip_mask[i - start]) continue;
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_DEAD || ins->op == OP_NOP) continue;

            if (ins->op == OP_MOV && ins->temp_src1 == TEMP_NONE && ins->imm == red_slot) {
                red_load_idx = i;
                break;
            } else if (ins->op == OP_VLOADSS || ins->op == OP_VLOADSD || ins->op == OP_FLOAD) {
                uint32_t addr = ins->temp_src1;
                int def_addr = (addr == TEMP_NONE) ? -1 : allow_chain_operand
                    ? find_def_backward_any(c, i, addr)
                    : find_def_backward_in_loop(c, start, i, skip_mask, addr);
                if (def_addr >= 0) {
                    Instr *da = ir_get(c, def_addr);
                    if (da && da->op == OP_LEA && da->imm == red_slot) {
                        red_load_idx = i;
                        break;
                    }
                } else if (ins->imm == red_slot || ins->imm64 == red_slot) {
                    red_load_idx = i;
                    break;
                }
            }
        }
    } else {
        /* Register accumulator */
        uint32_t true_acc = acc_in_temp;
        int def_in = find_def_backward_in_loop(c, start, red_arith_idx, skip_mask, acc_in_temp);
        int store_out = -1;
        if (def_in >= 0) {
            Instr *din = ir_get(c, def_in);
            if (din && (din->op == OP_MOV_REG || (allow_chain_operand && din->op == OP_FMOV)) && zc_temp_is_user(din->temp_src1)) {
                for (int j = red_arith_idx + 1; j <= end; j++) {
                    if (skip_mask && skip_mask[j - start]) continue;
                    Instr *dj = ir_get(c, j);
                    if (dj && (dj->op == OP_MOV_REG || (allow_chain_operand && dj->op == OP_FMOV)) && dj->temp_dest == din->temp_src1 && dj->temp_src1 == acc_out_temp) {
                        true_acc = din->temp_src1;
                        store_out = j;
                        break;
                    }
                }
            }
        }
        /* A register accumulator is loop-carried only if the add updates it in
         * place or its result is copied back to it; `arr[i] + invariant` is not. */
        if (store_out < 0 && acc_out_temp != true_acc) { ZC_VEC_REFUSE("reduction: register accumulator not loop-carried"); return false; }
        if (zc_temp_is_user(true_acc) && zc_temp_is_user(acc_out_temp)) {
            red_temp = (int)true_acc;
            if (store_out >= 0 && def_in >= 0) {
                red_load_idx = def_in;
                red_store_idx = store_out;
            }
        } else {
            ZC_VEC_REFUSE("reduction: unrecognized accumulator form");
            return false;
        }
    }

    if (red_slot == 0x7fffffff && red_temp < 0) { ZC_VEC_REFUSE("reduction: no accumulator found"); return false; }

    /* The accumulator operand of the matched add must really be the value
     * loaded from the accumulator slot. Otherwise the add is an unrelated
     * `arr[i] + invariant` and the true accumulation happens elsewhere. */
    if (red_slot != 0x7fffffff) {
        if (red_load_idx < 0) { ZC_VEC_REFUSE("reduction: accumulator load missing"); return false; }
        uint32_t cur = acc_in_temp;
        int at = red_arith_idx;
        bool traced = false;
        for (int step = 0; step < 8 && cur != TEMP_NONE; step++) {
            int dd = find_def_backward_in_loop(c, start, at, skip_mask, cur);
            if (dd < 0) break;
            if (dd == red_load_idx) { traced = true; break; }
            const Instr *di = ir_get(c, dd);
            if (!di) break;
            if (di->op == OP_MOV_REG || (allow_chain_operand && di->op == OP_FMOV) ||
                di->op == OP_SEXT32 || di->op == OP_ZEXT32 ||
                di->op == OP_CVTSS2SD || di->op == OP_CVTSD2SS) {
                cur = (di->temp_src1 != TEMP_NONE) ? di->temp_src1 : di->temp_dest;
                at = dd;
            } else {
                break;
            }
        }
        if (!traced) { ZC_VEC_REFUSE("reduction: accumulator trace failed"); return false; }
    }

    *out_arr_load_idx = arr_load_idx;
    *out_red_load_idx = red_load_idx;
    *out_red_store_idx = red_store_idx;
    *out_red_arith_idx = red_arith_idx;
    *out_red_slot = red_slot;
    *out_red_temp = red_temp;
    *out_red_op = red_op;
    *out_is_fp = is_fp;
    *out_is_double = is_double;

    return true;
}

int detect_loop_diamonds(ZeroCCCompiler *c, int start, int end, int test_idx,
                                const uint8_t *skip_mask, LoopCondDiamond *diamonds, int max_diamonds) {
    int count = 0;
    for (int i = start + 1; i < end; i++) {
        if (i == test_idx || (skip_mask && skip_mask[i - start])) continue;
        Instr *je = ir_get(c, i);
        if (!je || je->op != OP_JE) continue;
        uint32_t cond_t = je->temp_src1;
        if (!zc_temp_is_user(cond_t)) continue;

        int condset_idx = -1;
        for (int k = i - 1; k >= start; k--) {
            if (skip_mask && skip_mask[k - start]) continue;
            Instr *ins = ir_get(c, k);
            if (ins && ins->op == OP_COND_SET && ins->temp_dest == cond_t) {
                condset_idx = k;
                break;
            }
        }
        if (condset_idx < 0) continue;

        int cmp_idx = -1;
        for (int k = condset_idx - 1; k >= start; k--) {
            if (skip_mask && skip_mask[k - start]) continue;
            Instr *ins = ir_get(c, k);
            if (ins && (ins->op == OP_CMP || ins->op == OP_VCMPSS || ins->op == OP_VCMPSD)) {
                cmp_idx = k;
                break;
            }
        }
        if (cmp_idx < 0) continue;

        int else_lid = (int)je->label_idx;
        int target_pos = -1;
        for (int k = start; k <= end; k++) {
            Instr *ins = ir_get(c, k);
            if (ins && ins->op == OP_LABEL && (int)ins->label_idx == else_lid) {
                target_pos = k;
                break;
            }
        }
        if (target_pos <= i || target_pos >= end) continue;

        Instr *before_target = ir_get(c, target_pos - 1);
        if (before_target && before_target->op == OP_JMP) {
            int end_lid = (int)before_target->label_idx;
            int end_pos = -1;
            for (int k = target_pos + 1; k <= end; k++) {
                Instr *ins = ir_get(c, k);
                if (ins && ins->op == OP_LABEL && (int)ins->label_idx == end_lid) {
                    end_pos = k;
                    break;
                }
            }
            if (end_pos <= target_pos || end_pos > end) continue;

            int then_last = target_pos - 2;
            int then_val = -1;
            int res_t = -1;
            for (int k = i + 1; k <= then_last; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                Instr *ins = ir_get(c, k);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->op == OP_MOV_REG || ins->op == OP_FMOV) {
                    res_t = (int)ins->temp_dest;
                    then_val = (int)ins->temp_src1;
                }
            }
            if (res_t < 0 || then_val < 0) continue;

            int else_last = end_pos - 1;
            int else_val = -1;
            for (int k = target_pos + 1; k <= else_last; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                Instr *ins = ir_get(c, k);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if ((ins->op == OP_MOV_REG || ins->op == OP_FMOV) && (int)ins->temp_dest == res_t) {
                    else_val = (int)ins->temp_src1;
                }
            }
            if (else_val < 0) continue;

            Instr *cmp_ins = ir_get(c, cmp_idx);
            Instr *cs_ins = ir_get(c, condset_idx);
            bool is_fp = (cmp_ins->op == OP_VCMPSS || cmp_ins->op == OP_VCMPSD ||
                          (cmp_ins->flags_out == 0xFE) ||
                          ((zc_temp_tag(c, cmp_ins->temp_src1) & 0x0F) == ZC_TAGCLS_FLOAT));

            if (count < max_diamonds) {
                LoopCondDiamond *d = &diamonds[count++];
                d->cmp_idx = cmp_idx;
                d->condset_idx = condset_idx;
                d->je_idx = i;
                d->then_start = i + 1;
                d->then_end = then_last;
                d->jmp_idx = target_pos - 1;
                d->else_label_idx = target_pos;
                d->else_start = target_pos + 1;
                d->else_end = else_last;
                d->end_label_idx = end_pos;
                d->res_temp = res_t;
                d->then_val = then_val;
                d->else_val = else_val;
                d->cond = (int)cs_ins->cond;
                d->is_fp = is_fp;
                d->esz = is_fp ? (cmp_ins->op == OP_VCMPSD ? 8 : 4) : 4;
                d->vec_mask = -1;
                d->vec_res = -1;
                d->vec_then = -1;
                d->vec_else = -1;
            }
            i = end_pos;
        } else {
            /* Single-arm if without else */
            int end_pos = target_pos;
            int then_last = end_pos - 1;
            int then_val = -1;
            int res_t = -1;
            for (int k = i + 1; k <= then_last; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                Instr *ins = ir_get(c, k);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->op == OP_MOV_REG || ins->op == OP_FMOV) {
                    res_t = (int)ins->temp_dest;
                    then_val = (int)ins->temp_src1;
                }
            }
            if (res_t < 0 || then_val < 0) continue;

            Instr *cmp_ins = ir_get(c, cmp_idx);
            Instr *cs_ins = ir_get(c, condset_idx);
            bool is_fp = (cmp_ins->op == OP_VCMPSS || cmp_ins->op == OP_VCMPSD ||
                          (cmp_ins->flags_out == 0xFE) ||
                          ((zc_temp_tag(c, cmp_ins->temp_src1) & 0x0F) == ZC_TAGCLS_FLOAT));

            if (count < max_diamonds) {
                LoopCondDiamond *d = &diamonds[count++];
                d->cmp_idx = cmp_idx;
                d->condset_idx = condset_idx;
                d->je_idx = i;
                d->then_start = i + 1;
                d->then_end = then_last;
                d->jmp_idx = -1;
                d->else_label_idx = -1;
                d->else_start = -1;
                d->else_end = -1;
                d->end_label_idx = end_pos;
                d->res_temp = res_t;
                d->then_val = then_val;
                d->else_val = res_t;
                d->cond = (int)cs_ins->cond;
                d->is_fp = is_fp;
                d->esz = is_fp ? (cmp_ins->op == OP_VCMPSD ? 8 : 4) : 4;
                d->vec_mask = -1;
                d->vec_res = -1;
                d->vec_then = -1;
                d->vec_else = -1;
            }
            i = end_pos;
        }
    }
    return count;
}
