/* vec_analyze.c: per-loop legality analysis for the auto-vectorizer, split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/opt_loop_idiom.h"
#include "zero_cc/ir/ir_opcode_class.h"

static int trace_ubmax_load_byte(ZeroCCCompiler *c, int start, int pos,
                                 const uint8_t *skip_mask, uint32_t temp) {
    uint32_t cur = temp;
    for (int depth = 0; depth < 16; depth++) {
        int found = -1;
        for (int k = pos - 1; k >= start; k--) {
            if (skip_mask && skip_mask[k - start]) continue;
            const Instr *ins = ir_get(c, k);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            if ((ins->op == OP_SEXT8 || ins->op == OP_SEXT16 || ins->op == OP_SEXT32) &&
                (ins->temp_dest == cur || is_inplace_ext_on(ins, cur))) {
                return -1; /* refuse signed extension */
            }
            if (is_inplace_ext_on(ins, cur)) {
                if (ins->op == OP_ZEXT8) continue;
                return -1;
            }
            if (instr_writes_temp(ins, cur)) {
                found = k;
                break;
            }
        }
        if (found < 0) return -1;
        const Instr *d = ir_get(c, found);
        if (d->op == OP_LOAD_BYTE) return found;
        if ((d->op == OP_MOV_REG || d->op == OP_ZEXT8) && d->temp_src1 != TEMP_NONE) {
            cur = d->temp_src1;
            pos = found;
            continue;
        }
        return -1;
    }
    return -1;
}

static bool match_ubmax_diamond(ZeroCCCompiler *c, int start, int end,
                                const uint8_t *skip_mask, const LoopCondDiamond *dm,
                                int loop_var, int counter_slot) {
    if (!dm || dm->is_fp || dm->else_start < 0 || dm->then_val < 0 || dm->else_val < 0) return false;
    const Instr *cm = ir_get(c, dm->cmp_idx);
    if (!cm || cm->op != OP_CMP || cm->temp_src1 == TEMP_NONE || cm->temp_src2 == TEMP_NONE) return false;
    int c1 = trace_ubmax_load_byte(c, start, dm->cmp_idx, skip_mask, cm->temp_src1);
    int c2 = trace_ubmax_load_byte(c, start, dm->cmp_idx, skip_mask, cm->temp_src2);
    int tl = trace_ubmax_load_byte(c, start, dm->then_end + 1, skip_mask, (uint32_t)dm->then_val);
    int el = trace_ubmax_load_byte(c, start, dm->else_end + 1, skip_mask, (uint32_t)dm->else_val);
    if (c1 < 0 || c2 < 0 || tl < 0 || el < 0 || c1 == c2) return false;
    VecBaseId bc1 = vec_base_identity(c, start, end, c1, skip_mask, ir_get(c, c1)->temp_src1, loop_var, counter_slot);
    VecBaseId bc2 = vec_base_identity(c, start, end, c2, skip_mask, ir_get(c, c2)->temp_src1, loop_var, counter_slot);
    VecBaseId btl = vec_base_identity(c, start, end, tl, skip_mask, ir_get(c, tl)->temp_src1, loop_var, counter_slot);
    VecBaseId bel = vec_base_identity(c, start, end, el, skip_mask, ir_get(c, el)->temp_src1, loop_var, counter_slot);
    if (vec_base_relation(bc1, bc2) == 2) return false;
    if (dm->cond == CC_GT || dm->cond == CC_GE) {
        if ((tl != c1 && vec_base_relation(btl, bc1) != 2) ||
            (el != c2 && vec_base_relation(bel, bc2) != 2)) return false;
    } else if (dm->cond == CC_LT || dm->cond == CC_LE) {
        if ((tl != c2 && vec_base_relation(btl, bc2) != 2) ||
            (el != c1 && vec_base_relation(bel, bc1) != 2)) return false;
    } else {
        return false;
    }
    return true;
}

/* Sprint 1410 alias guard: trace an indexed address to the invariant
 * base value usable before the loop: a pre-loop temp (kind 0) or a
 * private slot load (kind 3, id = slot offset), plus a constant byte
 * offset. Anything else (global, stack array, computed row base)
 * refuses; disjoint/identical pairs never reach here. */
static bool vec_guard_base(ZeroCCCompiler *c, int start, int end, int pos,
                           const uint8_t *skip_mask, uint32_t addr,
                           int loop_var, int32_t counter_slot, int depth,
                           int *kind_out, int64_t *id_out, int64_t *off_out) {
    if (depth > 8 || addr == TEMP_NONE) return false;
    int def = find_def_backward_in_loop(c, start, pos, skip_mask, addr);
    if (def < 0) {
        *kind_out = 0; *id_out = (int64_t)addr; *off_out = 0;
        return true;
    }
    const Instr *d = ir_get(c, def);
    if (!d) return false;
    if (d->op == OP_MOV_REG && d->temp_src1 != TEMP_NONE)
        return vec_guard_base(c, start, end, def, skip_mask, d->temp_src1,
                              loop_var, counter_slot, depth + 1,
                              kind_out, id_out, off_out);
    if (d->op == OP_MOV && d->temp_src1 == TEMP_NONE && d->imm < 0) {
        *kind_out = 3; *id_out = d->imm; *off_out = 0;
        return true;
    }
    if (d->op == OP_PARAM_LOAD) {
        *kind_out = 0; *id_out = (int64_t)addr; *off_out = 0;
        return true;
    }
    if (d->op == OP_ADD || d->op == OP_ADD_IMM) {
        uint32_t ops[2] = { (d->temp_src1 != TEMP_NONE) ? d->temp_src1 : d->temp_dest,
                            d->temp_src2 };
        int64_t off = 0;
        uint32_t inv = TEMP_NONE;
        for (int oi = 0; oi < 2; oi++) {
            if (ops[oi] == TEMP_NONE) continue;
            int64_t cv = 0;
            if (resolve_const(c, def, ops[oi], &cv)) { off += cv; continue; }
            int sc = 0;
            int cls = classify_addr_temp(c, start, end, def, skip_mask, ops[oi],
                                         loop_var, counter_slot, 0, &sc, NULL, NULL);
            if (cls == 1 || cls == 2) continue; /* indexed part */
            if (cls != 0 || inv != TEMP_NONE) return false;
            inv = ops[oi];
        }
        if (inv == TEMP_NONE) return false;
        if (!vec_guard_base(c, start, end, def, skip_mask, inv,
                            loop_var, counter_slot, depth + 1,
                            kind_out, id_out, off_out)) return false;
        *off_out += off;
        return true;
    }
    return false;
}

/**
 * Analyze a single loop for vectorization opportunities
 */
void analyze_loop_for_vectorization_full(VectorizationStateFull *state, LoopInfo *loop, bool nested) {
    if (state->loop_count >= state->capacity) return;
    ZeroCCCompiler *c = state->comp;

    VecChainCtx vc = {0};
    VectorizationInfo *vinfo = &state->loops[state->loop_count];
    vinfo->is_vectorizable = false;
    vinfo->body_start_idx = loop->header_idx;
    vinfo->body_end_idx = loop->exit_idx;
    vinfo->inc_instr_idx = -1;
    vinfo->inc_use_src2 = false;
    vinfo->is_aligned = false;
    vinfo->stride_bytes = 0;
    vinfo->is_scalable = false; vinfo->is_rvv = false; vinfo->is_sve = false;
    vinfo->bound_temp = TEMP_NONE; vinfo->bound_slot = 0x7fffffff;
    vinfo->counter_slot = 0x7fffffff; vinfo->has_strided_access = false;
    vinfo->has_mixed_width = false; vinfo->has_general_divmod = false;
    vinfo->narrow_esz = 0; vinfo->rt_bound = false;
    vinfo->rt_bound_temp = TEMP_NONE; vinfo->rt_width = 0;
    vinfo->rt_init = 0; vinfo->rt_le = false; vinfo->bound_inclusive = false;
    vinfo->rt_rotated = false; vinfo->has_runtime_splat = false;
    vinfo->alias_guard = false;
    vinfo->guard_load_kind = vinfo->guard_store_kind = -1;
    vinfo->guard_load_id = vinfo->guard_store_id = 0;
    vinfo->guard_load_off = vinfo->guard_store_off = 0;
    vinfo->guard_load_esz = vinfo->guard_store_esz = 0;

    int start = loop->header_idx;
    int end = loop->exit_idx;
    int span = end - start + 1;
    if (span <= 2) { ZC_VEC_REFUSE("analysis: loop span too small"); return; }

    uint8_t skip_buf[2048];
    uint8_t *skip_mask = (span <= 2048) ? skip_buf : (uint8_t *)calloc((size_t)span, 1);
    if (!skip_mask) { ZC_VEC_REFUSE("analysis: allocation failed"); return; }
    mark_snan_fixup_ranges(c, start, end, skip_mask);

    int64_t byte_idiom_trip = 0;
    int load_count = 0;
    int store_count = 0;
    int arith_count = 0;
    int base_temp = -1;
    int loop_var = -1;
    bool has_int8_mem = false;
    bool has_int16_mem = false;
    bool has_int32_mem = false;
    bool has_f32_mem = false;
    bool has_f64_mem = false;
    bool has_double = false;
    bool has_fp = false;
    bool has_call = false;
    bool has_mid_body_cond = false;
    int int_divmod_count = 0;
    bool has_narrow_store = false;

    for (int idx = start; idx <= end; idx++) {
        if (skip_mask[idx - start]) continue;
        Instr *instr = ir_get(c, idx);
        if (!instr || instr->op == OP_DEAD) continue;
        if (instr->op == OP_NOP) {
            if (instr->imm == VEC_PEEL_MARKER) {
                has_call = true;
                break;
            }
            continue;
        }

        if (instr->op == OP_CALL || instr->op == OP_CALL_INDIRECT ||
            instr->op == OP_RET || instr->op == OP_SYSCALL ||
            instr->op == OP_CLONE || instr->op == OP_ASM ||
            instr->op == OP_SETJMP || instr->op == OP_LONGJMP ||
            instr->op == OP_OVF_TRAP || instr->op == OP_TRAP ||
            instr->op == OP_ASAN_CHECK) {
            has_call = true;
            continue;
        }

        if (instr->op == OP_LOAD_BYTE) {
            load_count++;
            if (base_temp < 0) base_temp = (int)instr->temp_src1;
            has_int8_mem = true;
        } else if (instr->op == OP_LOAD_16) {
            load_count++;
            if (base_temp < 0) base_temp = (int)instr->temp_src1;
            has_int16_mem = true;
        } else if (instr->op == OP_LOAD_32 || instr->op == OP_FLOAD ||
                   instr->op == OP_VLOADSS || instr->op == OP_VLOADSD) {
            load_count++;
            if (base_temp < 0) base_temp = (int)instr->temp_src1;
            if (instr->op == OP_VLOADSD || instr->op == OP_FLOAD) {
                has_double = true; has_fp = true; has_f64_mem = true;
            } else if (instr->op == OP_VLOADSS) {
                has_fp = true; has_f32_mem = true;
            } else {
                has_int32_mem = true;
            }
        }
        /* Widening the IV step also advances any unconverted store. Do not
         * admit a loop with an address store the transform cannot lower. */
        bool supported_store = instr->op == OP_STORE_BYTE || instr->op == OP_STORE_16 ||
                               instr->op == OP_STORE_32 || instr->op == OP_FSTORE ||
                               instr->op == OP_VSTORESS || instr->op == OP_VSTORESD;
        if (!supported_store && (ir_op_flags(instr->op) & (IR_OPF_MEM_WRITE | IR_OPF_STORE64))) {
            if (skip_mask != skip_buf) free(skip_mask);
            ZC_VEC_REFUSE("analysis: unsupported memory store");
            return;
        }
        if (instr->op == OP_STORE_BYTE) {
            store_count++;
            has_int8_mem = true;
            has_narrow_store = true;
        } else if (instr->op == OP_STORE_16) {
            store_count++;
            has_int16_mem = true;
            has_narrow_store = true;
        } else if (supported_store) {
            store_count++;
            if (instr->op == OP_VSTORESD || instr->op == OP_FSTORE) {
                has_double = true; has_fp = true; has_f64_mem = true;
            } else if (instr->op == OP_VSTORESS) {
                has_fp = true; has_f32_mem = true; has_narrow_store = true;
            } else {
                has_int32_mem = true;
            }
        }
        if (instr->op == OP_FADD || instr->op == OP_FSUB ||
            instr->op == OP_FMUL || instr->op == OP_FDIV) {
            has_fp = true;
        }
        if (instr->op == OP_DIV || instr->op == OP_MOD) {
            int_divmod_count++;
        } else if (instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
                   instr->op == OP_UDIV64 || instr->op == OP_UMOD64) {
            int_divmod_count += 1000; /* 64-bit div/mod: never admitted */
        }
        if (is_vec_arith(instr)) {
            arith_count++;
        }
    }

    bool is_pure_copy = (store_count >= 1 && load_count >= 1);
    /* Sprint 616: zero-load store-constant loops admitted; chain
     * check proves an in-body constant splat, no load to alias. */
    bool is_store_const = (store_count >= 1 && load_count == 0);
    int mem_kind_count = (has_int8_mem ? 1 : 0) + (has_int16_mem ? 1 : 0) + (has_int32_mem ? 1 : 0) + (has_f32_mem ? 1 : 0) + (has_f64_mem ? 1 : 0);
    /* Sprint 619/646 mixed widths: narrow integer kinds compute in
     * dword lanes (widening loads / narrowing stores). */
    bool mixed_width = false;
    bool fp_mixed = false;
    int narrow_esz = 0;
    if (mem_kind_count > 1 && !has_fp && !has_double &&
        (has_int8_mem || has_int16_mem)) {
        mixed_width = true;
        narrow_esz = has_int8_mem ? 1 : 2;
    } else if (has_f32_mem && has_f64_mem && !has_int8_mem &&
               !has_int16_mem && !has_int32_mem) {
        /* Sprint 646 FP width mix: compute in double lanes. */
        mixed_width = true;
        fp_mixed = true;
        narrow_esz = 4;
    }
    if (fp_mixed) {
        /* Rounding guard: CVTSD2SS exact only feeding a float
         * store; arithmetic/reduction/diamond shapes refuse. */
        for (int i = start; i <= end; i++) {
            if (skip_mask[i - start]) continue;
            const Instr *d = ir_get(c, i);
            if (!d || d->op != OP_CVTSD2SS) continue;
            bool store_fed = false;
            for (int k = i + 1; k <= end; k++) {
                if (skip_mask[k - start]) continue;
                const Instr *u = ir_get(c, k);
                if (!u) continue;
                if (u->op == OP_VSTORESS &&
                    (u->temp_src2 == d->temp_dest)) { store_fed = true; break; }
                if ((u->op == OP_MOV_REG || u->op == OP_FMOV) &&
                    u->temp_src1 == d->temp_dest) continue;
                if (u->temp_src1 == d->temp_dest ||
                    u->temp_src2 == d->temp_dest) break;
            }
            if (!store_fed) {
                if (skip_mask != skip_buf) free(skip_mask);
                ZC_VEC_REFUSE("analysis: FP mix intermediate rounding");
                return;
            }
        }
    }
    if (has_call || int_divmod_count >= 1000 ||
        (mem_kind_count > 1 && !mixed_width) ||
        (load_count < 1 && !is_store_const) ||
        (arith_count < 1 && !is_pure_copy && !is_store_const)) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: call, 64-bit divmod, mixed element widths, or no load/arith");
        return;
    }
    vinfo->has_mixed_width = mixed_width;
    vinfo->narrow_esz = narrow_esz;
    /* Compute element size: mixed loops compute in dword lanes. */
    int compute_esz = fp_mixed ? 8 : mixed_width ? 4 :
        (has_double ? 8 : (has_int8_mem ? 1 : (has_int16_mem ? 2 : 4)));

    /* Locate loop exit test (header exit JE or conditional backedge) and check
     * that there are no non-sNaN mid-body conditional branches. */
    int test_idx = -1;
    int cmp_idx = -1;
    int condset_idx = -1;
    int32_t counter_slot = 0x7fffffff;
    int inc_idx = -1;
    bool inc_use_src2 = false;
    bool bound_ok = false;

    LoopCondDiamond diamonds[16];
    int diamond_count = detect_loop_diamonds(c, start, end, -1, skip_mask, diamonds, 16);

    /* Find label positions up front */
    if (cfg_build(c)) {
        ZeroCCCFG *cfg = &c->ir.cfg;
        for (int b = 0; b < cfg->block_count && !has_mid_body_cond; b++) {
            ZeroCCBlock *blk = &cfg->blocks[b];
            if (blk->end <= (size_t)start) continue;
            if (blk->start > (size_t)end) break;
            int last = (int)blk->end - 1;
            if (last < start || last > end) continue;
            if (skip_mask[last - start]) continue;
            Instr *t = ir_get(c, last);
            if (!t) continue;
            if (last == end) {
                int op = (int)t->op;
                if (op == OP_JE || op == OP_JNE || op == OP_JL ||
                    op == OP_JLE || op == OP_JG || op == OP_JCOND) {
                    if (test_idx < 0) test_idx = last;
                }
                continue;
            }
            int op = (int)t->op;
            if (!(op == OP_JE || op == OP_JNE || op == OP_JL ||
                  op == OP_JLE || op == OP_JG || op == OP_JCOND)) {
                continue;
            }
            /* Sprint 1400: LICM emits hoisted invariants before the
             * header label, so the header block may start before the
             * loop start; its exiting conditional is still the test. */
            if ((int)blk->start <= start && start < (int)blk->end) {
                int lid = (int)t->label_idx;
                int target_pos = -1;
                int ic = (int)ir_get_count(c);
                for (int k = 0; k < ic; k++) {
                    Instr *l = ir_get(c, k);
                    if (l && l->op == OP_LABEL && (int)l->label_idx == lid) {
                        target_pos = k;
                        break;
                    }
                }
                if (target_pos >= 0 && (target_pos < start || target_pos > end)) {
                    if (test_idx < 0 && target_pos > end) test_idx = last;
                    continue;
                }
            }
            bool is_diamond_branch = false;
            for (int d = 0; d < diamond_count; d++) {
                if (last == diamonds[d].je_idx || (diamonds[d].jmp_idx >= 0 && last == diamonds[d].jmp_idx)) {
                    is_diamond_branch = true;
                    break;
                }
            }
            if (is_diamond_branch) continue;

            has_mid_body_cond = true;
        }
    } else {
        has_mid_body_cond = true;
    }

    /* Also scan instructions explicitly for any non-skipped mid-body conditional branch */
    for (int idx = start + 1; idx < end && !has_mid_body_cond; idx++) {
        if (idx == test_idx || skip_mask[idx - start]) continue;
        const Instr *ins = ir_get(c, idx);
        if (!ins) continue;
        if (ins->op == OP_JE || ins->op == OP_JNE || ins->op == OP_JL ||
            ins->op == OP_JLE || ins->op == OP_JG || ins->op == OP_JCOND) {
            bool is_diamond_branch = false;
            for (int d = 0; d < diamond_count; d++) {
                if (idx == diamonds[d].je_idx) {
                    is_diamond_branch = true;
                    break;
                }
            }
            if (!is_diamond_branch) {
                has_mid_body_cond = true;
            }
        }
    }

    if (!has_mid_body_cond && test_idx > start) {
        vinfo->has_cond_select = (diamond_count > 0);
        vinfo->cond_diamond_count = diamond_count;
        Instr *test_ins = ir_get(c, test_idx);
        int flag = (int)test_ins->temp_src1;
        for (int k = test_idx - 1; k > start && condset_idx < 0; k--) {
            if (skip_mask[k - start]) continue;
            Instr *cs = ir_get(c, k);
            if (cs && cs->op == OP_COND_SET && (int)cs->temp_dest == flag) condset_idx = k;
        }
        int hi = (condset_idx >= 0) ? condset_idx : test_idx;
        for (int k = hi - 1; k > start; k--) {
            if (skip_mask[k - start]) continue;
            Instr *cm = ir_get(c, k);
            if (cm && cm->op == OP_CMP) { cmp_idx = k; break; }
        }
        /* Sprint 1410: rotated runtime-bound loop form. */
        bool rotated_test = test_idx == end && test_ins->op == OP_JNE &&
                            ir_get(c, start) && ir_get(c, start)->op == OP_LABEL &&
                            test_ins->label_idx == ir_get(c, start)->label_idx;
        if (cmp_idx >= 0 && condset_idx >= 0 &&
            (test_ins->op == OP_JE || rotated_test)) {
            Instr *cm = ir_get(c, cmp_idx);
            Instr *cs = ir_get(c, condset_idx);
            uint32_t o1 = cm->temp_src1;
            uint32_t o2 = cm->temp_src2;
            int64_t cval1 = 0, cval2 = 0;
            int def_o1 = -1, def_o2 = -1;
            bool ok1 = (o1 != TEMP_NONE && resolve_const_at(c, cmp_idx, o1, &cval1, &def_o1));
            bool ok2 = (o2 != TEMP_NONE && resolve_const_at(c, cmp_idx, o2, &cval2, &def_o2));
            /* Sprint 1429: SEXT32 bound,j in the header is a real
             * definition; resolve_const_at traces past it to the
             * outer bound constant. Refuse the constant reading. */
            bool ext_redef1 = false, ext_redef2 = false;
            for (int k = start; k < cmp_idx; k++) {
                if (skip_mask && skip_mask[k - start]) continue;
                const Instr *ins = ir_get(c, k);
                if (!ins || (ins->op != OP_SEXT8 && ins->op != OP_SEXT16 &&
                             ins->op != OP_SEXT32 && ins->op != OP_ZEXT8 &&
                             ins->op != OP_ZEXT16 && ins->op != OP_ZEXT32))
                    continue;
                if (ins->temp_dest == o1 && ins->temp_src1 != TEMP_NONE &&
                    ins->temp_src1 != o1) ext_redef1 = true;
                if (ins->temp_dest == o2 && ins->temp_src1 != TEMP_NONE &&
                    ins->temp_src1 != o2) ext_redef2 = true;
            }
            bool c1 = ok1 && !ext_redef1 && (def_o1 >= start || !temp_redefined_in_span(c, start, end, skip_mask, o1));
            bool c2 = ok2 && !ext_redef2 && (def_o2 >= start || !temp_redefined_in_span(c, start, end, skip_mask, o2));
            bool has_sve = state->comp && state->comp->tgt.has_sve && (state->target_isa == ISA_AARCH64);
            bool has_rvv = state->comp && state->comp->tgt.has_rvv && (state->target_isa == ISA_RISCV64 || state->target_isa == ISA_RISCV32);
            bool target_supports_scalable = has_rvv || has_sve;
            if (c1 != c2 && !rotated_test) {
                int64_t bound = c1 ? cval1 : cval2;
                uint32_t ctr_t = c1 ? o2 : o1;
                int64_t trip = -1;
                if (!c1 && c2) {
                    if (cs->cond == CC_LT) trip = bound;
                    else if (cs->cond == CC_LE) trip = bound + 1;
                } else {
                    if (cs->cond == CC_GT) trip = bound;
                    else if (cs->cond == CC_GE) trip = bound + 1;
                }
                /* Identify stack-slot counter (Case 1) or register counter (Case 2) */
                int def_ctr = find_def_backward_in_loop(c, start, cmp_idx, skip_mask, ctr_t);
                if (def_ctr >= start) {
                    const Instr *ld = ir_get(c, def_ctr);
                    if (ld && ld->op == OP_MOV && ld->temp_src1 == TEMP_NONE && ld->imm < 0) {
                        counter_slot = ld->imm;
                        loop_var = (int)ctr_t;
                    }
                } else if (zc_temp_is_user(ctr_t)) {
                    counter_slot = 0x7fffffff;
                    loop_var = (int)ctr_t;
                }
                /* If counter has an unambiguous constant init right before header, adjust trip */
                int64_t init = 0;
                bool known_zero_init = false;
                if (counter_slot != 0x7fffffff && trip > 0) {
                    for (int k = start - 1; k >= 0; k--) {
                        const Instr *p = ir_get(c, k);
                        if (!p || p->op == OP_NOP || p->op == OP_DEAD) continue;
                        if (p->op == OP_LABEL || p->op == OP_JMP || p->op == OP_JE ||
                            p->op == OP_JNE || p->op == OP_JL || p->op == OP_JLE ||
                            p->op == OP_JG || p->op == OP_JCOND || p->op == OP_CALL ||
                            p->op == OP_CALL_INDIRECT) {
                            break;
                        }
                        if (p->op == OP_MOV_MEM && p->imm == counter_slot) {
                            int64_t init_v = 0;
                            if (resolve_const(c, k, p->temp_src1, &init_v)) {
                                if (init_v < 0) trip = -1;
                                else { init = init_v; trip -= init_v; known_zero_init = init_v == 0; }
                            }
                            break;
                        }
                    }
                }
                if (!nested && known_zero_init && !c1 && cs->cond == CC_LT && !cm->cond)
                    byte_idiom_trip = trip;
                if (trip > 0) vinfo->known_trip = trip;
                bool is_red = false;
                int red_arr_load = -1, red_ld = -1, red_st = -1, red_ar = -1;
                int32_t r_slot = 0x7fffffff;
                int r_temp = -1, r_op = 0;
                bool r_fp = false, r_dbl = false;
                if (detect_loop_reduction(c, start, end, skip_mask, loop_var, counter_slot,
                                          &red_arr_load, &red_ld, &red_st, &red_ar,
                                          &r_slot, &r_temp, &r_op, &r_fp, &r_dbl, has_rvv ? 2 : 1)) {
                    is_red = true;
                    vinfo->is_reduction = true;
                    vinfo->reduction_op = r_op;
                    vinfo->reduction_slot = r_slot;
                    vinfo->reduction_temp = r_temp;
                    vinfo->red_load_idx = red_ld;
                    vinfo->red_store_idx = red_st;
                    vinfo->red_arith_idx = red_ar;
                    vinfo->is_reduction_fp = r_fp;
                    has_double = r_dbl;
                    has_fp = r_fp;
                }

                int scalable_esz = compute_esz;
                if (target_supports_scalable && trip > 0 && !zc_sve_short_trip(has_sve, trip, scalable_esz) &&
                    zc_scalable_cheap_trip_ok(opt_get_level() == OPT_LEVEL_O2, trip, scalable_esz)) {
                    bound_ok = true;
                    vinfo->is_scalable = true;
                    vinfo->is_rvv = has_rvv;
                    vinfo->is_sve = has_sve;
                    vinfo->needs_peel = false;
                    vinfo->v_bound = bound;
                    vinfo->test_instr_idx = test_idx;
                    vinfo->cmp_instr_idx = cmp_idx;
                    vinfo->bound_is_src2 = (!c1 && c2);
                    vinfo->bound_inclusive = (cs->cond == CC_LE || cs->cond == CC_GE);
                    vinfo->bound_temp = TEMP_NONE;
                } else {
                    bool has_avx = state->comp && state->comp->tgt.has_avx && (state->target_isa == ISA_X86_64);
                    bool has_avx2 = state->comp && state->comp->tgt.has_avx2 && (state->target_isa == ISA_X86_64);
                    bool has_avx512 = state->comp && state->comp->tgt.has_avx512f && (state->target_isa == ISA_X86_64);
                    int elem_size_pre = compute_esz;
                    int width = fp_mixed ? 2 : is_red ? (r_dbl ? 2 : 4) :
                                (has_double ? (has_avx512 ? 8 : (has_avx ? 4 : 2)) :
                                (elem_size_pre == 1 ? (has_avx2 ? 32 : 16) :
                                (elem_size_pre == 2 ? (has_avx2 ? 16 : 8) : state->vector_width)));
                    int64_t v_trip = trip;
                    bool needs_peel = false;
                    /* Sprint 624: cheap guard on 128-bit width; late
                     * emitted-width cost check decides plain loops. */
                    int cheap_width = width;
                    int w128 = 16 / (elem_size_pre ? elem_size_pre : 4);
                    if (cheap_width > w128) cheap_width = w128;
                    if (trip >= width && zc_vec_cheap_trip_ok(opt_get_level() == OPT_LEVEL_O2, trip, cheap_width)) {
                        if ((trip % width) == 0) {
                            bound_ok = true;
                            v_trip = trip;
                        } else {
                            v_trip = trip - (trip % width);
                            if (v_trip >= width && test_idx < end && ir_get(c, end) && ir_get(c, end)->op == OP_JMP) {
                                bound_ok = true;
                                needs_peel = true;
                            }
                        }
                    }
                    if (bound_ok) {
                        int64_t v_bound = 0;
                        bool bound_is_src2 = (!c1 && c2);
                        if (bound_is_src2) {
                            if (cs->cond == CC_LT) v_bound = init + v_trip;
                            else if (cs->cond == CC_LE) v_bound = init + v_trip - 1;
                        } else {
                            if (cs->cond == CC_GT) v_bound = init + v_trip;
                            else if (cs->cond == CC_GE) v_bound = init + v_trip - 1;
                        }
                        vinfo->needs_peel = needs_peel;
                        vinfo->v_bound = v_bound;
                        vinfo->test_instr_idx = test_idx;
                        vinfo->cmp_instr_idx = cmp_idx;
                        vinfo->bound_is_src2 = bound_is_src2;
                    }
                }
            } else if (!c1 && !c2 && !target_supports_scalable &&
                       (rotated_test ||
                        (test_idx < end && ir_get(c, end) && ir_get(c, end)->op == OP_JMP))) {
                /* Sprint 597: runtime trip count, fixed-width SIMD. */
                int32_t slot1 = 0x7fffffff, slot2 = 0x7fffffff;
                bool o1_inv = is_temp_or_slot_invariant_bound(c, start, end, cmp_idx, skip_mask, o1, &slot1);
                bool o2_inv = is_temp_or_slot_invariant_bound(c, start, end, cmp_idx, skip_mask, o2, &slot2);
                uint32_t ctr_t = TEMP_NONE, bound_t = TEMP_NONE;
                bool b_src2 = false;
                bool rt_le = false;
                if (!o1_inv && o2_inv && (cs->cond == CC_LT || cs->cond == CC_LE)) {
                    ctr_t = o1; bound_t = o2; b_src2 = true; rt_le = (cs->cond == CC_LE);
                } else if (o1_inv && !o2_inv && (cs->cond == CC_GT || cs->cond == CC_GE)) {
                    ctr_t = o2; bound_t = o1; b_src2 = false; rt_le = (cs->cond == CC_GE);
                }
                if (ctr_t != TEMP_NONE) {
                    int def_ctr = find_def_backward_in_loop(c, start, cmp_idx, skip_mask, ctr_t);
                    int32_t cslot = 0x7fffffff;
                    if (def_ctr >= start) {
                        const Instr *ld = ir_get(c, def_ctr);
                        if (ld && ld->op == OP_MOV && ld->temp_src1 == TEMP_NONE && ld->imm < 0) cslot = ld->imm;
                    }
                    /* Sprint 597: nonnegative constant counter init. */
                    bool init_ok = false;
                    int64_t init_val = 0;
                    if (rotated_test) {
                        /* Sprint 1410 rotated form: register temps only. */
                        bool shape_ok = cslot == 0x7fffffff &&
                            !temp_redefined_in_span(c, start, end, skip_mask, bound_t);
                        int head_label = (int)ir_get(c, start)->label_idx;
                        int ic = (int)ir_get_count(c);
                        for (int k = 0; shape_ok && k < ic; k++) {
                            if (k == test_idx) continue;
                            const Instr *j = ir_get(c, k);
                            if (j && (j->op == OP_JMP || j->op == OP_JE ||
                                      j->op == OP_JNE || j->op == OP_JL ||
                                      j->op == OP_JLE || j->op == OP_JG ||
                                      j->op == OP_JCOND) &&
                                (int)j->label_idx == head_label)
                                shape_ok = false;
                        }
                        for (int k = start - 1; shape_ok && k >= 0 && k >= start - 32; k--) {
                            const Instr *pp = ir_get(c, k);
                            if (!pp || pp->op == OP_NOP || pp->op == OP_DEAD) continue;
                            if (pp->temp_dest == ctr_t) {
                                init_ok = pp->op == OP_MOV_IMM &&
                                          pp->imm64 >= 0 && pp->imm64 <= 1048576;
                                init_val = init_ok ? pp->imm64 : 0;
                                break;
                            }
                            if (pp->op == OP_CALL || pp->op == OP_CALL_INDIRECT ||
                                pp->op == OP_RET || pp->op == OP_JMP ||
                                (ir_op_flags(pp->op) & IR_OPF_MEM_WRITE))
                                break;
                        }
                        if (!shape_ok) init_ok = false;
                    } else if (cslot != 0x7fffffff) {
                        for (int k = start - 1; k >= 0; k--) {
                            const Instr *pp = ir_get(c, k);
                            if (!pp || pp->op == OP_NOP || pp->op == OP_DEAD) continue;
                            if (pp->op == OP_LABEL || pp->op == OP_JMP || pp->op == OP_JE ||
                                pp->op == OP_JNE || pp->op == OP_JL || pp->op == OP_JLE ||
                                pp->op == OP_JG || pp->op == OP_JCOND || pp->op == OP_CALL ||
                                pp->op == OP_CALL_INDIRECT) break;
                            if (pp->op == OP_MOV_MEM && pp->imm == cslot) {
                                int64_t iv = -1;
                                init_ok = resolve_const(c, k, pp->temp_src1, &iv) && iv >= 0 && iv <= 1048576;
                                init_val = init_ok ? iv : 0;
                                break;
                            }
                        }
                    }
                    if (init_ok) {
                        bool is_red_rt = false;
                        bool r_dbl_rt = false;
                        {
                            int rl = -1, rld = -1, rst = -1, rar = -1;
                            int32_t rslot = 0x7fffffff;
                            int rtemp = -1, rop = 0;
                            bool rfp = false, rdbl = false;
                            if (detect_loop_reduction(c, start, end, skip_mask, (int)ctr_t, cslot,
                                                      &rl, &rld, &rst, &rar,
                                                      &rslot, &rtemp, &rop, &rfp, &rdbl, 1)) {
                                is_red_rt = true;
                                r_dbl_rt = rdbl;
                                vinfo->is_reduction = true;
                                vinfo->reduction_op = rop;
                                vinfo->reduction_slot = rslot;
                                vinfo->reduction_temp = rtemp;
                                vinfo->red_load_idx = rld;
                                vinfo->red_store_idx = rst;
                                vinfo->red_arith_idx = rar;
                                vinfo->is_reduction_fp = rfp;
                                has_double = rdbl;
                                has_fp = rfp;
                            }
                        }
                        bool has_avx = state->comp && state->comp->tgt.has_avx && (state->target_isa == ISA_X86_64);
                        bool has_avx2 = state->comp && state->comp->tgt.has_avx2 && (state->target_isa == ISA_X86_64);
                        bool has_avx512 = state->comp && state->comp->tgt.has_avx512f && (state->target_isa == ISA_X86_64);
                        int esz = compute_esz;
                        int width = fp_mixed ? 2 : is_red_rt ? (r_dbl_rt ? 2 : 4) :
                                    has_double ? (has_avx512 ? 8 : (has_avx ? 4 : 2)) :
                                    esz == 1 ? (has_avx2 ? 32 : 16) :
                                    esz == 2 ? (has_avx2 ? 16 : 8) : state->vector_width;
                        if (rotated_test && is_red_rt) {
                            /* Rotated reductions keep refusing: the
                             * transform's reduction exit wiring assumes
                             * a header test. */
                            vinfo->is_reduction = false;
                            vinfo->red_load_idx = -1;
                            vinfo->red_store_idx = -1;
                            vinfo->red_arith_idx = -1;
                        } else {
                        counter_slot = cslot;
                        loop_var = (int)ctr_t;
                        bound_ok = true;
                        vinfo->needs_peel = true;
                        vinfo->rt_bound = true;
                        vinfo->rt_rotated = rotated_test;
                        vinfo->rt_bound_temp = bound_t;
                        vinfo->bound_slot = b_src2 ? slot2 : slot1;
                        vinfo->rt_width = width;
                        vinfo->rt_init = init_val;
                        vinfo->rt_le = rt_le;
                        vinfo->test_instr_idx = test_idx;
                        vinfo->cmp_instr_idx = cmp_idx;
                        vinfo->bound_is_src2 = b_src2;
                        }
                    }
                }
            } else if (!c1 && !c2 && target_supports_scalable && !rotated_test) {
                int32_t slot1 = 0x7fffffff, slot2 = 0x7fffffff;
                bool o1_inv = is_temp_or_slot_invariant_bound(c, start, end, cmp_idx, skip_mask, o1, &slot1);
                bool o2_inv = is_temp_or_slot_invariant_bound(c, start, end, cmp_idx, skip_mask, o2, &slot2);
                if (!o1_inv && o2_inv && (cs->cond == CC_LT || cs->cond == CC_LE)) {
                    uint32_t ctr_t = o1;
                    uint32_t bound_t = o2;
                    int def_ctr = find_def_backward_in_loop(c, start, cmp_idx, skip_mask, ctr_t);
                    if (def_ctr >= start) {
                        const Instr *ld = ir_get(c, def_ctr);
                        if (ld && ld->op == OP_MOV && ld->temp_src1 == TEMP_NONE && ld->imm < 0) {
                            counter_slot = ld->imm;
                            loop_var = (int)ctr_t;
                        }
                    } else if (zc_temp_is_user(ctr_t)) {
                        counter_slot = 0x7fffffff;
                        loop_var = (int)ctr_t;
                    }
                    if (loop_var >= 0) {
                        bound_ok = true;
                        vinfo->is_scalable = true;
                        vinfo->is_rvv = has_rvv;
                        vinfo->is_sve = has_sve;
                        vinfo->needs_peel = false;
                        vinfo->bound_temp = bound_t;
                        vinfo->bound_slot = slot2;
                        vinfo->test_instr_idx = test_idx;
                        vinfo->cmp_instr_idx = cmp_idx;
                        vinfo->bound_is_src2 = true;
                        vinfo->bound_inclusive = (cs->cond == CC_LE);
                    }
                } else if (o1_inv && !o2_inv && (cs->cond == CC_GT || cs->cond == CC_GE)) {
                    uint32_t ctr_t = o2;
                    uint32_t bound_t = o1;
                    int def_ctr = find_def_backward_in_loop(c, start, cmp_idx, skip_mask, ctr_t);
                    if (def_ctr >= start) {
                        const Instr *ld = ir_get(c, def_ctr);
                        if (ld && ld->op == OP_MOV && ld->temp_src1 == TEMP_NONE && ld->imm < 0) {
                            counter_slot = ld->imm;
                            loop_var = (int)ctr_t;
                        }
                    } else if (zc_temp_is_user(ctr_t)) {
                        counter_slot = 0x7fffffff;
                        loop_var = (int)ctr_t;
                    }
                    if (loop_var >= 0) {
                        bound_ok = true;
                        vinfo->is_scalable = true;
                        vinfo->is_rvv = has_rvv;
                        vinfo->is_sve = has_sve;
                        vinfo->needs_peel = false;
                        vinfo->bound_temp = bound_t;
                        vinfo->bound_slot = slot1;
                        vinfo->test_instr_idx = test_idx;
                        vinfo->cmp_instr_idx = cmp_idx;
                        vinfo->bound_is_src2 = false;
                        vinfo->bound_inclusive = (cs->cond == CC_GE);
                    }
                }
            }
        }
    }

    /* Sprint 1418: scalable runtime-bound reduction detection. */
    if (bound_ok && vinfo->is_scalable && vinfo->is_rvv && !vinfo->is_reduction && loop_var >= 0)
        vec_detect_scalable_reduction(c, vinfo, start, end, skip_mask, loop_var,
                                      counter_slot, &has_fp, &has_double);

    if (has_mid_body_cond || !bound_ok || loop_var < 0) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: mid-body condition, unsupported bound or no loop variable");
        return;
    }

    /* Locate and validate the loop counter increment instruction */
    if (counter_slot != 0x7fffffff) {
        int store_slot_idx = -1;
        int store_slot_count = 0;
        for (int k = start; k <= end; k++) {
            if (skip_mask[k - start]) continue;
            const Instr *ins = ir_get(c, k);
            if (ins && ins->op == OP_MOV_MEM && ins->imm == counter_slot) {
                store_slot_idx = k;
                store_slot_count++;
            }
        }
        if (store_slot_count == 1 && store_slot_idx > test_idx) {
            const Instr *st = ir_get(c, store_slot_idx);
            int def_inc = find_def_backward_in_loop(c, start, store_slot_idx, skip_mask, st->temp_src1);
            if (def_inc > test_idx) {
                const Instr *di = ir_get(c, def_inc);
                if (di->op == OP_INC && trace_temp_to_slot_load(c, start, def_inc, skip_mask, di->temp_dest, counter_slot)) {
                    inc_idx = def_inc;
                    inc_use_src2 = false;
                } else if (di->op == OP_ADD_IMM && di->imm == 1) {
                    uint32_t sop = (di->temp_src1 != TEMP_NONE) ? di->temp_src1 : di->temp_dest;
                    if (trace_temp_to_slot_load(c, start, def_inc, skip_mask, sop, counter_slot)) {
                        inc_idx = def_inc;
                        inc_use_src2 = false;
                    }
                } else if (di->op == OP_ADD) {
                    int64_t cv = 0;
                    if (resolve_const(c, def_inc, di->temp_src2, &cv) && cv == 1 &&
                        trace_temp_to_slot_load(c, start, def_inc, skip_mask, di->temp_src1, counter_slot)) {
                        inc_idx = def_inc;
                        inc_use_src2 = false;
                    } else if (resolve_const(c, def_inc, di->temp_src1, &cv) && cv == 1 &&
                               trace_temp_to_slot_load(c, start, def_inc, skip_mask, di->temp_src2, counter_slot)) {
                        inc_idx = def_inc;
                        inc_use_src2 = true;
                    }
                }
            }
        }
    } else {
        /* Register counter (Case 2): unique in-loop step of +1 writing loop_var */
        for (int k = start; k <= end; k++) {
            if (skip_mask[k - start]) continue;
            const Instr *ins = ir_get(c, k);
            if (!ins) continue;
            if (ins->op == OP_INC && (int)ins->temp_dest == loop_var) {
                inc_idx = k; inc_use_src2 = false;
            } else if (ins->op == OP_ADD_IMM && (int)ins->temp_dest == loop_var && ins->imm == 1) {
                inc_idx = k; inc_use_src2 = false;
            } else if (ins->op == OP_ADD && (int)ins->temp_dest == loop_var) {
                int64_t cv = 0;
                if ((int)ins->temp_src1 == loop_var && resolve_const(c, k, ins->temp_src2, &cv) && cv == 1) {
                    inc_idx = k; inc_use_src2 = false;
                } else if ((int)ins->temp_src2 == loop_var && resolve_const(c, k, ins->temp_src1, &cv) && cv == 1) {
                    inc_idx = k; inc_use_src2 = true;
                }
            }
        }
    }

    if (inc_idx < 0) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: no induction increment");
        return;
    }

    /* Single-load loops (Sprint 603) and zero-load store-constant
     * loops (Sprint 616) are admitted; the chain check below proves
     * the stored value. */
    if (!vinfo->is_reduction && (store_count < 1 || (load_count < 1 && !is_store_const))) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: too few loads or stores");
        return;
    }

    int elem_size = compute_esz;
    /* Sprint 1410: fixed-width byte multiply has no vector op and
     * miscompiled under a scalar opcode; refuse (scalable/mixed ok). */
    if (elem_size == 1 && !mixed_width && !vinfo->is_scalable) {
        for (int i = start; i <= end; i++) {
            if (skip_mask[i - start]) continue;
            const Instr *d = ir_get(c, i);
            if (d && d->op == OP_MUL) {
                if (skip_mask != skip_buf) free(skip_mask);
                ZC_VEC_REFUSE("analysis: fixed-width byte multiply has no vector op");
                return;
            }
        }
    }
    /* Sprint 619/657 integer div/mod: RVV any 32-bit chain div/mod;
     * fixed-width div/mod by nonzero 32-bit constant via magic
     * division, pinned 128 bits, at most VEC_MAX_SPLATS divisors. */
    if (int_divmod_count > 0) {
        bool divmod_ok = !vinfo->is_reduction && elem_size == 4 && !has_fp;
        if (divmod_ok && mixed_width && vinfo->is_scalable) divmod_ok = false;
        uint64_t general_keys[VEC_MAX_SPLATS];
        int general_n = 0;
        for (int i = start; i <= end && divmod_ok; i++) {
            if (skip_mask[i - start]) continue;
            const Instr *d = ir_get(c, i);
            if (!d || (d->op != OP_DIV && d->op != OP_MOD)) continue;
            bool uns = (d->width == 12);
            if (d->width != 4 && !uns) { divmod_ok = false; break; }
            if (vinfo->is_scalable) {
                if (!vinfo->is_rvv) divmod_ok = false;
                continue;
            }
            int64_t cv = 0;
            if (!resolve_const(c, i, d->temp_src2, &cv)) { divmod_ok = false; break; }
            uint32_t d32 = (uint32_t)cv;
            if (d32 == 0) { divmod_ok = false; break; }
            if (d32 == 1) continue;
            if (d->op == OP_MOD && uns && (d32 & (d32 - 1)) == 0) continue;
            vinfo->has_general_divmod = true;
            uint64_t key = (uint64_t)d32 | ((uint64_t)d->width << 32);
            bool dup = false;
            for (int z = 0; z < general_n; z++) if (general_keys[z] == key) dup = true;
            if (!dup) {
                if (general_n >= VEC_MAX_SPLATS) { divmod_ok = false; break; }
                general_keys[general_n++] = key;
            }
        }
        if (!divmod_ok) {
            if (skip_mask != skip_buf) free(skip_mask);
            ZC_VEC_REFUSE("analysis: integer div/mod shape not admitted");
            return;
        }
        vc.allow_divmod = true;
    }
    /* Sprint 619/646: mixed narrow-store remainder clones rename temps. */
    (void)has_narrow_store;
    /* Sprint 680/693: RISC-V FP mixes need explicit Zvfhmin. */
    if (fp_mixed && (state->target_isa == ISA_RISCV64 || state->target_isa == ISA_RISCV32)) {
        bool zvfhmin = state->comp && state->comp->tgt.has_zvfhmin && state->target_isa == ISA_RISCV64;
        if (!zvfhmin) {
            if (skip_mask != skip_buf) free(skip_mask);
            ZC_VEC_REFUSE("analysis: FP mix needs Zvfhmin on RISC-V");
            return;
        }
    } else if (fp_mixed && vinfo->is_scalable) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: FP mixed widths on scalable path");
        return;
    }
    if (fp_mixed && (vinfo->is_reduction || diamond_count > 0)) {
        if (skip_mask != skip_buf) free(skip_mask);
        ZC_VEC_REFUSE("analysis: FP mix reduction/diamond");
        return;
    }
    bool strides_ok = true;
    bool has_indexed_store = false;
    unsigned gather_cls = 0, store_cls = 0;  /* TBAA class bitmasks of gathers / stores */
    /* Sprint 603 single-load overlap check inputs */
    int sl_load_pos = -1;
    uint32_t sl_load_addrs[64];
    int sl_load_poss[64];
    uint8_t sl_load_groups[64];
    uint8_t sl_load_esz[64];
    int sl_load_n = 0;
    uint32_t sl_store_addr[64];
    uint32_t sl_store_val[64];
    int sl_store_pos[64];
    uint8_t sl_store_group[64];
    uint8_t sl_store_esz[64];
    int sl_store_n = 0;
    bool chains_ok = true;
    vc.saw_neg = false;
    /* Sprint 1429: FP splats fixed-width+RVV; mixed/reduction fixed only. */
    bool runtime_splat_ok = (!mixed_width || !vinfo->is_scalable) &&
                            (!vinfo->is_reduction || !vinfo->is_scalable) &&
                            (has_fp ? ((!vinfo->is_scalable || vinfo->is_rvv) &&
                                       (elem_size == 4 || elem_size == 8))
                                    : elem_size <= 4);
    vc.allow_fp_runtime_splat = (runtime_splat_ok && has_fp) ? (vinfo->is_scalable ? 1 : 2) : 0;
    vc.body_end = end;
    vc.elem_size = elem_size;
    vc.saw_runtime_splat = false;
    bool all_aligned = true;
    bool any_aligned_checked = false;

    for (int i = start; i <= end && (strides_ok || chains_ok); i++) {
        if (skip_mask[i - start]) continue;
        Instr *a = ir_get(c, i);
        if (!a) continue;
        if (vinfo->is_reduction && (i == vinfo->red_load_idx || i == vinfo->red_store_idx)) {
            continue;
        }
        bool is_load = (a->op == OP_LOAD_BYTE || a->op == OP_LOAD_16 ||
                        a->op == OP_LOAD_32 || a->op == OP_FLOAD ||
                        a->op == OP_VLOADSS || a->op == OP_VLOADSD);
        bool is_store = (a->op == OP_STORE_BYTE || a->op == OP_STORE_16 || a->op == OP_STORE_32);
        bool is_storef = (a->op == OP_FSTORE || a->op == OP_VSTORESS || a->op == OP_VSTORESD);
        if (!is_load && !is_store && !is_storef) continue;
        /* Sprint 1418: FP runtime-splat slot load, not an array access. */
        if (is_load && vc.allow_fp_runtime_splat &&
            (a->op == OP_VLOADSS || a->op == OP_VLOADSD || a->op == OP_FLOAD) &&
            vec_runtime_splat_leaf(c, start, end, i + 1, skip_mask, a->temp_dest,
                                   elem_size, vc.allow_fp_runtime_splat, NULL, NULL, NULL)) {
            vc.saw_runtime_splat = true;
            continue;
        }

        uint32_t addr = is_store ? a->temp_src2 : a->temp_src1;
        uint32_t val  = is_store ? a->temp_src1 : a->temp_src2;
        /* Sprint 619: a mixed-width access strides in its own elements. */
        int access_esz = (a->op == OP_LOAD_BYTE || a->op == OP_STORE_BYTE) ? 1 :
                         (a->op == OP_LOAD_16 || a->op == OP_STORE_16) ? 2 :
                         (a->op == OP_VLOADSS || a->op == OP_VSTORESS) ? 4 : elem_size;
        if (is_load && sl_load_pos < 0) {
            sl_load_pos = i;
        }
        if (is_load && sl_load_n < 64) {
            sl_load_addrs[sl_load_n] = addr;
            sl_load_poss[sl_load_n] = i;
            sl_load_groups[sl_load_n] = a->alias_group;
            sl_load_esz[sl_load_n] = (uint8_t)access_esz;
            sl_load_n++;
        }
        if ((is_store || is_storef) && sl_store_n < 64) {
            sl_store_addr[sl_store_n] = addr;
            sl_store_val[sl_store_n] = val;
            sl_store_pos[sl_store_n] = i;
            sl_store_group[sl_store_n] = a->alias_group;
            sl_store_esz[sl_store_n] = (uint8_t)access_esz;
            sl_store_n++;
        }
        int scale = 0;
        int32_t base_off = 0;
        bool have_base = false;
        int cls = classify_addr_temp(c, start, end, i, skip_mask, addr,
                                     loop_var, counter_slot, 0, &scale,
                                     &base_off, &have_base);
        if (cls == 2) {
            /* Sprint 646: indexed 32-bit accesses may gather/scatter in
             * a mixed loop; indexed narrow accesses have no widening
             * gather / narrowing scatter lowering and stay refused. */
            if (mixed_width && access_esz < elem_size) { strides_ok = false; continue; }
            int bt2 = -1, it2 = -1, sc2 = 0;  /* unmapped idx temp would degrade to contiguous access: refuse instead */
            get_indexed_info(c, start, end, i, skip_mask, addr, loop_var, counter_slot, &bt2, &it2, &sc2);
            if (scale <= 0 || (scale % elem_size) != 0 || it2 < 0 || it2 >= 65536 ||
                !value_is_vec_chain(c, start, i, skip_mask, (uint32_t)it2, 0, &vc)) { strides_ok = false; continue; }
            vinfo->has_indexed_access = true;
            if (is_store || is_storef) has_indexed_store = true;
            if (is_load) gather_cls |= 1u << zero_cc_tbaa_class_from_op(a->op);
        } else if (cls != 1 || scale <= 0 || (scale % access_esz) != 0) {
            ZC_VEC_REFUSE("analysis: access not unit-stride");
            strides_ok = false;
            continue;
        }
        if (is_store || is_storef) store_cls |= 1u << zero_cc_tbaa_class_from_op(a->op);
        if (cls == 1 && scale > access_esz) {
            vinfo->has_strided_access = true;
        }
        if (cls == 1 && have_base) {
            any_aligned_checked = true;
            if (((-base_off) & 15) != 0) all_aligned = false;
        } else {
            all_aligned = false;
        }
        if (!vinfo->is_reduction && (is_store || is_storef)) {
            /* Sprint 616: constant splats also feed diamond arithmetic
             * and compares; collect_splat_defs gathers store/cmp-fed
             * constants and the transform materializes before the loop. */
            vc.allow_const_splat = true; /* Sprint 646: scalable splats materialize in-loop */
            vc.allow_runtime_splat = runtime_splat_ok;
            bool chain_ok_here = value_is_vec_chain(c, start, i, skip_mask, val, 0, &vc);
            vc.allow_const_splat = false;
            vc.allow_runtime_splat = false;
            if (!chain_ok_here) chains_ok = false;
        }
    }

    /* Each arm: load-fed chain or proven zero; constant-only
     * arms stay scalar (unmapped arm would read the zero vector). */
    vc.allow_const_splat = true; /* Sprint 646: scalable splats materialize in-loop */
    vc.allow_runtime_splat = runtime_splat_ok;
    /* Sprint 1490 (Joint 14): strict IEEE-754 forbids FP reduction reassociation. */
    if (vinfo->is_reduction && vinfo->is_reduction_fp) {
        ZC_VEC_REFUSE("analysis: strict IEEE-754 forbids FP reduction reassociation"); return;
    }
    /* Sprint 1429: exactly one reduction operand is a load-fed chain. */
    if (vinfo->is_reduction && chains_ok && vinfo->red_arith_idx >= 0) {
        const Instr *ra = ir_get(c, vinfo->red_arith_idx);
        int fed = 0;
        for (int oi = 0; oi < 2; oi++) {
            uint32_t src = oi ? ra->temp_src2 : ra->temp_src1;
            /* Trace out the accumulator load first. */
            uint32_t cur = src; int at = vinfo->red_arith_idx; bool is_acc = false;
            for (int step = 0; step < 8 && cur != TEMP_NONE; step++) {
                int dd = find_def_backward_in_loop(c, start, at, skip_mask, cur);
                if (dd < 0) break;
                if (dd == vinfo->red_load_idx) { is_acc = true; break; }
                const Instr *di = ir_get(c, dd);
                if (!di || (di->op != OP_MOV_REG && di->op != OP_FMOV && di->op != OP_SEXT32 &&
                            di->op != OP_ZEXT32 && di->op != OP_CVTSS2SD && di->op != OP_CVTSD2SS)) break;
                cur = di->temp_src1 != TEMP_NONE ? di->temp_src1 : di->temp_dest;
                at = dd;
            }
            if (is_acc) continue;
            vc.saw_load = false;
            if (value_is_vec_chain(c, start, vinfo->red_arith_idx, skip_mask,
                                   src, 0, &vc) && vc.saw_load) fed++;
        }
        if (fed != 1) chains_ok = false;
    }
    if (diamond_count > 0 && load_count == 0) chains_ok = false;
    for (int dd = 0; dd < diamond_count && chains_ok; dd++) {
        LoopCondDiamond *dm = &diamonds[dd];
        int arm_val[2] = { dm->then_val, dm->else_val };
        int arm_pos[2] = { dm->then_end + 1,
                           (dm->else_end >= 0) ? dm->else_end + 1 : -1 };
        for (int ai = 0; ai < 2; ai++) {
            if (arm_val[ai] < 0 || arm_pos[ai] < 0) continue; /* single-arm: else is the old value */
            int64_t cv = 0; int dk = -1;
            if (resolve_const_at(c, arm_pos[ai], (uint32_t)arm_val[ai], &cv, &dk)) {
                if (cv == 0) continue;
                chains_ok = false; /* pure-constant arm: not splat-collected */
                break;
            }
            vc.saw_load = false;
            if (!value_is_vec_chain(c, start, arm_pos[ai], skip_mask,
                                    (uint32_t)arm_val[ai], 0, &vc) || !vc.saw_load) {
                chains_ok = false;
                break;
            }
        }
    }
    /* Likewise the compare operands (an unmapped one became the zero vector): loads/chains and 0 only. */
    for (int dd = 0; dd < diamond_count && chains_ok; dd++) {
        const Instr *cm = ir_get(c, diamonds[dd].cmp_idx);
        uint32_t cops[2] = { cm->temp_src1, cm->temp_src2 };
        for (int oi = 0; oi < 2; oi++) {
            int64_t cv = 0; int dk = -1;
            if (cops[oi] == TEMP_NONE) { chains_ok = false; break; }
            if (resolve_const_at(c, diamonds[dd].cmp_idx, cops[oi], &cv, &dk) && cv == 0) continue;
            if (!value_is_vec_chain(c, start, diamonds[dd].cmp_idx, skip_mask, cops[oi], 0, &vc)) {
                chains_ok = false;
                break;
            }
        }
    }
    vc.allow_const_splat = false;
    vc.allow_runtime_splat = false;
    if (vc.saw_runtime_splat) vinfo->has_runtime_splat = true;
    if (vc.saw_neg && diamond_count == 0) chains_ok = false;

    if (vec_gather_aliases_store(gather_cls, store_cls)) strides_ok = false;  /* see vec_alias.c */

    /* Sprint 603: overlapping forward loops (dst = src + 1) have
     * sequential semantics a chunk breaks. Pure copy needs proven
     * disjoint/identical bases or restrict groups; provably shifted
     * same-base stores refuse in all cases. */
    if (strides_ok && chains_ok && !vinfo->is_reduction && sl_load_pos >= 0) {
        /* Pure copy: every stored value is the load itself (through
         * register moves only). arith_count cannot say this: address
         * arithmetic counts as vec arith. */
        bool sl_pure_copy = sl_store_n > 0;
        for (int si = 0; si < sl_store_n && sl_pure_copy; si++) {
            /* Trace the stored value's definition: scalar FP arithmetic
             * is in-place (dest == load temp), so temp equality alone
             * would call scale a pure copy. */
            uint32_t v = sl_store_val[si];
            int p = sl_store_pos[si];
            bool is_copy = false;
            for (int depth = 0; depth < 8; depth++) {
                int def = find_def_backward_in_loop(c, start, p, skip_mask, v);
                if (def == sl_load_pos) { is_copy = true; break; }
                const Instr *d = (def >= 0) ? ir_get(c, def) : NULL;
                if (!d || (d->op != OP_MOV_REG && d->op != OP_FMOV) ||
                    d->temp_src1 == TEMP_NONE) break;
                v = d->temp_src1; p = def;
            }
            if (!is_copy) sl_pure_copy = false;
        }
        /* Sprint 606: shifted same-base pairs refuse at any load
         * count (stencil semantics); identical/disjoint are fine. */
        bool all_pairs_disjoint = (sl_load_n > 0 && sl_store_n > 0);
        for (int li = 0; li < sl_load_n && strides_ok; li++) {
            VecBaseId lb = vec_base_identity(c, start, end, sl_load_poss[li], skip_mask,
                                             sl_load_addrs[li], loop_var, counter_slot);
            for (int si = 0; si < sl_store_n; si++) {
                int rel;
                VecBaseId sb = { -1, 0, NULL, 0, 0, false };
                if (sl_load_groups[li] && sl_store_group[si] &&
                    sl_load_groups[li] != sl_store_group[si]) {
                    rel = 1;
                } else {
                    sb = vec_base_identity(c, start, end, sl_store_pos[si],
                                           skip_mask, sl_store_addr[si],
                                           loop_var, counter_slot);
                    rel = vec_base_relation(lb, sb);
                    /* Sprint 613: leave fixed-trip byte copies for the
                     * target-aware post-promotion loop-idiom matcher. */
                    if (sl_pure_copy && store_count == 1 && elem_size == 1 && byte_idiom_trip > 0 &&
                        ((state->target_isa != ISA_AARCH64 && state->target_isa != ISA_RISCV64) || !nested) &&
                        !vinfo->has_cond_select && !vinfo->has_strided_access && !has_indexed_store &&
                        end - start <= 64 && ir_get(c, end)->op == OP_JMP &&
                        lb.kind == 1 && sb.kind == 1 && !lb.off && !sb.off &&
                        opt_loop_idiom_byte_copy_candidate(c, lb.name, sb.name, (uint64_t)byte_idiom_trip)) {
                        if (skip_mask != skip_buf) free(skip_mask);
                        ZC_VEC_REFUSE("analysis: preserve target byte-copy loop idiom");
                        return;
                    }
                }
                if (rel != 1) all_pairs_disjoint = false;
                /* Sprint 1429: identical-base mixed-width pair
                 * (in-place widening) breaks sequential semantics
                 * under a chunk; same-size identical is fine. */
                if (rel == 3 || (sl_pure_copy && rel == 0) ||
                    (rel == 2 && sl_load_esz[li] != sl_store_esz[si])) {
                    strides_ok = false;
                    break;
                }
                /* Sprint 1410/1429: runtime-bound single pair with
                 * unknown relation gets a runtime alias guard to the
                 * scalar clone (shifted overlap breaks chunks). */
                if (rel == 0 && (vinfo->has_runtime_splat || mixed_width) &&
                    vinfo->rt_bound &&
                    !vinfo->is_scalable && !vinfo->has_strided_access &&
                    !vinfo->has_indexed_access) {
                    int lk = -1, sk2 = -1;
                    int64_t lid = 0, sid = 0, loff = 0, soff = 0;
                    /* Guard reads bound at header entry: trace a
                     * temp-only bound to its slot load for reload;
                     * header writes make the temp stale there. */
                    if (vinfo->bound_slot == 0x7fffffff) {
                        uint32_t bt = vinfo->rt_bound_temp; int bpos = vinfo->cmp_instr_idx;
                        for (int depth = 0; depth < 4; depth++) {
                            /* Direct scan: find_def skips extensions. */
                            int bd = -1; const Instr *bi = NULL;
                            for (int k = bpos - 1; k >= 0; k--) {
                                const Instr *ins = ir_get(c, k);
                                if (ins && ins->temp_dest == bt && ins->op != OP_NOP && ins->op != OP_DEAD) {
                                    bd = k; bi = ins; break;
                                }
                            }
                            if (!bi) break;
                            if (bi->op == OP_MOV && bi->temp_src1 == TEMP_NONE && bi->imm < 0) {
                                vinfo->bound_slot = bi->imm; break;
                            }
                            if (bd < start) break;
                            if ((bi->op == OP_SEXT32 || bi->op == OP_ZEXT32 || bi->op == OP_MOV_REG) &&
                                bi->temp_src1 != TEMP_NONE && bi->temp_src1 != bt) {
                                bt = bi->temp_src1; bpos = bd; continue;
                            }
                            break;
                        }
                    }
                    bool bound_hdr_write = false;
                    if (vinfo->bound_slot == 0x7fffffff) {
                        for (int k = start; k <= vinfo->cmp_instr_idx; k++) {
                            const Instr *ins = ir_get(c, k);
                            if (ins && ins->temp_dest == vinfo->rt_bound_temp && ins->op != OP_NOP && ins->op != OP_DEAD)
                                bound_hdr_write = true;
                        }
                    }
                    /* Sprint 1429: slot-traced bound admits header-test
                     * FP/mixed; plain int splats keep 1410 rotated-only
                     * admission (neighbor/volatile/ms_abi stay scalar). */
                    bool base_ok = sl_load_n == 1 && sl_store_n == 1 &&
                        !bound_hdr_write &&
                        (mixed_width || has_fp ||
                         vinfo->bound_slot == 0x7fffffff) &&
                        vec_guard_base(c, start, end, sl_load_poss[li], skip_mask,
                                       sl_load_addrs[li], loop_var, counter_slot, 0,
                                       &lk, &lid, &loff) &&
                        vec_guard_base(c, start, end, sl_store_pos[si], skip_mask,
                                       sl_store_addr[si], loop_var, counter_slot, 0,
                                       &sk2, &sid, &soff);
                    if (!base_ok) {
                        ZC_VEC_REFUSE("analysis: alias guard base unproven");
                        strides_ok = false;
                        break;
                    }
                    vinfo->alias_guard = true;
                    vinfo->guard_load_kind = lk; vinfo->guard_load_id = lid;
                    vinfo->guard_load_off = loff; vinfo->guard_store_kind = sk2;
                    vinfo->guard_store_id = sid; vinfo->guard_store_off = soff;
                    vinfo->guard_load_esz = sl_load_esz[li]; vinfo->guard_store_esz = sl_store_esz[si];
                }
            }
        }
        if (sl_pure_copy && store_count > sl_store_n) strides_ok = false;
        if (strides_ok && chains_ok && all_pairs_disjoint &&
            state->target_isa == ISA_X86_64 && state->comp &&
            state->comp->tgt.has_avx512f && state->comp->tgt.has_avx512bw &&
            elem_size == 1 && !mixed_width && vinfo->has_cond_select && diamond_count == 1 &&
            !vinfo->has_strided_access && !vinfo->has_indexed_access && !has_indexed_store &&
            !vinfo->has_general_divmod &&
            match_ubmax_diamond(c, start, end, skip_mask, &diamonds[0], loop_var, counter_slot)) {
            vinfo->is_avx512bw_ubmax = true;
        }
    }
    int64_t fill_constant;
    if (!nested && strides_ok && chains_ok && is_store_const &&
        (state->target_isa == ISA_AARCH64 || state->target_isa == ISA_RISCV64) &&
        elem_size == 1 && byte_idiom_trip > 0 && sl_store_n == 1 &&
        resolve_const(c, sl_store_pos[0], sl_store_val[0], &fill_constant) &&
        !vinfo->has_cond_select && !vinfo->has_strided_access && !has_indexed_store &&
        end - start <= 64 && ir_get(c, end)->op == OP_JMP) {
        VecBaseId sb = vec_base_identity(c, start, end, sl_store_pos[0], skip_mask,
                                         sl_store_addr[0], loop_var, counter_slot);
        if (sb.kind == 1 && !sb.off &&
            opt_loop_idiom_byte_fill_candidate(c, sb.name, (uint64_t)byte_idiom_trip)) {
            if (skip_mask != skip_buf) free(skip_mask);
            ZC_VEC_REFUSE("analysis: preserve target byte-fill loop idiom");
            return;
        }
    }
    if (skip_mask != skip_buf) free(skip_mask);

    if (!strides_ok || !chains_ok) {
        ZC_VEC_REFUSE(strides_ok ? "analysis: value chain check failed"
                                 : "analysis: stride check failed");
        return;
    }

    /* Sprint 616: fixed-trip x86 byte fills stay for the rep
     * stosb idiom matcher; runtime/non-x86 fills vectorize. */
    if (is_store_const && elem_size == 1 && byte_idiom_trip > 0 &&
        store_count == 1 && !vinfo->has_strided_access && !has_indexed_store &&
        state->target_isa == ISA_X86_64) {
        ZC_VEC_REFUSE("analysis: preserve x86 byte-fill loop idiom");
        return;
    }

    /* Runtime-bound loops: plain unit-stride only; indexed stores (scatter) stay excluded. */
    if (vinfo->rt_bound && has_indexed_store) {
        /* skip_mask was already freed above; freeing it here again aborted the
         * compiler on a heap mask (span > 2048), so this "safe refusal" crashed. */
        vinfo->rt_bound = false; vinfo->needs_peel = false;
        ZC_VEC_REFUSE("analysis: runtime bound with indexed store");
        return;
    }
    /* The V128_CMP / V128_SELECT lowering compares dword lanes (LoopCondDiamond.esz is 4
     * for integers), so a diamond over 8- or 16-bit elements loaded 8/16 lanes but
     * compared 4: `r[i] = x[i] > y[i] ? x[i] : y[i]` on shorts gave wrong lanes. Refuse. */
    if (vinfo->rt_rotated && vinfo->has_cond_select) {
        ZC_VEC_REFUSE("analysis: rotated runtime bound with conditional select");
        return;
    }
    if (vinfo->has_cond_select && (elem_size == 1 || elem_size == 2) && !vinfo->is_avx512bw_ubmax) {
        ZC_VEC_REFUSE("analysis: conditional select over 8/16-bit elements");
        return;
    }
    /* Sprint 680 guards (VL > 128 miscompiles): scalable strided and SVE
     * indexed/cond-select lowered 4-lane under a full-VL increment; mixed
     * scalable indexed/reduction unproven. RVV indexed/cond stay admitted. */
    if ((vinfo->is_scalable && vinfo->has_strided_access) ||
        (vinfo->is_sve && (vinfo->has_indexed_access || vinfo->has_cond_select)) ||
        (mixed_width && vinfo->is_scalable && (vinfo->has_indexed_access || vinfo->is_reduction))) {
        ZC_VEC_REFUSE("analysis: strided/indexed/cond/reduction on scalable path"); return;
    }
    vinfo->is_vectorizable = true;
    vinfo->is_double = has_double;
    vinfo->is_int32 = (elem_size == 4 && !has_fp);
    vinfo->is_int16 = (elem_size == 2 && !mixed_width);
    vinfo->is_int8 = (elem_size == 1 && !mixed_width);
    vinfo->loop_var_temp = loop_var;
    vinfo->array_base_temp = base_temp;
    vinfo->inc_instr_idx = inc_idx;
    vinfo->inc_use_src2 = inc_use_src2;
    vinfo->counter_slot = counter_slot;
    vinfo->stride_bytes = elem_size;
    vinfo->is_aligned = any_aligned_checked && all_aligned;
    if (vinfo->is_scalable && !vinfo->has_strided_access) {
        vinfo->vector_width = (elem_size == 8) ? 2 : (elem_size == 2) ? 8 : (elem_size == 1) ? 16 : 4;
        vinfo->elem_size = elem_size;
        vinfo->array_stride = elem_size;
    } else {
        bool has_avx = state->comp && state->comp->tgt.has_avx && (state->target_isa == ISA_X86_64);
        bool has_avx2 = state->comp && state->comp->tgt.has_avx2 && (state->target_isa == ISA_X86_64);
        bool has_avx512 = state->comp && state->comp->tgt.has_avx512f && (state->target_isa == ISA_X86_64);
        /* The conditional-select ops (V128_CMP / V128_SELECT) only exist at
         * 128 bits: a diamond loop widened to 256/512 bits used them on
         * wider data and computed only the low lanes. Keep such loops at
         * 128 bits. */
        if (vinfo->is_avx512bw_ubmax) {
            vinfo->vector_width = 64;
            vinfo->elem_size = 1;
            vinfo->array_stride = 1;
        } else if (vinfo->is_reduction || vinfo->has_strided_access || vinfo->has_indexed_access ||
            vinfo->has_cond_select || vinfo->has_mixed_width || vinfo->has_general_divmod ||
            vinfo->has_runtime_splat) {
            vinfo->vector_width = (elem_size == 8) ? 2 : (elem_size == 2) ? 8 : (elem_size == 1) ? 16 : 4;
            vinfo->elem_size = elem_size;
            vinfo->array_stride = elem_size;
        } else if (has_double) {
            vinfo->vector_width = has_avx512 ? 8 : (has_avx ? 4 : 2);
            vinfo->elem_size = 8;
            vinfo->array_stride = 8;
        } else if (elem_size == 1) {
            vinfo->vector_width = has_avx2 ? 32 : 16;
            vinfo->elem_size = 1;
            vinfo->array_stride = 1;
        } else if (elem_size == 2) {
            vinfo->vector_width = has_avx2 ? 16 : 8;
            vinfo->elem_size = 2;
            vinfo->array_stride = 2;
        } else {
            vinfo->vector_width = state->vector_width;
            vinfo->elem_size = 4;
            vinfo->array_stride = 4;
        }
    }
    /* Cost: mask the runtime bound by the width actually emitted. The
     * provisional rt_width can exceed it (strided/cond/reduction loops are
     * pinned to 128 bits above), which left up to rt_width-1 scalar tail
     * iterations instead of vector_width-1. */
    /* Sprint 624 late cost check against the emitted width. */
    if (vinfo->known_trip > 0 && !vinfo->is_scalable && vinfo->vector_width > 0) {
        int min_iters = zc_vec_min_iters(opt_get_level() == OPT_LEVEL_O2,
                                         vinfo->has_indexed_access,
                                         vinfo->is_reduction,
                                         vinfo->has_mixed_width || vinfo->has_general_divmod,
                                         vinfo->has_cond_select);
        if (vinfo->known_trip / vinfo->vector_width < min_iters) {
            vinfo->is_vectorizable = false;
            ZC_VEC_REFUSE("analysis: cost model: too few emitted-width iterations");
            return;
        }
    }
    if (vinfo->rt_bound) vinfo->rt_width = vinfo->vector_width;
    state->loop_count++;
}

/**
 * Detect loops and analyze for vectorization
 */
void vectorization_analyze_full(VectorizationStateFull *state) {
    ZeroCCCompiler *c = state->comp;
    int count = (int)ir_get_count(c);

    int label_to_idx[VEC_LABEL_MAP_CAP];
    for (int i = 0; i < VEC_LABEL_MAP_CAP; i++) label_to_idx[i] = -1;

    for (int i = 0; i < count; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;
        if (instr->op == OP_LABEL && instr->label_idx < VEC_LABEL_MAP_CAP) {
            label_to_idx[instr->label_idx] = i;
        }
    }

    typedef struct {
        int target;
        int backedge_idx;
    } Backedge;
    Backedge backedges[MAX_VECTOR_LOOPS * 4];
    int num_backedges = 0;

    for (int i = 0; i < count && num_backedges < (int)(sizeof(backedges) / sizeof(backedges[0])); i++) {
        Instr *instr = ir_get(c, i);
        if (!instr) continue;
        int is_jump = (instr->op == OP_JMP || instr->op == OP_JE ||
            instr->op == OP_JNE || instr->op == OP_JL ||
            instr->op == OP_JLE || instr->op == OP_JG);
        if (is_jump) {
            int label = instr->label_idx;
            int target = (label >= 0 && label < VEC_LABEL_MAP_CAP) ? label_to_idx[label] : -1;
            if (target >= 0 && target < i) {
                backedges[num_backedges].target = target;
                backedges[num_backedges].backedge_idx = i;
                num_backedges++;
            }
        }
    }

    /* Analyze innermost loops */
    for (int b = 0; b < num_backedges && state->loop_count < state->capacity; b++) {
        int target = backedges[b].target;
        int i = backedges[b].backedge_idx;

        bool has_inner_backedge = false, has_outer_backedge = false;
        for (int ob = 0; ob < num_backedges; ob++) {
            if (ob == b) continue;
            int t2 = backedges[ob].target;
            int i2 = backedges[ob].backedge_idx;
            if ((t2 > target && i2 <= i) || (t2 >= target && i2 < i)) {
                has_inner_backedge = true;
                break;
            }
            if (t2 <= target && i2 >= i) has_outer_backedge = true;
        }
        if (has_inner_backedge) continue;

        LoopInfo loop = {0};
        loop.header_idx = target;
        loop.exit_idx = i;
        analyze_loop_for_vectorization_full(state, &loop, has_outer_backedge);
    }
}
