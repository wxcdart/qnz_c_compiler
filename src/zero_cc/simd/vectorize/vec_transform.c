/* vec_transform.c: the loop transform for the auto-vectorizer (vectorization_transform), split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"

/**
 * Transform a vectorizable loop to use SIMD instructions
 */
bool vectorization_transform(ZeroCCCompiler *c, VectorizationState *state, int loop_idx) {
    if (!c || !state || loop_idx < 0 || loop_idx >= state->loop_count) {
        ZC_VEC_REFUSE("transform: bad arguments");
        return false;
    }

    VectorizationInfo *vinfo = &state->loops[loop_idx];
    if (!vinfo->is_vectorizable || vinfo->inc_instr_idx < 0 ||
        (vinfo->alias_guard && (!vinfo->needs_peel || vinfo->is_scalable || vinfo->alias_guard_count <= 0))) {
        ZC_VEC_REFUSE("transform: loop not marked vectorizable or unguarded");
        return false;
    }

    int vec_width = vinfo->vector_width;
    int total_bytes = vec_width * vinfo->elem_size;
    bool is_512 = !vinfo->is_scalable &&
                  (vinfo->is_avx512bw_ubmax || (!vinfo->is_int8 && !vinfo->is_int16)) &&
                  (total_bytes >= 64);
    bool is_256 = !vinfo->is_scalable && !is_512 && (total_bytes >= 32);
    {
        VecSplatDef pre_defs[VEC_MAX_SPLATS];
        int pre_n = collect_splat_defs(c, vinfo, vinfo->body_start_idx,
                                       vinfo->body_end_idx, pre_defs);
        if (pre_n < 0) {
            ZC_VEC_REFUSE("transform: prologue peel not supported here");
            return false;
        }
        /* Sprint 1410: runtime broadcast is 128-bit or scalable; backstop. */
        bool any_runtime = false;
        for (int z = 0; z < pre_n; z++) {
            if (pre_defs[z].is_runtime && !vinfo->is_scalable && total_bytes > 16) {
                ZC_VEC_REFUSE("transform: runtime splat above 128 bits");
                return false;
            }
            if (pre_defs[z].is_runtime) any_runtime = true;
        }
        /* Admitted runtime leaf not collected: refuse (scalar store
         * would sit under a vector-stride counter). */
        if (vinfo->has_runtime_splat && !any_runtime) {
            ZC_VEC_REFUSE("transform: runtime splat not collected");
            return false;
        }
    }
    if (vinfo->is_scalable) {
        if (vinfo->is_rvv && c) c->tgt.rvv_dynamic_vl = true;
    } else {
        if (is_512 && c) { c->tgt.used_avx512 = true; c->tgt.used_avx = true; }
        else if (is_256 && c) c->tgt.used_avx = true;
    }
    int start_idx = vinfo->body_start_idx;
    int end_idx = vinfo->body_end_idx;
    int span = end_idx - start_idx + 1;
    if (span <= 2 || vinfo->inc_instr_idx < start_idx || vinfo->inc_instr_idx > end_idx) {
        ZC_VEC_REFUSE("transform: bad loop span");
        return false;
    }

    /* 1. NOP out any sNaN fixup diamonds on scalar float accesses before transform */
    uint8_t skip_buf[2048];
    uint8_t *skip_mask = (span <= 2048) ? skip_buf : (uint8_t *)calloc((size_t)span, 1);
    if (!skip_mask) { ZC_VEC_REFUSE("transform: allocation failed"); return false; }
    mark_snan_fixup_ranges(c, start_idx, end_idx, skip_mask);
    for (int i = start_idx; i <= end_idx; i++) {
        if (skip_mask[i - start_idx]) {
            Instr *sk = ir_get(c, i);
            if (sk) sk->op = OP_NOP;
        }
    }
    if (skip_mask != skip_buf) free(skip_mask);

    int red_exit_label = -1;
    int orig_exit_label = -1;
    int rem_head_label = -1;
    if (vinfo->is_reduction) {
        red_exit_label = (int)c->ir.next_label++;
        Instr *test_ins = ir_get(c, vinfo->test_instr_idx);
        if (test_ins) orig_exit_label = (int)test_ins->label_idx;
    }

    /* 1.5 If remainder peeling is needed, clone scalar loop after end_idx and retarget vector loop */
    if (!vinfo->is_scalable && vinfo->needs_peel && vinfo->test_instr_idx >= start_idx && vinfo->test_instr_idx <= end_idx &&
        vinfo->cmp_instr_idx >= start_idx && vinfo->cmp_instr_idx <= end_idx) {
        int orig_head_label = (int)ir_get(c, start_idx)->label_idx;
        rem_head_label = (int)c->ir.next_label++;

        int rem_label_map[VEC_LABEL_MAP_CAP];
        for (int i = 0; i < VEC_LABEL_MAP_CAP; i++) rem_label_map[i] = -1;
        if (orig_head_label < VEC_LABEL_MAP_CAP) rem_label_map[orig_head_label] = rem_head_label;

        for (int k = start_idx + 1; k < end_idx; k++) {
            const Instr *ins = ir_get(c, k);
            if (ins && ins->op == OP_LABEL && ins->label_idx < VEC_LABEL_MAP_CAP) {
                if (rem_label_map[ins->label_idx] < 0) {
                    rem_label_map[ins->label_idx] = (int)c->ir.next_label++;
                }
            }
        }

        size_t orig_len = (size_t)(end_idx - start_idx + 1);
        Instr *rem_instrs = (Instr *)malloc(orig_len * sizeof(Instr));
        if (!rem_instrs) { ZC_VEC_REFUSE("transform: allocation failed"); return false; }

        VecCloneTemp *clone_map = (VecCloneTemp *)malloc(
            (orig_len * 3 + 1) * sizeof(VecCloneTemp));
        if (!clone_map) {
            free(rem_instrs);
            ZC_VEC_REFUSE("transform: allocation failed");
            return false;
        }
        int clone_map_n = 0;
        int clone_map_cap = (int)(orig_len * 3 + 1);

        for (size_t k = 0; k < orig_len; k++) {
            Instr ins = *ir_get(c, start_idx + (int)k);
            bool pure_def = ins.temp_dest != TEMP_NONE &&
                ins.temp_dest != ins.temp_src1 &&
                ins.temp_dest != ins.temp_src2 &&
                !vec_clone_inplace_op(ins.op);
            ins.temp_src1 = vec_clone_map_temp(c, clone_map, &clone_map_n,
                                               clone_map_cap, ins.temp_src1,
                                               false);
            ins.temp_src2 = vec_clone_map_temp(c, clone_map, &clone_map_n,
                                               clone_map_cap, ins.temp_src2,
                                               false);
            ins.temp_dest = vec_clone_map_temp(c, clone_map, &clone_map_n,
                                               clone_map_cap, ins.temp_dest,
                                               pure_def);
            if (ins.op == OP_LABEL) {
                if (ins.label_idx < VEC_LABEL_MAP_CAP && rem_label_map[ins.label_idx] >= 0) {
                    ins.label_idx = (uint16_t)rem_label_map[ins.label_idx];
                }
            } else if (ins.op == OP_JMP || ins.op == OP_JE || ins.op == OP_JNE ||
                       ins.op == OP_JL || ins.op == OP_JLE || ins.op == OP_JG ||
                       ins.op == OP_JCOND) {
                if (ins.label_idx < VEC_LABEL_MAP_CAP && rem_label_map[ins.label_idx] >= 0) {
                    ins.label_idx = (uint16_t)rem_label_map[ins.label_idx];
                }
            }
            rem_instrs[k] = ins;
        }
        free(clone_map);

        /* Sprint 1410 rotated form: remainder clone needs an entry guard
         * to the original exit label; capture before the clone shifts it. */
        int rot_exit_label = -1;
        bool rot_exit_is_new = false;
        if (vinfo->rt_rotated) {
            const Instr *after = ir_get(c, end_idx + 1);
            if (after && after->op == OP_LABEL) {
                rot_exit_label = (int)after->label_idx;
            } else {
                rot_exit_label = (int)c->ir.next_label++;
                rot_exit_is_new = true;
            }
        }

        /* Insert remainder loop instructions right after end_idx */
        for (size_t k = 0; k < orig_len; k++) {
            ir_insert_at(c, (size_t)(end_idx + 1 + (int)k), rem_instrs[k]);
        }
        free(rem_instrs);

        /* Insert peel marker right after remainder loop header to avoid re-peeling */
        Instr marker = {
            .op = OP_NOP,
            .temp_dest = TEMP_NONE,
            .temp_src1 = TEMP_NONE,
            .temp_src2 = TEMP_NONE,
            .cond = 0,
            .flags_out = 0xFF,
            .flags_in = 0xFF,
            .imm = VEC_PEEL_MARKER,
            .imm64 = VEC_PEEL_MARKER,
            .label_idx = 0
        };
        ir_insert_at(c, (size_t)(end_idx + 2), marker);

        if (vinfo->rt_rotated) {
            vec_insert_cmp_guard(c, end_idx + 1, vinfo, vinfo->rt_bound_temp,
                                 rot_exit_label);
            /* The vector header test jumps here, ahead of the guard,
             * not to the clone header label behind it. */
            rem_head_label = (int)c->ir.next_label++;
            Instr glbl = {.op = OP_LABEL, .temp_dest = TEMP_NONE,
                .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .cond = 0,
                .flags_out = 0xFF, .flags_in = 0xFF,
                .label_idx = (uint16_t)rem_head_label};
            ir_insert_at(c, (size_t)(end_idx + 1), glbl);
            if (rot_exit_is_new) {
                Instr lbl = {.op = OP_LABEL, .temp_dest = TEMP_NONE,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .cond = 0,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .label_idx = (uint16_t)rot_exit_label};
                ir_insert_at(c, (size_t)(end_idx + 1 + 1 + 3 + (int)orig_len + 1), lbl);
            }
        } else {
            /* Vector loop exit test jumps to remainder loop header (or red_exit_label for reductions) */
            Instr *test_ins = ir_get(c, vinfo->test_instr_idx);
            if (test_ins) {
                test_ins->label_idx = (uint16_t)(vinfo->is_reduction ? red_exit_label : rem_head_label);
            }
        }

        /* Insert v_bound definition right before CMP in vector loop */
        int v_bound_temp = zc_alloc_temp(c);
        if (vinfo->rt_bound) {
            /* v_bound = init + ((bound - init + (le ? 1 : 0)) & -width)
             *           - (le ? 1 : 0)
             * so the vector loop covers whole chunks starting at init and
             * the scalar clone resumes at the first uncovered counter value
             * under the original test. Negative trip counts mask to a bound
             * at or below init (zero vector iterations). Width-unmarked
             * arithmetic: no new overflow trap (bound == INT_MAX with <=
             * computes trip in the full register width). */
            Instr seq[6];
            int seq_n = 0;
            uint32_t cur = vinfo->rt_bound_temp;
            int64_t delta = (vinfo->rt_le ? 1 : 0) - vinfo->rt_init;
            int64_t adjust = vinfo->rt_init - (vinfo->rt_le ? 1 : 0);
            if (delta != 0) {
                int const_temp = zc_alloc_temp(c);
                int trip_temp = zc_alloc_temp(c);
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)const_temp,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)delta, .imm64 = delta, .label_idx = 0};
                seq[seq_n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)trip_temp,
                    .temp_src1 = cur, .temp_src2 = (uint32_t)const_temp,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                cur = (uint32_t)trip_temp;
            }
            {
                int mask_temp = zc_alloc_temp(c);
                int masked_temp = (adjust != 0) ? zc_alloc_temp(c) : v_bound_temp;
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)mask_temp,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)(-vinfo->rt_width), .imm64 = -(int64_t)vinfo->rt_width,
                    .label_idx = 0};
                seq[seq_n++] = (Instr){.op = OP_AND, .temp_dest = (uint32_t)masked_temp,
                    .temp_src1 = cur, .temp_src2 = (uint32_t)mask_temp,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                cur = (uint32_t)masked_temp;
            }
            if (adjust != 0) {
                int const_temp = zc_alloc_temp(c);
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)const_temp,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF, .flags_in = 0xFF,
                    .imm = (int16_t)adjust, .imm64 = adjust, .label_idx = 0};
                seq[seq_n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)v_bound_temp,
                    .temp_src1 = cur, .temp_src2 = (uint32_t)const_temp,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            }
            /* Rotated form: v_bound must be defined before the header
             * test inserted below, so the sequence goes ahead of the
             * header label instead of before the bottom compare. */
            int vb_pos = vinfo->rt_rotated ? start_idx : vinfo->cmp_instr_idx;
            for (int q = 0; q < seq_n; q++) {
                ir_insert_at(c, (size_t)vb_pos + (size_t)q, seq[q]);
            }
            end_idx += seq_n;
            if (vinfo->rt_rotated) start_idx += seq_n;
            if (vinfo->test_instr_idx >= vb_pos) vinfo->test_instr_idx += seq_n;
            if (vinfo->inc_instr_idx >= vb_pos) vinfo->inc_instr_idx += seq_n;
            if (vinfo->red_load_idx >= vb_pos) vinfo->red_load_idx += seq_n;
            if (vinfo->red_store_idx >= vb_pos) vinfo->red_store_idx += seq_n;
            if (vinfo->red_arith_idx >= vb_pos) vinfo->red_arith_idx += seq_n;
            if (vinfo->cmp_instr_idx >= vb_pos) vinfo->cmp_instr_idx += seq_n;
            Instr *cmp_rt = ir_get(c, vinfo->cmp_instr_idx);
            if (cmp_rt) {
                if (vinfo->bound_is_src2) cmp_rt->temp_src2 = (uint32_t)v_bound_temp;
                else cmp_rt->temp_src1 = (uint32_t)v_bound_temp;
            }
            if (vinfo->rt_rotated) {
                /* Header test: a trip count below one vector chunk
                 * must not execute the do-while body once. */
                vec_insert_cmp_guard(c, start_idx + 1, vinfo,
                                     (uint32_t)v_bound_temp, rem_head_label);
                end_idx += 3;
                if (vinfo->test_instr_idx > start_idx) vinfo->test_instr_idx += 3;
                if (vinfo->inc_instr_idx > start_idx) vinfo->inc_instr_idx += 3;
                if (vinfo->cmp_instr_idx > start_idx) vinfo->cmp_instr_idx += 3;
                if (vinfo->red_load_idx > start_idx) vinfo->red_load_idx += 3;
                if (vinfo->red_store_idx > start_idx) vinfo->red_store_idx += 3;
                if (vinfo->red_arith_idx > start_idx) vinfo->red_arith_idx += 3;
            }
            c->ir.cfg.valid = false;
        } else {
        Instr mov_vbound = {
            .op = OP_MOV_IMM,
            .temp_dest = (uint32_t)v_bound_temp,
            .temp_src1 = TEMP_NONE,
            .temp_src2 = TEMP_NONE,
            .cond = 0,
            .flags_out = 0xFF,
            .flags_in = 0xFF,
            .imm = (int16_t)vinfo->v_bound,
            .imm64 = vinfo->v_bound,
            .label_idx = 0
        };
        ir_insert_at(c, (size_t)vinfo->cmp_instr_idx, mov_vbound);
        end_idx++;
        if (vinfo->test_instr_idx >= vinfo->cmp_instr_idx) vinfo->test_instr_idx++;
        if (vinfo->inc_instr_idx >= vinfo->cmp_instr_idx) vinfo->inc_instr_idx++;
        if (vinfo->red_load_idx >= vinfo->cmp_instr_idx) vinfo->red_load_idx++;
        if (vinfo->red_store_idx >= vinfo->cmp_instr_idx) vinfo->red_store_idx++;
        if (vinfo->red_arith_idx >= vinfo->cmp_instr_idx) vinfo->red_arith_idx++;

        Instr *cmp_ins = ir_get(c, vinfo->cmp_instr_idx + 1);
        if (cmp_ins) {
            if (vinfo->bound_is_src2) cmp_ins->temp_src2 = (uint32_t)v_bound_temp;
            else cmp_ins->temp_src1 = (uint32_t)v_bound_temp;
        }
        }

        c->ir.cfg.valid = false;
    }

    if (vinfo->is_reduction && !vinfo->needs_peel) {
        Instr *test_ins = ir_get(c, vinfo->test_instr_idx);
        if (test_ins) test_ins->label_idx = (uint16_t)red_exit_label;
    }

    /* Sprint 1410 alias guard: ahead of the header label, so it runs
     * once on entry (counter still at init) and never on the backedge.
     * Unsafe shifted overlap jumps to the scalar clone entry. */
    if (vinfo->alias_guard && vinfo->needs_peel && rem_head_label >= 0) {
        int gn = vec_insert_alias_guard(c, start_idx, vinfo, rem_head_label);
        start_idx += gn;
        end_idx += gn;
        if (vinfo->test_instr_idx >= start_idx - gn) vinfo->test_instr_idx += gn;
        if (vinfo->inc_instr_idx >= start_idx - gn) vinfo->inc_instr_idx += gn;
        if (vinfo->cmp_instr_idx >= start_idx - gn) vinfo->cmp_instr_idx += gn;
        zc_vec_shift_red(vinfo, start_idx - gn, gn);
        c->ir.cfg.valid = false;
    }

    int v_acc = -1;
    if (vinfo->is_reduction) {
        v_acc = zc_alloc_temp(c);
        Instr zero_acc = {
            .op = OP_VXORPS,
            .temp_dest = (uint32_t)v_acc,
            .temp_src1 = (uint32_t)v_acc,
            .temp_src2 = (uint32_t)v_acc,
            .cond = 0,
            .flags_out = 0xFF,
            .flags_in = 0xFF,
            .imm = 0,
            .imm64 = 0,
            .label_idx = 0
        };
        ir_insert_at(c, (size_t)start_idx, zero_acc);
        start_idx++;
        end_idx++;
        if (vinfo->inc_instr_idx >= start_idx - 1) vinfo->inc_instr_idx++;
        if (vinfo->test_instr_idx >= start_idx - 1) vinfo->test_instr_idx++;
        if (vinfo->cmp_instr_idx >= start_idx - 1) vinfo->cmp_instr_idx++;
        if (vinfo->red_load_idx >= start_idx - 1) vinfo->red_load_idx++;
        if (vinfo->red_store_idx >= start_idx - 1) vinfo->red_store_idx++;
        if (vinfo->red_arith_idx >= start_idx - 1) vinfo->red_arith_idx++;
    }

    /* 1.9 Splat operands materialized before the loop. */
    VecSplatDef splat_def[VEC_MAX_SPLATS];
    int splat_vec[VEC_MAX_SPLATS];
    int splat_scalar[VEC_MAX_SPLATS];
    int splat_is_fp[VEC_MAX_SPLATS];
    int splat_n = vec_materialize_splats(c, vinfo, &start_idx, &end_idx,
                                         is_256, is_512, splat_def, splat_vec,
                                         splat_scalar, splat_is_fp);

    /* Sprint 619/657: synthetic splats materialized before the loop,
     * keyed by the divisor scalar temp + width: unsigned mod-by-power-
     * of-two mask (divisor - 1), general-division magic constant, and
     * the divisor itself for mod-via-quotient. */
    int mask_temp[VEC_MAX_SPLATS];
    uint32_t mask_val[VEC_MAX_SPLATS];
    int mask_vec[VEC_MAX_SPLATS];
    int mask_n = 0;
    int magic_temp[VEC_MAX_SPLATS];
    int magic_width[VEC_MAX_SPLATS];
    uint32_t magic_val[VEC_MAX_SPLATS];
    int magic_vec[VEC_MAX_SPLATS];
    int magic_n = 0;
    int divs_temp[VEC_MAX_SPLATS];
    int divs_width[VEC_MAX_SPLATS];
    uint32_t divs_val[VEC_MAX_SPLATS];
    int divs_vec[VEC_MAX_SPLATS];
    int divs_n = 0;
    bool need_zero_vec = false;
    vec_collect_divmod_splats(c, vinfo, &start_idx, &end_idx, splat_def, splat_n, is_256, is_512,
                              mask_temp, mask_val, mask_vec, &mask_n,
                              magic_temp, magic_width, magic_val, magic_vec, &magic_n,
                              divs_temp, divs_width, divs_val, divs_vec, &divs_n, &need_zero_vec);

    /* 2. Rewrite loop increment */
    if (vinfo->is_scalable) {
        uint32_t bound_t = vinfo->bound_temp;
        int insert_pos = vinfo->test_instr_idx + 1;
        if (bound_t == TEMP_NONE) {
            int bt = zc_alloc_temp(c);
            Instr mov_b = {
                .op = OP_MOV_IMM,
                .temp_dest = (uint32_t)bt,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = (int16_t)vinfo->v_bound,
                .imm64 = vinfo->v_bound,
                .label_idx = 0
            };
            ir_insert_at(c, (size_t)vinfo->cmp_instr_idx, mov_b);
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= vinfo->cmp_instr_idx) splat_def[z].def_idx++;
            end_idx++;
            if (vinfo->test_instr_idx >= vinfo->cmp_instr_idx) vinfo->test_instr_idx++;
            zc_vec_shift_red(vinfo, vinfo->cmp_instr_idx, 1); if (vinfo->inc_instr_idx >= vinfo->cmp_instr_idx) vinfo->inc_instr_idx++;
            bound_t = (uint32_t)bt;

            Instr *cmp_ins = ir_get(c, vinfo->cmp_instr_idx + 1);
            if (cmp_ins) {
                if (vinfo->bound_is_src2) cmp_ins->temp_src2 = bound_t;
                else cmp_ins->temp_src1 = bound_t;
            }
            insert_pos = vinfo->test_instr_idx + 1;
        } else if (vinfo->bound_slot != 0x7fffffff) {
            int bt = zc_alloc_temp(c);
            Instr mov_b = {
                .op = OP_MOV,
                .temp_dest = (uint32_t)bt,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = (int16_t)vinfo->bound_slot,
                .imm64 = vinfo->bound_slot,
                .label_idx = 0
            };
            ir_insert_at(c, (size_t)insert_pos, mov_b);
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= insert_pos) splat_def[z].def_idx++;
            insert_pos++;
            end_idx++;
            zc_vec_shift_red(vinfo, insert_pos - 1, 1); if (vinfo->inc_instr_idx >= insert_pos - 1) vinfo->inc_instr_idx++;
            bound_t = (uint32_t)bt;
        }

        int cur_var_t = vinfo->loop_var_temp;
        if (vinfo->counter_slot != 0x7fffffff) {
            int ct = zc_alloc_temp(c);
            Instr mov_c = {
                .op = OP_MOV,
                .temp_dest = (uint32_t)ct,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = (int16_t)vinfo->counter_slot,
                .imm64 = vinfo->counter_slot,
                .label_idx = 0
            };
            ir_insert_at(c, (size_t)insert_pos, mov_c);
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= insert_pos) splat_def[z].def_idx++;
            insert_pos++;
            end_idx++;
            zc_vec_shift_red(vinfo, insert_pos - 1, 1); if (vinfo->inc_instr_idx >= insert_pos - 1) vinfo->inc_instr_idx++;
            cur_var_t = ct;
        }

        int esz = vinfo->is_double ? 3 : (vinfo->elem_size == 2) ? 1 : (vinfo->elem_size == 1) ? 0 : 2;
        int step_t = -1;

        int scalable_ctrl_n = 2;
        if (vinfo->is_rvv) {
            /* Sprint 1208: inclusive bound has bound - counter + 1 lanes
             * left; the bare difference is zero at equality (VL=0, no
             * progress). Masking to 62 bits before +1 keeps the count
             * positive, overflow-free, and never above the true count. */
            int rem_t = zc_alloc_temp(c);
            int vl_t = zc_alloc_temp(c);
            Instr seq[6];
            int seq_n = 0;
            seq[seq_n++] = (Instr){.op = OP_SUB, .temp_dest = (uint32_t)rem_t,
                .temp_src1 = bound_t, .temp_src2 = (uint32_t)cur_var_t,
                .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
            int avl_t = rem_t;
            if (vinfo->bound_inclusive) {
                int mask_t = zc_alloc_temp(c), capped_t = zc_alloc_temp(c);
                int one_t = zc_alloc_temp(c), count_t = zc_alloc_temp(c);
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)mask_t,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                    .flags_in = 0xFF, .imm = -1, .imm64 = INT64_C(0x3fffffffffffffff)};
                seq[seq_n++] = (Instr){.op = OP_AND, .temp_dest = (uint32_t)capped_t,
                    .temp_src1 = (uint32_t)rem_t, .temp_src2 = (uint32_t)mask_t,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                seq[seq_n++] = (Instr){.op = OP_MOV_IMM, .temp_dest = (uint32_t)one_t,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                    .flags_in = 0xFF, .imm = 1, .imm64 = 1};
                seq[seq_n++] = (Instr){.op = OP_ADD, .temp_dest = (uint32_t)count_t,
                    .temp_src1 = (uint32_t)capped_t, .temp_src2 = (uint32_t)one_t,
                    .flags_out = 0xFF, .flags_in = 0xFF, .label_idx = 0};
                avl_t = count_t;
            }
            seq[seq_n++] = (Instr){.op = OP_RVV_VSETVLI, .temp_dest = (uint32_t)vl_t,
                .temp_src1 = (uint32_t)avl_t, .temp_src2 = TEMP_NONE, .flags_out = 0xFF,
                .flags_in = 0xFF, .imm = (int16_t)esz};
            for (int q = 0; q < seq_n; q++)
                ir_insert_at(c, (size_t)(insert_pos + q), seq[q]);
            scalable_ctrl_n = seq_n;
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= insert_pos) splat_def[z].def_idx += seq_n;
            end_idx += seq_n;
            zc_vec_shift_red(vinfo, insert_pos, seq_n); if (vinfo->inc_instr_idx >= insert_pos) vinfo->inc_instr_idx += seq_n;
            step_t = vl_t;
        } else if (vinfo->is_sve) {
            int cnt_t = zc_alloc_temp(c);
            Instr whilelt = {
                .op = OP_SVE_WHILELT,
                .temp_dest = TEMP_NONE,
                .temp_src1 = (uint32_t)cur_var_t,
                .temp_src2 = bound_t,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = (int16_t)esz,
                .imm64 = 0,
                .label_idx = 0
            };
            Instr get_cnt = {
                .op = OP_SVE_CNT,
                .temp_dest = (uint32_t)cnt_t,
                .temp_src1 = TEMP_NONE,
                .temp_src2 = TEMP_NONE,
                .cond = 0,
                .flags_out = 0xFF,
                .flags_in = 0xFF,
                .imm = (int16_t)esz,
                .imm64 = 31,
                .label_idx = 0
            };
            ir_insert_at(c, (size_t)insert_pos, whilelt);
            ir_insert_at(c, (size_t)(insert_pos + 1), get_cnt);
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= insert_pos) splat_def[z].def_idx += 2;
            end_idx += 2;
            zc_vec_shift_red(vinfo, insert_pos, 2); if (vinfo->inc_instr_idx >= insert_pos) vinfo->inc_instr_idx += 2;
            step_t = cnt_t;
        }

        /* Sprint 646: scalable splat broadcasts, after whilelt/vsetvli
         * so the active lane count/predicate is established. */
        {
            int esz_code = (vinfo->elem_size == 8) ? 3 : (vinfo->elem_size == 4) ? 2 :
                           (vinfo->elem_size == 2) ? 1 : 0;
            for (int z = 0; z < splat_n; z++) {
                int op = vinfo->is_rvv ? (splat_is_fp[z] ? OP_RVV_VFMV_V_F : OP_RVV_VMV_V_X)
                                       : OP_SVE_DUP;
                Instr bc = {.op = (uint16_t)op, .temp_dest = (uint32_t)splat_vec[z],
                            .temp_src1 = (uint32_t)splat_scalar[z], .temp_src2 = TEMP_NONE,
                            .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                            .imm = (int16_t)esz_code,
                            .imm64 = splat_is_fp[z] ? 1 : 0, .label_idx = 0};
                int pos = insert_pos + scalable_ctrl_n + z;
                ir_insert_at(c, (size_t)pos, bc);
                end_idx++;
                zc_vec_shift_red(vinfo, pos, 1);
                if (vinfo->inc_instr_idx >= pos) vinfo->inc_instr_idx++;
                for (int z2 = 0; z2 < splat_n; z2++)
                    if (splat_def[z2].def_idx >= pos) splat_def[z2].def_idx++;
            }
        }

        int inc_idx = vinfo->inc_instr_idx;
        Instr *inc = ir_get(c, inc_idx);
        if (!inc) { ZC_VEC_REFUSE("transform: missing increment instruction"); return false; }
        if (inc->op == OP_INC || inc->op == OP_ADD_IMM) {
            inc->op = OP_ADD;
            inc->temp_src1 = (inc->temp_dest != TEMP_NONE) ? inc->temp_dest : (uint32_t)vinfo->loop_var_temp;
            inc->temp_src2 = (uint32_t)step_t;
            inc->imm = 0;
            inc->imm64 = 0;
        } else if (inc->op == OP_ADD) {
            if (vinfo->inc_use_src2) inc->temp_src1 = (uint32_t)step_t;
            else inc->temp_src2 = (uint32_t)step_t;
        } else {
            ZC_VEC_REFUSE("transform: unsupported increment form");
            return false;
        }
    } else {
        int inc_idx = vinfo->inc_instr_idx;
        Instr *inc = ir_get(c, inc_idx);
        if (!inc) { ZC_VEC_REFUSE("transform: missing increment instruction"); return false; }
        if (inc->op == OP_INC || inc->op == OP_ADD_IMM) {
            inc->op = OP_ADD_IMM;
            inc->temp_src1 = inc->temp_dest;
            inc->temp_src2 = inc->temp_dest;
            inc->imm = (int16_t)vec_width;
            inc->imm64 = vec_width;
        } else if (inc->op == OP_ADD) {
            uint32_t counter_src = vinfo->inc_use_src2 ? inc->temp_src2 : inc->temp_src1;
            if (inc->temp_dest == counter_src) {
                inc->op = OP_ADD_IMM;
                inc->temp_src1 = inc->temp_dest;
                inc->temp_src2 = inc->temp_dest;
                inc->imm = (int16_t)vec_width;
                inc->imm64 = vec_width;
            } else {
                int step_t = zc_alloc_temp(c);
                Instr mov_step = {
                    .op = OP_MOV_IMM,
                    .temp_dest = (uint32_t)step_t,
                    .temp_src1 = TEMP_NONE,
                    .temp_src2 = TEMP_NONE,
                    .cond = 0,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF,
                    .imm = (int16_t)vec_width,
                    .imm64 = vec_width,
                    .label_idx = 0
                };
                ir_insert_at(c, (size_t)inc_idx, mov_step);
                end_idx++;
                if (vinfo->red_load_idx >= inc_idx) vinfo->red_load_idx++;
                if (vinfo->red_store_idx >= inc_idx) vinfo->red_store_idx++;
                if (vinfo->red_arith_idx >= inc_idx) vinfo->red_arith_idx++;
                Instr *inc_after = ir_get(c, inc_idx + 1);
                if (!inc_after) { ZC_VEC_REFUSE("transform: missing increment instruction"); return false; }
                if (vinfo->inc_use_src2) inc_after->temp_src1 = (uint32_t)step_t;
                else inc_after->temp_src2 = (uint32_t)step_t;
            }
        } else {
            ZC_VEC_REFUSE("transform: unsupported increment form");
            return false;
        }
    }

    LoopCondDiamond diamonds[16];
    int diamond_count = 0;
    int v_zero = -1;
    if (vinfo->has_cond_select || need_zero_vec) {
        v_zero = zc_alloc_temp(c);
        Instr z_ins = {
            .op = OP_VXORPS,
            .temp_dest = (uint32_t)v_zero,
            .temp_src1 = (uint32_t)v_zero,
            .temp_src2 = (uint32_t)v_zero,
            .cond = 0,
            .flags_out = 0xFF,
            .flags_in = 0xFF,
            .imm = 0,
            .imm64 = 0,
            .label_idx = 0
        };
        ir_insert_at(c, (size_t)start_idx, z_ins);
        start_idx++;
        end_idx++;
        /* Sprint 616: the zero-vector insert shifts the body; splat
         * definition indices collected earlier must shift with it
         * (masked while diamond loops refused constant splats). */
        for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx >= start_idx - 1) splat_def[z].def_idx++;
        if (vinfo->inc_instr_idx >= start_idx - 1) vinfo->inc_instr_idx++;
        if (vinfo->test_instr_idx >= start_idx - 1) vinfo->test_instr_idx++;
        if (vinfo->cmp_instr_idx >= start_idx - 1) vinfo->cmp_instr_idx++;
        if (vinfo->has_cond_select)
            diamond_count = detect_loop_diamonds(c, start_idx, end_idx, vinfo->test_instr_idx, NULL, diamonds, 16);
    }

    /* Track scalar temp -> fresh untagged vector temp mapping so REG_CLASS_VEC
     * never aliases compacted REG_CLASS_GPR / REG_CLASS_XMM temp IDs. */
    static int32_t s_scalar_to_vec_map[65536];
    int32_t *scalar_to_vec_map = s_scalar_to_vec_map;
    memset(scalar_to_vec_map, 0xFF, sizeof(s_scalar_to_vec_map));

    for (int d = 0; d < diamond_count; d++) {
        uint32_t ops[4] = {
            (uint32_t)diamonds[d].then_val,
            (uint32_t)diamonds[d].else_val,
            ir_get(c, diamonds[d].cmp_idx)->temp_src1,
            ir_get(c, diamonds[d].cmp_idx)->temp_src2
        };
        int search_from[4] = {
            diamonds[d].then_end,
            (diamonds[d].else_end >= 0 ? diamonds[d].else_end : diamonds[d].end_label_idx),
            diamonds[d].cmp_idx,
            diamonds[d].cmp_idx
        };
        for (int op_idx = 0; op_idx < 4; op_idx++) {
            uint32_t t = ops[op_idx];
            if (t == TEMP_NONE || t >= 65536) continue;
            int64_t cv = 0;
            int def_k = -1;
            if (resolve_const_at(c, search_from[op_idx], t, &cv, &def_k) && cv == 0) {
                scalar_to_vec_map[t] = v_zero;
                if ((uint32_t)diamonds[d].then_val == t) diamonds[d].vec_then = v_zero;
                if ((uint32_t)diamonds[d].else_val == t) diamonds[d].vec_else = v_zero;
            }
        }
    }

    /* 2.5 Pre-classify address temps for loads and stores BEFORE modifying
     *     any instructions in the loop, avoiding mutation interference. */
    int loop_span = end_idx - start_idx + 1;
    typedef struct {
        int cls;
        int scale;
        int base_t;
        int idx_t;
    } LoopAddrInfo;
    LoopAddrInfo addr_info_buf[256];
    /* Sprint 657: div/mod expansion inserts up to 11 extra instrs per
     * body instr; addr_info entries shift with them. */
    LoopAddrInfo *addr_info = (LoopAddrInfo *)calloc(
        (size_t)loop_span * 13 + 64, sizeof(LoopAddrInfo));
    if (!addr_info) addr_info = addr_info_buf;
    memset(addr_info_buf, 0, sizeof(addr_info_buf));

    for (int i = start_idx; i <= end_idx; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
        bool is_load = (ins->op == OP_LOAD_BYTE || ins->op == OP_LOAD_16 ||
                        ins->op == OP_LOAD_32 || ins->op == OP_FLOAD ||
                        ins->op == OP_VLOADSS || ins->op == OP_VLOADSD);
        bool is_store = (ins->op == OP_STORE_BYTE || ins->op == OP_STORE_16 ||
                         ins->op == OP_STORE_32 || ins->op == OP_FSTORE ||
                         ins->op == OP_VSTORESS || ins->op == OP_VSTORESD);
        if (!is_load && !is_store) continue;
        bool is_int_st = (ins->op == OP_STORE_BYTE || ins->op == OP_STORE_16 || ins->op == OP_STORE_32);
        uint32_t addr = is_int_st ? ins->temp_src2 : ins->temp_src1;
        int sc = 0;
        int cls = classify_addr_temp(c, start_idx, end_idx, i, NULL, addr,
                                     vinfo->loop_var_temp, vinfo->counter_slot, 0, &sc, NULL, NULL);
        int base_t = -1, idx_t = -1, sc_idx = 0;
        if (cls == 2) {
            get_indexed_info(c, start_idx, end_idx, i, NULL, addr,
                             vinfo->loop_var_temp, vinfo->counter_slot, &base_t, &idx_t, &sc_idx);
        }
        int rel = i - start_idx;
        addr_info[rel].cls = cls;
        addr_info[rel].scale = sc;
        addr_info[rel].base_t = base_t;
        addr_info[rel].idx_t = idx_t;
    }

    static uint8_t splat_flag[65536];
    static uint8_t splat_runtime_flag[65536];
    memset(splat_flag, 0, sizeof(splat_flag));
    memset(splat_runtime_flag, 0, sizeof(splat_runtime_flag));
    /* Sprint 646: a splat constant defined before the loop never gets
     * visited by the body rewrite below; seed its scalar->vector map.
     * Sprint 1410: same for a runtime scalar (pre-loop temp, or a slot
     * load the rewrite keeps for scalar uses). */
    for (int z = 0; z < splat_n; z++) {
        if (splat_def[z].is_runtime) {
            uint32_t dt = splat_def[z].scalar_temp;
            if (dt < 65536) {
                scalar_to_vec_map[dt] = splat_vec[z];
                splat_flag[dt] = 1;
                splat_runtime_flag[dt] = 1;
            }
            continue;
        }
        if (splat_def[z].def_idx >= start_idx) continue;
        uint32_t dt = ir_get(c, splat_def[z].def_idx)->temp_dest;
        if (dt < 65536) {
            scalar_to_vec_map[dt] = splat_vec[z];
            splat_flag[dt] = 1;
        }
    }
    int esz = (vinfo->elem_size == 8) ? 3 : (vinfo->elem_size == 4) ? 2 : (vinfo->elem_size == 2) ? 1 : 0;

    for (int i = start_idx; i <= end_idx; i++) {
        Instr *instr = ir_get(c, i);
        if (!instr || instr->op == OP_NOP || instr->op == OP_DEAD) continue;
        bool runtime_reload = false;

        if (splat_n > 0) {
            int sidx = -1;
            for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx == i) sidx = z;
            uint32_t dt = instr->temp_dest;
            if (sidx >= 0 && dt < 65536 && !splat_def[sidx].is_runtime) {
                scalar_to_vec_map[dt] = splat_vec[sidx];
                splat_flag[dt] = 1;
                continue;
            }
            /* Sprint 1410: a runtime slot load stays scalar (other uses
             * may read the temp); a reload of the splat slot resets the
             * map, since the carrier temp may have been recycled for a
             * vector-chain result since the previous consumer. */
            if (dt < 65536 && instr->op == OP_MOV && instr->temp_src1 == TEMP_NONE) {
                for (int z = 0; z < splat_n; z++) {
                    if (splat_def[z].is_runtime &&
                        splat_def[z].scalar_temp == dt &&
                        splat_def[z].slot == instr->imm) {
                        runtime_reload = true;
                        scalar_to_vec_map[dt] = splat_vec[z];
                        splat_flag[dt] = 1;
                        splat_runtime_flag[dt] = 1;
                    }
                }
            }
            /* Sprint 1418: FP runtime-splat slot load stays scalar. */
            if (dt < 65536 && (instr->op == OP_VLOADSS || instr->op == OP_VLOADSD ||
                               instr->op == OP_FLOAD)) {
                bool fp_reload = false;
                for (int z = 0; z < splat_n; z++) {
                    if (splat_def[z].is_runtime && splat_def[z].is_fp &&
                        splat_def[z].scalar_temp == dt &&
                        vec_fp_load_is_slot(c, i, instr, splat_def[z].slot)) {
                        fp_reload = true;
                        scalar_to_vec_map[dt] = splat_vec[z];
                        splat_flag[dt] = 1;
                        splat_runtime_flag[dt] = 1;
                    }
                }
                if (fp_reload) continue;
            }
            /* An in-place extend reads its destination (temp_src1 may
             * be TEMP_NONE); it keeps the splat value, so it must not
             * clear the map before the extend handler below runs. */
            bool inplace_ext = instr->op == OP_SEXT8 || instr->op == OP_SEXT16 ||
                               instr->op == OP_SEXT32 || instr->op == OP_ZEXT8 ||
                               instr->op == OP_ZEXT16 || instr->op == OP_ZEXT32;
            if (dt < 65536 && splat_flag[dt] && !runtime_reload && !inplace_ext &&
                instr->temp_src1 != dt && instr->temp_src2 != dt) {
                scalar_to_vec_map[dt] = -1;
                splat_flag[dt] = 0;
                splat_runtime_flag[dt] = 0;
            }
        }

        if (diamond_count > 0) {
            int d_idx = -1;
            for (int d = 0; d < diamond_count; d++) {
                if (i == diamonds[d].cmp_idx || i == diamonds[d].condset_idx ||
                    i == diamonds[d].je_idx || i == diamonds[d].jmp_idx ||
                    i == diamonds[d].else_label_idx || i == diamonds[d].end_label_idx ||
                    (i >= diamonds[d].then_start && i <= diamonds[d].then_end) ||
                    (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start && i <= diamonds[d].else_end)) {
                    d_idx = d;
                    break;
                }
            }
            if (d_idx >= 0) {
                LoopCondDiamond *d = &diamonds[d_idx];
                if (i == d->cmp_idx) {
                    if (vinfo->is_avx512bw_ubmax) {
                        instr->op = OP_NOP;
                        continue;
                    }
                    Instr *cm = instr;
                    uint32_t s1 = cm->temp_src1;
                    uint32_t s2 = cm->temp_src2;
                    int vec_s1 = (s1 < 65536 && scalar_to_vec_map[s1] >= 0) ? scalar_to_vec_map[s1] : v_zero;
                    int vec_s2 = (s2 < 65536 && scalar_to_vec_map[s2] >= 0) ? scalar_to_vec_map[s2] : v_zero;
                    int v_mask = zc_alloc_temp(c);
                    d->vec_mask = v_mask;
                    cm->op = OP_V128_CMP;
                    cm->temp_dest = (uint32_t)v_mask;
                    cm->temp_src1 = (uint32_t)vec_s1;
                    cm->temp_src2 = (uint32_t)vec_s2;
                    cm->imm = (int16_t)vinfo->elem_size;
                    cm->cond = (uint8_t)d->cond;
                    cm->imm64 = (int64_t)(d->is_fp ? 1 : 0);
                    cm->label_idx = 0;
                    cm->flags_out = 0xFF; cm->flags_in = 0xFF;
                    continue;
                }
                if (i == d->condset_idx || i == d->je_idx ||
                    (d->jmp_idx >= 0 && i == d->jmp_idx) ||
                    (d->else_label_idx >= 0 && i == d->else_label_idx)) {
                    instr->op = OP_NOP;
                    continue;
                }
                if (i >= d->then_start && i <= d->then_end) {
                    if ((instr->op == OP_MOV_REG || instr->op == OP_FMOV) && (int)instr->temp_dest == d->res_temp) {
                        instr->op = OP_NOP;
                        continue;
                    }
                }
                if (d->else_start >= 0 && i >= d->else_start && i <= d->else_end) {
                    if ((instr->op == OP_MOV_REG || instr->op == OP_FMOV) && (int)instr->temp_dest == d->res_temp) {
                        instr->op = OP_NOP;
                        continue;
                    }
                }
                if (i == d->end_label_idx) {
                    int vec_then = (d->vec_then >= 0) ? d->vec_then :
                        ((d->then_val < 65536 && scalar_to_vec_map[d->then_val] >= 0) ? scalar_to_vec_map[d->then_val] : v_zero);
                    int vec_else = (d->vec_else >= 0) ? d->vec_else :
                        ((d->else_val < 65536 && scalar_to_vec_map[d->else_val] >= 0) ? scalar_to_vec_map[d->else_val] : v_zero);
                    int v_res = zc_alloc_temp(c);
                    d->vec_res = v_res;
                    bool ubmax = vinfo->is_avx512bw_ubmax;
                    instr->op = ubmax ? OP_V512_PMAXUB : OP_V128_SELECT;
                    instr->temp_dest = (uint32_t)v_res;
                    instr->temp_src1 = (uint32_t)vec_then;
                    instr->temp_src2 = (uint32_t)vec_else;
                    instr->imm64 = ubmax ? 0 : (int64_t)d->vec_mask;
                    instr->imm = ubmax ? 0 : (int16_t)vinfo->elem_size;
                    instr->label_idx = 0;
                    instr->cond = 0;
                    instr->flags_out = 0xFF; instr->flags_in = 0xFF;
                    if (d->res_temp < 65536) scalar_to_vec_map[d->res_temp] = v_res;
                    continue;
                }
            }
        }

        if (vinfo->is_reduction) {
            bool is_red_load = (i == vinfo->red_load_idx);
            bool is_red_store = (i == vinfo->red_store_idx);
            if (vinfo->reduction_slot != 0x7fffffff) {
                if (instr->op == OP_MOV && instr->temp_src1 == TEMP_NONE && instr->imm == vinfo->reduction_slot) is_red_load = true;
                if ((instr->op == OP_MOV_MEM || instr->op == OP_FSTORE) && instr->imm == vinfo->reduction_slot) is_red_store = true;
            }
            if (instr->op == OP_LOAD_32) is_red_load = false;
            if (is_red_load || is_red_store) {
                instr->op = OP_NOP;
                continue;
            }
            if (i == vinfo->red_arith_idx) {
                int vec_elem = -1;
                if (zc_temp_is_user(instr->temp_src1) && instr->temp_src1 < 65536 && scalar_to_vec_map[instr->temp_src1] >= 0) {
                    vec_elem = scalar_to_vec_map[instr->temp_src1];
                } else if (zc_temp_is_user(instr->temp_src2) && instr->temp_src2 < 65536 && scalar_to_vec_map[instr->temp_src2] >= 0) {
                    vec_elem = scalar_to_vec_map[instr->temp_src2];
                }
                int vec_op;
                if (vinfo->is_scalable) {
                    vec_op = vinfo->is_rvv ? get_rvv_op(instr->op) : get_sve_op(instr->op);
                } else {
                    vec_op = vinfo->is_reduction_fp ? (vinfo->is_double ? OP_VADDPD : OP_VADDPS) : OP_VPADDD;
                }
                instr->op = (uint16_t)vec_op;
                instr->temp_dest = (uint32_t)v_acc;
                instr->temp_src1 = (uint32_t)v_acc;
                instr->temp_src2 = (uint32_t)vec_elem;
                instr->imm = vinfo->is_scalable ? (int16_t)esz : 0;
                instr->imm64 = vinfo->is_scalable ? (vinfo->is_reduction_fp ? 1 : 0) : 0;
                instr->label_idx = 0;
                instr->cond = 0;
                instr->width = 0;
                instr->flags_out = 0xFF;
                instr->flags_in = 0xFF;
                continue;
            }
        }

        /* Scalar loads -> vector load into fresh vector temp */
        if (instr->op == OP_LOAD_BYTE || instr->op == OP_LOAD_16 ||
            instr->op == OP_LOAD_32 || instr->op == OP_FLOAD ||
            instr->op == OP_VLOADSS || instr->op == OP_VLOADSD) {
            if (!zc_temp_is_user(instr->temp_dest) || instr->temp_dest >= 65536) continue;
            uint32_t old_dest = instr->temp_dest;
            int vec_temp = zc_alloc_temp(c);

            int rel = i - start_idx;
            int cls = addr_info[rel].cls;
            int scale = addr_info[rel].scale;
            bool is_strided = (cls == 1 && scale > vinfo->elem_size);
            int load_esz = (instr->op == OP_LOAD_BYTE) ? 1 : (instr->op == OP_LOAD_16) ? 2 : (instr->op == OP_VLOADSS) ? 4 : vinfo->elem_size;

            if (vinfo->has_mixed_width && load_esz < vinfo->elem_size) {
                /* Sprint 619 widening load; sign from the scalar extend
                 * consuming the load (none = zero-extended value). */
                int sign = 0;
                for (int k = i + 1; k <= end_idx; k++) {
                    const Instr *e = ir_get(c, k);
                    if (!e) continue;
                    if ((e->op == OP_SEXT8 || e->op == OP_SEXT16) &&
                        (e->temp_src1 == old_dest || e->temp_dest == old_dest)) { sign = 1; break; }
                    if ((e->op == OP_ZEXT8 || e->op == OP_ZEXT16) &&
                        (e->temp_src1 == old_dest || e->temp_dest == old_dest)) { sign = 0; break; }
                }
                /* Sprint 680: scalable widening load (unit stride only;
                 * strided/indexed mixed scalable loops refuse in
                 * analysis), fixed-width keeps the 4-lane widen. */
                instr->op = vinfo->is_scalable
                    ? (vinfo->is_rvv ? OP_RVV_VLE_WIDEN : OP_SVE_LD1_WIDEN)
                    : OP_V128_LOAD_WIDEN;
                instr->temp_dest = (uint32_t)vec_temp;
                instr->temp_src2 = TEMP_NONE;
                instr->imm = (int16_t)scale;
                instr->imm64 = (int64_t)(load_esz | (sign << 8) | (load_esz == 4 ? (1 << 9) : 0)); /* FP bit: float->double */
            } else if (cls == 2) {
                int base_t = addr_info[rel].base_t;
                int idx_t = addr_info[rel].idx_t;
                int vec_idx = (idx_t >= 0 && idx_t < 65536) ? scalar_to_vec_map[idx_t] : -1;
                if (vec_idx >= 0) {
                    instr->op = vinfo->is_rvv ? OP_RVV_VLUXEI : OP_V128_GATHER;
                    instr->temp_dest = (uint32_t)vec_temp;
                    instr->temp_src1 = (uint32_t)base_t;
                    instr->temp_src2 = (uint32_t)vec_idx;
                    /* Sprint 1418: vluxei imm = esz code | 0x10 (element
                     * indices, emitter scales); was elem_size bytes. */
                    instr->imm = vinfo->is_rvv ? (int16_t)(esz | 0x10)
                                               : (int16_t)vinfo->elem_size;
                    instr->imm64 = 0;
                } else {
                    instr->op = OP_VLOAD;
                    instr->temp_dest = (uint32_t)vec_temp;
                    instr->temp_src2 = TEMP_NONE;
                    instr->imm64 = 0;
                }
            } else if (is_strided) {
                instr->op = OP_V128_LOAD_STRIDED;
                instr->temp_dest = (uint32_t)vec_temp;
                instr->temp_src2 = TEMP_NONE;
                instr->imm = (int16_t)scale;
                instr->imm64 = (int64_t)vinfo->elem_size;
            } else if (vinfo->is_scalable && !vinfo->has_strided_access) {
                instr->op = vinfo->is_rvv ? OP_RVV_VLE : OP_SVE_LD1;
                instr->temp_dest = (uint32_t)vec_temp;
                instr->temp_src2 = TEMP_NONE;
                instr->imm = (int16_t)esz;
                instr->imm64 = 0;
            } else {
                instr->op = is_512 ? OP_V512_LOAD : (is_256 ? OP_V256_LOAD : OP_VLOAD);
                instr->temp_dest = (uint32_t)vec_temp;
                instr->temp_src2 = TEMP_NONE;
                instr->imm64 = 0;
            }
            instr->label_idx = 0;
            instr->cond = 0; instr->width = 0; instr->alias_group = 0;
            instr->flags_out = 0xFF;
            instr->flags_in = 0xFF;
            scalar_to_vec_map[old_dest] = vec_temp;
            if (diamond_count > 0) {
                for (int d = 0; d < diamond_count; d++) {
                    if (i >= diamonds[d].then_start && i <= diamonds[d].then_end) {
                        if (old_dest == (uint32_t)diamonds[d].then_val) diamonds[d].vec_then = vec_temp;
                    }
                    if (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start && i <= diamonds[d].else_end) {
                        if (old_dest == (uint32_t)diamonds[d].else_val) diamonds[d].vec_else = vec_temp;
                    }
                }
            }
            continue;
        }

        /* Forward mapped vector values through casts and copies */
        if (instr->op == OP_CVTSS2SD || instr->op == OP_CVTSD2SS ||
            instr->op == OP_MOV_REG || instr->op == OP_FMOV) {
            if (zc_temp_is_user(instr->temp_src1) && instr->temp_src1 < 65536 &&
                scalar_to_vec_map[instr->temp_src1] >= 0 &&
                zc_temp_is_user(instr->temp_dest) && instr->temp_dest < 65536) {
                scalar_to_vec_map[instr->temp_dest] = scalar_to_vec_map[instr->temp_src1];
                splat_flag[instr->temp_dest] = splat_flag[instr->temp_src1];
                splat_runtime_flag[instr->temp_dest] = splat_runtime_flag[instr->temp_src1];
                if (diamond_count > 0) {
                    for (int d = 0; d < diamond_count; d++) {
                        if (i >= diamonds[d].then_start && i <= diamonds[d].then_end) {
                            if (instr->temp_dest == (uint32_t)diamonds[d].then_val) {
                                diamonds[d].vec_then = scalar_to_vec_map[instr->temp_src1];
                            }
                        }
                        if (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start && i <= diamonds[d].else_end) {
                            if (instr->temp_dest == (uint32_t)diamonds[d].else_val) {
                                diamonds[d].vec_else = scalar_to_vec_map[instr->temp_src1];
                            }
                        }
                    }
                }
                /* Sprint 1410: keep the scalar copy of a runtime splat
                 * for any scalar use of the destination temp. */
                if (!splat_runtime_flag[instr->temp_src1]) instr->op = OP_NOP;
                continue;
            }
            if (zc_temp_is_user(instr->temp_dest) && instr->temp_dest < 65536) {
                scalar_to_vec_map[instr->temp_dest] = -1;
                splat_flag[instr->temp_dest] = 0;
                splat_runtime_flag[instr->temp_dest] = 0;
            }
            continue;
        }

        /* Drop redundant scalar width extends on values now held in vector temps */
        if (instr->op == OP_SEXT8 || instr->op == OP_SEXT16 || instr->op == OP_SEXT32 ||
            instr->op == OP_ZEXT8 || instr->op == OP_ZEXT16 || instr->op == OP_ZEXT32) {
            uint32_t t = (instr->temp_src1 != TEMP_NONE) ? instr->temp_src1 : instr->temp_dest;
            if (zc_temp_is_user(t) && t < 65536 && scalar_to_vec_map[t] >= 0) {
                if (instr->temp_dest != TEMP_NONE && instr->temp_src1 != TEMP_NONE &&
                    instr->temp_dest < 65536 && instr->temp_dest != instr->temp_src1) {
                    scalar_to_vec_map[instr->temp_dest] = scalar_to_vec_map[instr->temp_src1];
                    splat_flag[instr->temp_dest] = splat_flag[instr->temp_src1];
                    splat_runtime_flag[instr->temp_dest] = splat_runtime_flag[instr->temp_src1];
                }
                if (!splat_runtime_flag[t]) instr->op = OP_NOP;
            }
            continue;
        }

        /* Integer negate -> 0 - x (Sprint 1418: scalable form too). */
        if (vec_rewrite_neg(c, vinfo, instr, i, v_zero, esz, is_256, is_512,
                            scalar_to_vec_map, diamonds, diamond_count))
            continue;

        /* Scalar arithmetic -> packed vector arithmetic with fresh vector temp */
        if (is_vec_arith(instr)) {
            if (zc_temp_is_user(instr->temp_dest) && instr->temp_dest < 65536 &&
                zc_temp_is_user(instr->temp_src1) && instr->temp_src1 < 65536 &&
                zc_temp_is_user(instr->temp_src2) && instr->temp_src2 < 65536) {
                int vec_src1 = scalar_to_vec_map[instr->temp_src1];
                int vec_src2 = scalar_to_vec_map[instr->temp_src2];
                /* Sprint 619 fixed-width div/mod shapes (analysis-validated):
                 * div by 1 is a copy, mod by 1 is zero, unsigned mod by a
                 * power of two is AND with the mask splat. */
                if ((instr->op == OP_DIV || instr->op == OP_MOD) && !vinfo->is_scalable &&
                    vec_src1 >= 0) {
                    int64_t cv = 0;
                    if (resolve_const(c, i, instr->temp_src2, &cv) && cv == 1) {
                        scalar_to_vec_map[instr->temp_dest] =
                            (instr->op == OP_DIV) ? vec_src1 : v_zero;
                        instr->op = OP_NOP;
                        continue;
                    }
                    if (instr->op == OP_MOD && instr->width == 12 && cv >= 2 &&
                        (cv & (cv - 1)) == 0) {
                        for (int z = 0; z < mask_n; z++)
                            if (mask_temp[z] == (int)instr->temp_src2 &&
                                mask_val[z] == (uint32_t)cv) vec_src2 = mask_vec[z];
                    }
                }
                /* Sprint 657 general div/mod by constant: expand to a
                 * magic-division sequence (signed via absolute value,
                 * mod via quotient r = n - q*d). Analysis pinned the
                 * loop to 128 bits and capped distinct divisors. */
                if ((instr->op == OP_DIV || instr->op == OP_MOD) && !vinfo->is_scalable &&
                    vec_src1 >= 0 && (instr->width == 4 || instr->width == 12)) {
                    int64_t cv = 0;
                    uint32_t d32 = 0;
                    bool general = resolve_const(c, i, instr->temp_src2, &cv) &&
                        (d32 = (uint32_t)cv) > 1 &&
                        !(instr->op == OP_MOD && instr->width == 12 && (d32 & (d32 - 1)) == 0);
                    if (general) {
                        bool uns = (instr->width == 12);
                        uint32_t ad = uns ? d32 : (d32 & 0x80000000u) ? (uint32_t)(0u - d32) : d32;
                        int magic_v = -1, divisor_v = -1;
                        for (int z = 0; z < magic_n; z++)
                            if (magic_temp[z] == (int)instr->temp_src2 && magic_width[z] == instr->width &&
                                magic_val[z] == d32) magic_v = magic_vec[z];
                        for (int z = 0; z < divs_n; z++)
                            if (divs_temp[z] == (int)instr->temp_src2 && divs_width[z] == instr->width &&
                                divs_val[z] == d32) divisor_v = divs_vec[z];
                        bool need_magic = ad > 1 && (ad & (ad - 1)) != 0;
                        if ((!need_magic || magic_v >= 0) &&
                            (instr->op == OP_DIV || divisor_v >= 0) &&
                            (uns || v_zero >= 0)) {
                            Instr seq[16]; int sn = 0;
                            int result = vec_build_magic_divmod(c, vec_src1, d32, uns,
                                instr->op == OP_MOD, magic_v, divisor_v, v_zero, seq, &sn);
                            scalar_to_vec_map[instr->temp_dest] = result;
                            for (int d = 0; d < diamond_count; d++) {
                                if (i >= diamonds[d].then_start && i <= diamonds[d].then_end &&
                                    instr->temp_dest == (uint32_t)diamonds[d].then_val) diamonds[d].vec_then = result;
                                if (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start && i <= diamonds[d].else_end &&
                                    instr->temp_dest == (uint32_t)diamonds[d].else_val) diamonds[d].vec_else = result;
                            }
                            int extra = sn - 1;
                            if (extra > 0) {
                                for (int q2 = 1; q2 < sn; q2++)
                                    ir_insert_at(c, (size_t)(i + q2), seq[q2]);
                                end_idx += extra;
                                int rel = i - start_idx;
                                memmove(&addr_info[rel + 1 + extra], &addr_info[rel + 1],
                                        (size_t)(end_idx - extra - i) * sizeof(LoopAddrInfo));
                                memset(&addr_info[rel + 1], 0, (size_t)extra * sizeof(LoopAddrInfo));
                                for (int z = 0; z < splat_n; z++) if (splat_def[z].def_idx > i) splat_def[z].def_idx += extra;
                                if (vinfo->inc_instr_idx > i) vinfo->inc_instr_idx += extra;
                                if (vinfo->test_instr_idx > i) vinfo->test_instr_idx += extra;
                                if (vinfo->cmp_instr_idx > i) vinfo->cmp_instr_idx += extra;
                                if (vinfo->red_load_idx > i) vinfo->red_load_idx += extra;
                                if (vinfo->red_store_idx > i) vinfo->red_store_idx += extra;
                                if (vinfo->red_arith_idx > i) vinfo->red_arith_idx += extra;
                                for (int d = 0; d < diamond_count; d++) {
                                    LoopCondDiamond *dm = &diamonds[d];
                                    if (dm->cmp_idx > i) dm->cmp_idx += extra;
                                    if (dm->condset_idx > i) dm->condset_idx += extra;
                                    if (dm->je_idx > i) dm->je_idx += extra;
                                    if (dm->then_start > i) dm->then_start += extra;
                                    if (dm->then_end >= i) dm->then_end += extra;
                                    if (dm->jmp_idx > i) dm->jmp_idx += extra;
                                    if (dm->else_label_idx > i) dm->else_label_idx += extra;
                                    if (dm->else_start > i) dm->else_start += extra;
                                    if (dm->else_end >= i && dm->else_end >= 0) dm->else_end += extra;
                                    if (dm->end_label_idx > i) dm->end_label_idx += extra;
                                }
                            }
                            *ir_get(c, i) = seq[0]; /* inserts may realloc */
                            i += extra;
                            continue;
                        }
                    }
                }
                /* Sprint 671: splat-by-splat arithmetic is invariant
                 * scalar math (a constant row term), not a value chain:
                 * vectorizing it leaves the scalar destination feeding
                 * the address computation unwritten. */
                if (vec_src1 >= 0 && vec_src2 >= 0 &&
                    !(splat_flag[instr->temp_src1] && splat_flag[instr->temp_src2])) {
                    bool is_fp = (instr->op == OP_FADD || instr->op == OP_FSUB || instr->op == OP_FMUL || instr->op == OP_FDIV);
                    bool is_uns_divmod = (instr->op == OP_DIV || instr->op == OP_MOD) && instr->width == 12;
                    int vec_op;
                    if (vinfo->is_scalable) {
                        vec_op = vinfo->is_rvv ? get_rvv_op(instr->op) : get_sve_op(instr->op);
                    } else if (instr->op == OP_MOD) {
                        vec_op = get_vec_op(OP_AND, vinfo->is_double, vinfo->is_int32, vinfo->is_int16, vinfo->is_int8, is_256, is_512);
                    } else {
                        vec_op = get_vec_op(instr->op, vinfo->is_double, vinfo->is_int32, vinfo->is_int16, vinfo->is_int8, is_256, is_512);
                    }
                    int vec_dest = zc_alloc_temp(c);
                    scalar_to_vec_map[instr->temp_dest] = vec_dest;
                    if (diamond_count > 0) {
                        for (int d = 0; d < diamond_count; d++) {
                            if (i >= diamonds[d].then_start && i <= diamonds[d].then_end) {
                                if (instr->temp_dest == (uint32_t)diamonds[d].then_val) diamonds[d].vec_then = vec_dest;
                            }
                            if (diamonds[d].else_start >= 0 && i >= diamonds[d].else_start && i <= diamonds[d].else_end) {
                                if (instr->temp_dest == (uint32_t)diamonds[d].else_val) diamonds[d].vec_else = vec_dest;
                            }
                        }
                    }

                    instr->op = (uint16_t)vec_op;
                    instr->temp_dest = (uint32_t)vec_dest;
                    instr->temp_src1 = (uint32_t)vec_src1;
                    instr->temp_src2 = (uint32_t)vec_src2;
                    instr->imm = vinfo->is_scalable ? (int16_t)esz : 0;
                    instr->imm64 = vinfo->is_scalable ?
                        (is_fp ? 1 : is_uns_divmod ? 2 : 0) : 0;
                    instr->label_idx = 0;
                    instr->cond = 0;
                    instr->width = 0;
                    instr->flags_out = 0xFF;
                    instr->flags_in = 0xFF;
                    continue;
                }
            }
            if (zc_temp_is_user(instr->temp_dest) && instr->temp_dest < 65536) {
                scalar_to_vec_map[instr->temp_dest] = -1;
                splat_flag[instr->temp_dest] = 0;
                splat_runtime_flag[instr->temp_dest] = 0;
            }
            continue;
        }

        /* Scalar stores -> OP_VSTORE */
        if (instr->op == OP_STORE_BYTE || instr->op == OP_STORE_16 ||
            instr->op == OP_STORE_32 || instr->op == OP_FSTORE ||
            instr->op == OP_VSTORESS || instr->op == OP_VSTORESD) {
            bool is_int_store = (instr->op == OP_STORE_BYTE || instr->op == OP_STORE_16 || instr->op == OP_STORE_32);
            uint32_t scalar_val_temp = is_int_store ? instr->temp_src1 : instr->temp_src2;
            uint32_t scalar_addr_temp = is_int_store ? instr->temp_src2 : instr->temp_src1;
            int vec_value = (scalar_val_temp < 65536) ? scalar_to_vec_map[scalar_val_temp] : -1;
            if (vec_value < 0) continue;

            int rel = i - start_idx;
            int cls = addr_info[rel].cls;
            int scale = addr_info[rel].scale;
            bool is_strided = (cls == 1 && scale > vinfo->elem_size);
            int store_esz = (instr->op == OP_STORE_BYTE) ? 1 : (instr->op == OP_STORE_16) ? 2 : (instr->op == OP_VSTORESS) ? 4 : vinfo->elem_size;

            if (vinfo->has_mixed_width && store_esz < vinfo->elem_size) {
                instr->op = vinfo->is_scalable
                    ? (vinfo->is_rvv ? OP_RVV_VSE_NARROW : OP_SVE_ST1_NARROW)
                    : OP_V128_STORE_NARROW;
                instr->temp_dest = TEMP_NONE;
                instr->temp_src1 = scalar_addr_temp;
                instr->temp_src2 = (uint32_t)vec_value;
                instr->imm = (int16_t)scale;
                instr->imm64 = (int64_t)(store_esz | (store_esz == 4 ? (1 << 8) : 0)); /* FP bit: double->float */
            } else if (cls == 2) {
                int base_t = addr_info[rel].base_t;
                int idx_t = addr_info[rel].idx_t;
                int vec_idx = (idx_t >= 0 && idx_t < 65536) ? scalar_to_vec_map[idx_t] : -1;
                if (vec_idx >= 0) {
                    instr->op = vinfo->is_rvv ? OP_RVV_VSUXEI : OP_V128_SCATTER;
                    instr->temp_dest = (uint32_t)vec_value;
                    instr->temp_src1 = (uint32_t)base_t;
                    instr->temp_src2 = (uint32_t)vec_idx;
                    /* Sprint 1418: see the indexed-load imm note. */
                    instr->imm = vinfo->is_rvv ? (int16_t)(esz | 0x10)
                                               : (int16_t)vinfo->elem_size;
                    instr->imm64 = 0;
                } else {
                    instr->op = OP_VSTORE;
                    instr->temp_dest = TEMP_NONE;
                    instr->temp_src1 = scalar_addr_temp;
                    instr->temp_src2 = (uint32_t)vec_value;
                    instr->imm64 = 0;
                }
            } else if (is_strided) {
                instr->op = OP_V128_STORE_STRIDED;
                instr->temp_dest = TEMP_NONE;
                instr->temp_src1 = scalar_addr_temp;
                instr->temp_src2 = (uint32_t)vec_value;
                instr->imm = (int16_t)scale;
                instr->imm64 = (int64_t)vinfo->elem_size;
            } else if (vinfo->is_scalable && !vinfo->has_strided_access) {
                instr->op = vinfo->is_rvv ? OP_RVV_VSE : OP_SVE_ST1;
                instr->temp_dest = TEMP_NONE;
                instr->temp_src1 = scalar_addr_temp;
                instr->temp_src2 = (uint32_t)vec_value;
                instr->imm = (int16_t)esz;
                instr->imm64 = 0;
            } else {
                instr->op = is_512 ? OP_V512_STORE : (is_256 ? OP_V256_STORE : OP_VSTORE);
                instr->temp_dest = TEMP_NONE;
                instr->temp_src1 = scalar_addr_temp;
                instr->temp_src2 = (uint32_t)vec_value;
                instr->imm64 = 0;
            }
            instr->label_idx = 0;
            instr->cond = 0; instr->width = 0; instr->alias_group = 0;
            instr->flags_out = 0xFF;
            instr->flags_in = 0xFF;
            continue;
        }

        /* Any non-vector write invalidates stale scalar->vec mapping for
         * that ID (a Sprint 1410 runtime slot reload is the splat value
         * itself, so its map survives). */
        if (!runtime_reload && zc_temp_is_user(instr->temp_dest) &&
            instr->temp_dest < 65536 &&
            instr_writes_temp(instr, instr->temp_dest)) {
            scalar_to_vec_map[instr->temp_dest] = -1;
            splat_flag[instr->temp_dest] = 0;
            splat_runtime_flag[instr->temp_dest] = 0;
        }
    }

    if (vinfo->is_reduction) {
        int ins_pos = end_idx + 1;
        Instr lbl = {
            .op = OP_LABEL,
            .temp_dest = TEMP_NONE,
            .temp_src1 = TEMP_NONE,
            .temp_src2 = TEMP_NONE,
            .label_idx = (uint16_t)red_exit_label,
            .flags_out = 0xFF,
            .flags_in = 0xFF
        };
        ir_insert_at(c, (size_t)ins_pos++, lbl);

        int scalar_red_t = zc_alloc_temp(c);
        int esz = vinfo->is_double ? 3 : (vinfo->elem_size == 2) ? 1 : (vinfo->elem_size == 1) ? 0 : 2;
        int is_fp = vinfo->is_reduction_fp ? 1 : 0;
        Instr hadd = {
            .op = OP_V128_HADD,
            .temp_dest = (uint32_t)scalar_red_t,
            .temp_src1 = (uint32_t)v_acc,
            .temp_src2 = TEMP_NONE,
            .cond = vinfo->is_sve ? 1 : 0, /* 1: reduce every SVE lane */
            .flags_out = 0xFF,
            .flags_in = 0xFF,
            /* Sprint 1418: imm bit 4 = scalable RVV accumulator (VLMAX
             * hadd); imm64 stays plain is_fp (regalloc dest class). */
            .imm = (int16_t)(esz | ((vinfo->is_scalable && vinfo->is_rvv) ? 0x10 : 0)),
            .imm64 = is_fp,
            .label_idx = 0
        };
        ir_insert_at(c, (size_t)ins_pos++, hadd);

        if (vinfo->reduction_slot != 0x7fffffff) {
            if (is_fp) {
                int addr_t = zc_alloc_temp(c);
                Instr lea = {
                    .op = OP_LEA,
                    .temp_dest = (uint32_t)addr_t,
                    .temp_src1 = TEMP_NONE,
                    .temp_src2 = TEMP_NONE,
                    .imm = (int16_t)vinfo->reduction_slot,
                    .imm64 = vinfo->reduction_slot,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, lea);

                int acc_old = zc_alloc_temp(c);
                Instr fload = {
                    .op = vinfo->is_double ? OP_VLOADSD : OP_VLOADSS,
                    .temp_dest = (uint32_t)acc_old,
                    .temp_src1 = (uint32_t)addr_t,
                    .temp_src2 = TEMP_NONE,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, fload);

                int acc_new = zc_alloc_temp(c);
                Instr fadd = {
                    .op = OP_FADD,
                    .temp_dest = (uint32_t)acc_new,
                    .temp_src1 = (uint32_t)acc_old,
                    .temp_src2 = (uint32_t)scalar_red_t,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, fadd);

                Instr fstore = {
                    .op = vinfo->is_double ? OP_VSTORESD : OP_VSTORESS,
                    .temp_dest = TEMP_NONE,
                    .temp_src1 = (uint32_t)addr_t,
                    .temp_src2 = (uint32_t)acc_new,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, fstore);
            } else {
                int acc_old = zc_alloc_temp(c);
                Instr load_m = {
                    .op = OP_MOV,
                    .temp_dest = (uint32_t)acc_old,
                    .temp_src1 = TEMP_NONE,
                    .temp_src2 = TEMP_NONE,
                    .imm = (int16_t)vinfo->reduction_slot,
                    .imm64 = vinfo->reduction_slot,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, load_m);

                int acc_new = zc_alloc_temp(c);
                Instr add_m = {
                    .op = OP_ADD,
                    .temp_dest = (uint32_t)acc_new,
                    .temp_src1 = (uint32_t)acc_old,
                    .temp_src2 = (uint32_t)scalar_red_t,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, add_m);

                Instr store_m = {
                    .op = OP_MOV_MEM,
                    .temp_dest = TEMP_NONE,
                    .temp_src1 = (uint32_t)acc_new,
                    .temp_src2 = TEMP_NONE,
                    .imm = (int16_t)vinfo->reduction_slot,
                    .imm64 = vinfo->reduction_slot,
                    .flags_out = 0xFF,
                    .flags_in = 0xFF
                };
                ir_insert_at(c, (size_t)ins_pos++, store_m);
            }
        } else if (vinfo->reduction_temp != TEMP_NONE) {
            int acc_new = zc_alloc_temp(c);
            Instr add_r = {
                .op = is_fp ? OP_FADD : OP_ADD,
                .temp_dest = (uint32_t)acc_new,
                .temp_src1 = (uint32_t)vinfo->reduction_temp,
                .temp_src2 = (uint32_t)scalar_red_t,
                .flags_out = 0xFF,
                .flags_in = 0xFF
            };
            ir_insert_at(c, (size_t)ins_pos++, add_r);

            Instr mov_r = {
                .op = OP_MOV_REG,
                .temp_dest = (uint32_t)vinfo->reduction_temp,
                .temp_src1 = (uint32_t)acc_new,
                .temp_src2 = TEMP_NONE,
                .flags_out = 0xFF,
                .flags_in = 0xFF
            };
            ir_insert_at(c, (size_t)ins_pos++, mov_r);
        }

        int target_label = vinfo->needs_peel ? rem_head_label : orig_exit_label;
        Instr jmp_target = {
            .op = OP_JMP,
            .temp_dest = TEMP_NONE,
            .temp_src1 = TEMP_NONE,
            .temp_src2 = TEMP_NONE,
            .imm = 0,
            .imm64 = 0,
            .label_idx = (uint16_t)target_label,
            .flags_out = 0xFF,
            .flags_in = 0xFF
        };
        ir_insert_at(c, (size_t)ins_pos++, jmp_target);

        c->ir.cfg.valid = false;
    }

    if (addr_info != addr_info_buf) free(addr_info);
    return true;
}
