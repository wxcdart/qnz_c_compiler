/* Vectorizer: gather/store aliasing and runtime alias-guard analysis (split from opt_vectorize.c / vec_analyze.c). */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"
#include "zero_cc/simd/vectorize/vec_alias.h"
#include "zero_cc/opt/opt_alias.h"

/* A vector loop gathers every lane before it stores any, so a gather is only
 * correct against stores that cannot alias it (scalar order would let a later
 * lane read an earlier lane's store). Without a runtime range check the loop
 * stays scalar unless TBAA proves the classes disjoint (int load vs float
 * store). */
bool vec_gather_aliases_store(unsigned gather_cls, unsigned store_cls) {
    for (int g = 0; g < 8; g++) {
        if (!(gather_cls & (1u << g))) continue;
        for (int s = 0; s < 8; s++)
            if ((store_cls & (1u << s)) &&
                zero_cc_tbaa_can_alias((TBAATypeClass)g, (TBAATypeClass)s))
                return true;
    }
    return false;
}

/* Sprint 1410/1491 alias guard: trace an indexed address to the invariant
 * base value usable before the loop: a pre-loop temp (kind 0) or a
 * private slot load (kind 3, id = slot offset), plus a constant byte
 * offset. Anything else (in-loop global, stack array, computed row base,
 * or loop-redefined temp) refuses; disjoint/identical pairs never reach here. */
static bool vec_guard_base(ZeroCCCompiler *c, int start, int end, int pos,
                           const uint8_t *skip_mask, uint32_t addr,
                           int loop_var, int32_t counter_slot, int depth,
                           int *kind_out, int64_t *id_out, int64_t *off_out) {
    if (depth > 8 || addr == TEMP_NONE) return false;
    int def = find_def_backward_in_loop(c, start, pos, skip_mask, addr);
    if (def < 0) {
        if (temp_redefined_in_span(c, start, end, skip_mask, addr)) return false;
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

/* Sprint 1491: validate and record one unknown-alias pair for runtime overlap
 * guarding before the vector loop. Supports both runtime-bound and constant-trip
 * fixed-width unit-stride loops (up to VEC_MAX_ALIAS_GUARDS pairs). Refuses
 * whenever a sound runtime guard + scalar fallback clone cannot be proven. */
bool vec_record_alias_guard_pair(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                                 int start, int end, const uint8_t *skip_mask,
                                 int loop_var, int32_t counter_slot,
                                 int pos1, uint32_t addr1, int esz1,
                                 int pos2, uint32_t addr2, int esz2,
                                 bool full_overlap, bool mixed_width, bool has_fp) {
    if (!c || !vinfo) return false;
    if (vinfo->is_scalable || vinfo->has_strided_access || vinfo->has_indexed_access)
        return false;

    if (vinfo->rt_bound) {
        /* Guard reads bound at header entry: trace a temp-only bound to its
         * slot load for reload; header writes make the temp stale there. */
        if (vinfo->bound_slot == 0x7fffffff) {
            uint32_t bt = vinfo->rt_bound_temp;
            int bpos = vinfo->cmp_instr_idx;
            for (int depth = 0; depth < 4; depth++) {
                int bd = -1;
                const Instr *bi = NULL;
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
        if (vinfo->bound_slot == 0x7fffffff) {
            for (int k = start; k <= vinfo->cmp_instr_idx; k++) {
                const Instr *ins = ir_get(c, k);
                if (ins && ins->temp_dest == vinfo->rt_bound_temp &&
                    ins->op != OP_NOP && ins->op != OP_DEAD)
                    return false;
            }
        }
        /* Sprint 1429: plain int runtime-splats keep rotated-only admission
         * (neighbor/volatile/ms_abi stay scalar). */
        if (vinfo->has_runtime_splat && !mixed_width && !has_fp &&
            vinfo->bound_slot != 0x7fffffff)
            return false;
    } else {
        /* Constant-trip loop: requires scalar clone peel shape (header test + JMP backedge). */
        if (vinfo->known_trip <= 0) return false;
        if (vinfo->test_instr_idx < start || vinfo->test_instr_idx >= end ||
            vinfo->cmp_instr_idx < start || vinfo->cmp_instr_idx > end)
            return false;
        const Instr *back = ir_get(c, end);
        if (!back || back->op != OP_JMP) return false;
    }

    int k1 = -1, k2 = -1;
    int64_t id1 = 0, id2 = 0, off1 = 0, off2 = 0;
    if (!vec_guard_base(c, start, end, pos1, skip_mask, addr1, loop_var, counter_slot, 0,
                        &k1, &id1, &off1) ||
        !vec_guard_base(c, start, end, pos2, skip_mask, addr2, loop_var, counter_slot, 0,
                        &k2, &id2, &off2))
        return false;

    /* For mixed-width pairs with non-zero counter init, shift start addresses to
     * iteration 0 so (S0 - L0) is the exact distance between accessed intervals. */
    if (vinfo->rt_init != 0 && esz1 != esz2) {
        off1 += vinfo->rt_init * (int64_t)esz1;
        off2 += vinfo->rt_init * (int64_t)esz2;
    }

    bool need_full = full_overlap || (esz1 != esz2);
    for (int i = 0; i < vinfo->alias_guard_count; i++) {
        VecAliasGuardPair *g = &vinfo->alias_guards[i];
        if (g->load_kind == k1 && g->store_kind == k2 &&
            g->load_id == id1 && g->store_id == id2 &&
            g->load_off == off1 && g->store_off == off2 &&
            g->load_esz == esz1 && g->store_esz == esz2) {
            if (need_full) g->full_overlap = true;
            vinfo->alias_guard = true;
            vinfo->needs_peel = true;
            return true;
        }
    }

    if (vinfo->alias_guard_count >= VEC_MAX_ALIAS_GUARDS) return false;
    VecAliasGuardPair *g = &vinfo->alias_guards[vinfo->alias_guard_count++];
    g->load_kind = k1;
    g->store_kind = k2;
    g->load_id = id1;
    g->store_id = id2;
    g->load_off = off1;
    g->store_off = off2;
    g->load_esz = esz1;
    g->store_esz = esz2;
    g->full_overlap = need_full;
    vinfo->alias_guard = true;
    vinfo->needs_peel = true;
    return true;
}
