/* AST Lowering - OP_CALL Machine Code Emission
 *
 * Extracted from lowering/mc/mc.c.
 */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/x86_fib_stage.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"

/* x86: should a vzeroupper precede this call? Yes when the function wrote
 * YMM/ZMM state and the call passes no YMM/ZMM argument (vzeroupper would
 * destroy it). */
bool zc_call_wants_vzeroupper(ZeroCCCompiler *c, const IRCallMeta *meta) {
    if (!c->lowering.fn_dirty_upper || !meta) return false;
    for (int f = 0; f < meta->fp_count; f++) {
        int kind = meta->fp_kinds[f];
        if (kind == ZC_FPSLOT_V256 || kind == ZC_FPSLOT_V512) return false;
    }
    return true;
}

/* Keep SP aligned even while materializing a call. AArch64's immediate
 * SP add/sub uses a 12-bit byte count; split large areas at an aligned
 * boundary instead of silently truncating. */
static void aarch64_adjust_call_stack(ZeroCCCompiler *c, int delta) {
    const int chunk = 4080;
    while (delta > chunk || delta < -chunk) {
        int step = delta > 0 ? chunk : -chunk;
        BE(c)->core.emit_stack_adjust(c, step);
        delta -= step;
    }
    BE(c)->core.emit_stack_adjust(c, delta);
}

static void stage_outgoing_slot(ZeroCCCompiler *c, bool aligned_aarch64, int reg,
                                int pos, int slot_sz, int32_t *extra_sp) {
    if (aligned_aarch64) {
        BE(c)->core.emit_store(c, reg, BE(c)->sp_reg, pos * slot_sz);
    } else {
        BE(c)->core.emit_push_reg(c, reg);
        *extra_sp += slot_sz;
    }
}

void emit_mc_call(ZeroCCCompiler *c, size_t i, const Instr *instr,
                  int32_t spill_base_offset) {
    IRCallMeta meta;
    ir_call_meta_collect(c, i, &meta);
    if (!c->asm_st.emit && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper) && zc_call_wants_vzeroupper(c, &meta))
        BE(c)->simd256->emit_v256_zeroupper(c);
    /* Extract function name from imm64 (stored as pointer during lowering) */
    const char *fn_name = (const char *)(intptr_t)instr->imm64;

    /* Collect all call arguments: args 0/1 from OP_CALL itself,
     * args 2+ from OP_CALL_ARG pseudo-instructions that follow
     * in the stream (Sprint 151c: no instr_index-keyed side
     * table). */
    int total_arg_count = (instr->temp_dest == TEMP_NONE) ? 0 : (int)instr->temp_dest;
    int call_arg_temps[IR_CALL_MAX_ARGS] = {0};
    int call_arg_is_fp[IR_CALL_MAX_ARGS] = {0};
    int call_arg_is_64[IR_CALL_MAX_ARGS] = {0};
    (void)call_arg_is_64;
    uint8_t call_arg_stack_pos[IR_CALL_MAX_ARGS] = {0};
    bool is_ms_call = (instr->alias_group & ZC_CALL_FLAG_MS_ABI) != 0;

    if (total_arg_count > 0 && instr->temp_src1 != TEMP_NONE) {
        call_arg_temps[0] = (int)instr->temp_src1;
        call_arg_is_fp[0] = instr->cond;   /* Sprint 151c: is_fp of arg 0 */
        /* Sprint 158: arg 0/1 stack positions in imm (255 = register). */
        call_arg_stack_pos[0] = (uint8_t)(instr->imm & 0xFF);
    }
    if (total_arg_count > 1 && instr->temp_src2 != TEMP_NONE) {
        call_arg_temps[1] = (int)instr->temp_src2;
        call_arg_is_fp[1] = instr->width;  /* Sprint 151c: is_fp of arg 1 */
        call_arg_stack_pos[1] = (uint8_t)((instr->imm >> 8) & 0xFF);
    }
    for (int a = 2; a < total_arg_count; a++) {
        size_t ca_idx = i + 1 + (a - 2);
        if (ca_idx >= ir_get_count(c)) break;
        const Instr *ca_instr = ir_get(c, ca_idx);
        if (ca_instr->op != OP_CALL_ARG) break;
        call_arg_temps[a] = (int)ca_instr->temp_src1;
        call_arg_is_fp[a] = ca_instr->cond;
        call_arg_stack_pos[a] = ca_instr->width;
    }

    int indirect_callee_temp = -1;
    int aarch64_sret_temp = -1;
    int chain_temp = -1;
    int arg_temps[IR_CALL_MAX_ARGS] = {0};
    int arg_is_64[IR_CALL_MAX_ARGS] = {0};
    (void)arg_is_64;
    int arg_count = 0;
    for (int a = 0; a < total_arg_count; a++) {
        if (call_arg_is_fp[a] == 2) {
            indirect_callee_temp = call_arg_temps[a];
        } else if (call_arg_is_fp[a] == 3) {
            aarch64_sret_temp = call_arg_temps[a];
        } else if (call_arg_is_fp[a] == ZC_CALL_ARG_CHAIN) {
            chain_temp = call_arg_temps[a];
        } else if (call_arg_is_fp[a] == 0 &&
                   call_arg_stack_pos[a] >= 255) {
            /* Sprint 158: only REGISTER int args go to the
             * push/pop register phase - System V memory-arg
             * chunks (pos < 255) ride the caller stack and are
             * handled by the stack-arg push loop. */
            arg_temps[arg_count] = call_arg_temps[a];
            /* Detect 64-bit integer arguments (GPR64) by checking
             * if the temp has a GPR64 register class. */
            RegClass rc = regalloc_get_class_for_temp(&c->regalloc, call_arg_temps[a]);
            if (rc == REG_CLASS_GPR64) {
                arg_is_64[arg_count] = 1;
            }
            arg_count++;
        }
    }

    /* If indirect call, save callee register into scratch_reg2 before argument setup */
    if (!fn_name && indirect_callee_temp >= 0) {
        int r_callee = regalloc_get_reg_for_temp(&c->regalloc, indirect_callee_temp);
        int sp_callee = regalloc_get_spill_slot_for_temp(&c->regalloc, indirect_callee_temp);
        if (sp_callee >= 0) {
            int32_t off = spill_base_offset + (sp_callee + 1) * 8;
            if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
        } else if (BE(c)->core.emit_mov_reg) {
            BE(c)->core.emit_mov_reg(c, BE(c)->scratch_reg2, r_callee);
        }
    }

    /* If AArch64 sret (AAPCS64), move sret buffer address into x8 (Indirect Result Location Register) */
    if (aarch64_sret_temp >= 0) {
        int r_sret = regalloc_get_reg_for_temp(&c->regalloc, aarch64_sret_temp);
        int sp_sret = regalloc_get_spill_slot_for_temp(&c->regalloc, aarch64_sret_temp);
        if (sp_sret >= 0) {
            int32_t off = spill_base_offset + (sp_sret + 1) * 8;
            if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, 8 /* x8 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
        } else if (BE(c)->core.emit_mov_reg) {
            BE(c)->core.emit_mov_reg(c, 8 /* x8 */, r_sret);
        }
    }

    /* Extract fp_reg_idx (number of float args) from call_fp_regs */
    int fp_reg_idx = (int)instr->call_fp_regs;

    /* Load float arguments from their spill slots into the FP
     * argument registers of the target ABI (xmm0..7 / d0..7 /
     * fa0..7), using the calling-convention table (x86/AArch64
     * arg regs 0..7, RISC-V fa0..fa7).
     * MUST run before the stack-argument pushes below: those
     * shift the stack pointer (n_stack*8 + stack_pad), and the
     * frame-relative slot offsets would then address the wrong
     * bytes (mispassing every float arg on 7+ int args). The
     * -S path (x86_emit_call_asm & co) emits FP args first for
     * the same reason. */
    bool have_fp_table = (meta.fp_count > 0);
    if (have_fp_table && !is_ms_call) {
        int fp_count = meta.fp_count;
        int fp_reg_cap = BE(c)->conv ? BE(c)->conv->fp_arg_reg_count : 8;
        /* AArch32 hard-float: use the lane chosen by grouped lowering, or
         * for plain scalar slots apply the same AAPCS-VFP allocation here.
         * The loader gets a D register, or 64 + the S register. */
        int vfp_place[IR_CALL_MAX_ARGS];
        bool vfp_by_abi = false;
        if (c->tgt.isa == ISA_AARCH32 && abi32_a32_fpslot_reg(meta.fp_kinds[0]) >= 0) {
            vfp_by_abi = true;
            for (int f = 0; f < fp_count; f++) vfp_place[f] = abi32_a32_fpslot_reg(meta.fp_kinds[f]);
        } else if (c->tgt.isa == ISA_AARCH32 && meta.fp_kinds[0] >= ZC_FPSLOT_F32) {
            Abi32Arg aa[ABI32_MAX_ARGS];
            int aa_count = fp_count < ABI32_MAX_ARGS ? fp_count : ABI32_MAX_ARGS;
            Abi32Assign as;
            vfp_by_abi = true;
            for (int f = 0; f < aa_count; f++) {
                aa[f] = (Abi32Arg){ meta.fp_kinds[f] == ZC_FPSLOT_F32 ? ABI32_FP32 : ABI32_FP64, 0, 0 };
                if (meta.fp_kinds[f] < ZC_FPSLOT_F32) vfp_by_abi = false;
            }
            if (vfp_by_abi && abi32_assign(ABI32_ISA_AARCH32, aa, aa_count, 0, 0, &as) == 0) {
                for (int f = 0; f < fp_count; f++) {
                    if (f >= aa_count) { vfp_place[f] = -1; continue; }
                    if (as.locs[f].kind == ABI32_LOC_VFP_S) vfp_place[f] = 64 + as.locs[f].first;
                    else if (as.locs[f].kind == ABI32_LOC_VFP_D) vfp_place[f] = as.locs[f].first;
                    else vfp_place[f] = -1;
                }
            } else vfp_by_abi = false;
        }
        /* Sprint 585: VFP placement covers up to 16 register arguments
         * (s0..s15); the legacy window stays at fp_reg_cap. */
        int fp_loop_cap = vfp_by_abi ? fp_count : fp_reg_cap;
        for (int f = 0; f < fp_count && f < fp_loop_cap; f++) {
            int32_t spill_off = meta.fp_offsets[f];
            uint8_t vkind = meta.fp_kinds[f];
            int fp_arg_reg = backend_get_fp_arg_reg(BE(c), f);
            if (fp_arg_reg < 0) fp_arg_reg = f;
            if (vfp_by_abi) {
                if (vfp_place[f] < 0) continue;
                fp_arg_reg = vfp_place[f];
                vkind = 0;
            }
            /* Load FP arg from stack slot into FP register */
            if (vkind == ZC_FPSLOT_V512 && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load)) {
                BE(c)->avx512->emit_v512_load(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -spill_off));
            } else if (vkind == ZC_FPSLOT_V256 && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load)) {
                BE(c)->simd256->emit_v256_load(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -spill_off));
            } else if (vkind == ZC_FPSLOT_V128 && (BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                BE(c)->simd128->emit_vload(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -spill_off));
            } else if ((c->tgt.isa == ISA_RISCV32 || c->tgt.isa == ISA_RISCV64) && vkind == ZC_FPSLOT_F32 &&
                       BE(c)->core.emit_vloadss_raw) {
                /* RISC-V hard-float ABI: the argument is stored as a raw
                 * 4-byte single (Sprint 115m model), so reload with flw: it
                 * reads exactly those 4 bytes and NaN-boxes the outgoing fa
                 * register as the ABI requires. The old fld read 4 bytes of
                 * adjacent frame data as the high double word and passed an
                 * unboxed value that hardware can treat as qNaN. */
                BE(c)->core.emit_vloadss_raw(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -spill_off));
            } else if (BE(c)->core.emit_load_fp) {
                BE(c)->core.emit_load_fp(c, fp_arg_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -spill_off));
            }
        }
    } else if (!is_ms_call) {
        /* Capped-table fallback: the call_fp_spills side table
         * covers only the first 64 calls of a function (see
         * lowering_state.h); for calls past the cap, load the
         * FP register args from their reload temps - the same
         * mechanism the -S emitter uses (x86_emit_call_asm).
         * Without this, functions with >64 calls pass garbage
         * FP args on the MC path while -S/JIT-via-asm work. */
        int fp_reg_cap = BE(c)->conv ? BE(c)->conv->fp_arg_reg_count : 8;
        if (fp_reg_cap > 8) fp_reg_cap = 8;
        int fp_seen = 0;
        int p_dst[8], p_src[8], p_sp[8], pending[8];
        for (int ai = 0; ai < total_arg_count && fp_seen < fp_reg_cap; ai++) {
            if (call_arg_is_fp[ai] != 1) continue;
            if (call_arg_stack_pos[ai] < 255) continue; /* FP stack arg, pushed below */
            int temp = call_arg_temps[ai];
            int fp_arg_reg = backend_get_fp_arg_reg(BE(c), fp_seen);
            if (fp_arg_reg < 0) break;
            p_dst[fp_seen] = fp_arg_reg;
            p_sp[fp_seen] = regalloc_get_spill_slot_for_temp(&c->regalloc, temp);
            p_src[fp_seen] = regalloc_get_reg_for_temp(&c->regalloc, temp);
            pending[fp_seen] = (p_sp[fp_seen] < 0 && p_src[fp_seen] >= 0 && p_src[fp_seen] != fp_arg_reg) ? 1 : 0;
            fp_seen++;
        }
        int fp_scratch = BE(c)->fp_scratch_reg1;
        for (;;) {
            int rem = 0, ready = -1;
            for (int k = 0; k < fp_seen; k++) {
                if (!pending[k]) continue;
                rem++;
                bool clobbers = false;
                for (int j = 0; j < fp_seen; j++) {
                    if (pending[j] && j != k && p_src[j] == p_dst[k]) { clobbers = true; break; }
                }
                if (!clobbers) { ready = k; break; }
            }
            if (rem == 0) break;
            if (ready >= 0) {
                if (BE(c)->core.emit_fp_mov) BE(c)->core.emit_fp_mov(c, p_dst[ready], p_src[ready]);
                pending[ready] = 0;
            } else {
                int cyc = -1;
                for (int k = 0; k < fp_seen; k++) if (pending[k]) { cyc = k; break; }
                int saved = p_dst[cyc];
                if (BE(c)->core.emit_fp_mov) {
                    BE(c)->core.emit_fp_mov(c, fp_scratch, saved);
                    BE(c)->core.emit_fp_mov(c, saved, p_src[cyc]);
                }
                pending[cyc] = 0;
                for (int j = 0; j < fp_seen; j++) {
                    if (pending[j] && p_src[j] == saved) p_src[j] = fp_scratch;
                }
            }
        }
        for (int k = 0; k < fp_seen; k++) {
            if (p_sp[k] >= 0 && BE(c)->core.emit_load_fp) {
                int32_t off = spill_base_offset + (p_sp[k] + 1) * 8;
                BE(c)->core.emit_load_fp(c, p_dst[k], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
            }
        }
    }


    /* Stack args: everything the lowering marked stack_pos < 255
     * (integer args beyond the GP registers, FP args beyond the
     * FP registers). They occupy the call stack in original
     * argument order, so push in DESCENDING stack_pos order,
     * padding to keep the stack 16-byte aligned. FP stack args
     * are re-read as their 8-byte bit pattern from the same
     * spill slot the lowering stored (their XMM temp is unused).
     * (C2b fallback without the side table: the old int-only
     * formula. */
    int int_arg_count = BE(c)->conv->int_arg_reg_count;
    int n_stack;
    int stack_meta_temp[IR_CALL_MAX_ARGS];  /* per stack slot: int arg temp, -1 for FP */
    int stack_meta_fp[IR_CALL_MAX_ARGS];    /* per stack slot: FP stream index, -1 for int */
    int stack_meta_set[IR_CALL_MAX_ARGS];   /* slot was assigned (uninit guard) */
    for (int _s = 0; _s < IR_CALL_MAX_ARGS; _s++) stack_meta_set[_s] = 0;
    /* Sprint 158 (x86-64): range memory-arg (>32-chunk >16B
     * struct value) recorded by the lowering: its chunk span
     * [range_pos, range_pos+range_count) on the caller stack
     * is loaded from the frame buffer at -range_off. The span
     * can far exceed the per-slot tables, so it is handled in
     * the push loop without a table entry. */
    int range_count = meta.range_count;
    int range_pos = meta.range_pos;
    int32_t range_off = meta.range_off;
    if (total_arg_count > 0) {
        n_stack = 0;
        int fp_seen = 0;
        int arg_limit = is_ms_call ? 240 : 255;
        for (int ai = 0; ai < total_arg_count; ai++) {
            if (call_arg_is_fp[ai] == 1) {
                int f = fp_seen++;
                int pos = call_arg_stack_pos[ai];
                if (pos < arg_limit && pos < IR_CALL_MAX_ARGS) {
                    stack_meta_temp[pos] = -1;
                    stack_meta_fp[pos] = f;
                    stack_meta_set[pos] = 1;
                    if (pos + 1 > n_stack) n_stack = pos + 1;
                }
                continue;
            }
            if (call_arg_is_fp[ai] != 0) continue;
            int pos = call_arg_stack_pos[ai];
            if (pos < arg_limit && pos < IR_CALL_MAX_ARGS) {
                stack_meta_temp[pos] = call_arg_temps[ai];
                stack_meta_fp[pos] = -1;
                stack_meta_set[pos] = 1;
                if (pos + 1 > n_stack) n_stack = pos + 1;
            }
        }
        if (range_count > 0 && range_pos + range_count > n_stack)
            n_stack = range_pos + range_count;
    } else {
        n_stack = (arg_count > int_arg_count) ? arg_count - int_arg_count : 0;
    }
    int slot_sz = zc_target_slot_size(c);
    int stack_bytes = n_stack * slot_sz;
    /* Pad the outgoing area so its base keeps the frame's alignment:
     * 16 normally, N when the frame realigns for a wide stack argument
     * (a past-window vector's callee may use an aligned vector load). */
    int out_align = (c->lowering.frame_align > 16) ? (int)c->lowering.frame_align : 16;
    int stack_pad = ((stack_bytes + out_align - 1) & ~(out_align - 1)) - stack_bytes;
    bool aligned_aarch64 = c->tgt.isa == ISA_AARCH64 && !c->asm_st.emit && !is_ms_call;
    int32_t extra_sp = 0;
    if (n_stack > 0) {
        if (aligned_aarch64) {
            /* AAPCS stack arguments still occupy contiguous 8-byte slots;
             * changing each push to 16 bytes would move every other arg. */
            extra_sp = stack_bytes + stack_pad;
            aarch64_adjust_call_stack(c, -extra_sp);
        } else if (stack_pad) {
            BE(c)->core.emit_stack_adjust(c, -stack_pad);
            extra_sp += stack_pad;
        }
        for (int pos = n_stack - 1; pos >= 0; pos--) {
            int r;
            bool fp_stack_done = false;
            if (range_count > 0 && pos >= range_pos &&
                pos < range_pos + range_count) {
                /* Sprint 158: chunk (pos - range_pos) of the
                 * block-copied range buffer lives at frame
                 * -(range_off + 8*ch) - load and push it. */
                int ch = pos - range_pos;
                /* The buffer's first byte sits at frame -range_off
                 * (the frame grows down), so chunk ch is at
                 * -range_off + 8*ch. */
                if (BE(c)->core.emit_load)
                    BE(c)->core.emit_load(c, BE(c)->scratch_reg1,
                                     zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp_at(c, -range_off + 8 * ch, extra_sp));
                stage_outgoing_slot(c, aligned_aarch64, BE(c)->scratch_reg1, pos, slot_sz, &extra_sp);
                continue;
            }
            if (pos >= IR_CALL_MAX_ARGS) continue; /* range-only span slot */
            if (!stack_meta_set[pos]) {
                /* The preallocated area already reserves every gap. */
                if (!aligned_aarch64) {
                    BE(c)->core.emit_stack_adjust(c, -slot_sz);
                    extra_sp += slot_sz;
                }
                continue;
            }
            if (stack_meta_fp[pos] >= 0) {
                /* FP stack arg: bits live in the lowering's spill
                 * slot (or, past the 64-call table cap, in the
                 * arg's reload temp). */
                if (have_fp_table) {
                    int f = stack_meta_fp[pos];
                    int32_t fslot = (f >= 0 && f < meta.fp_count) ? meta.fp_offsets[f] : 0;
                    if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -fslot, extra_sp));
                    r = BE(c)->scratch_reg1;
                } else {
                    int t = -1;
                    for (int ai = 0; ai < total_arg_count; ai++) {
                        if (call_arg_is_fp[ai] == 1 && call_arg_stack_pos[ai] == pos) {
                            t = call_arg_temps[ai];
                            break;
                        }
                    }
                    r = BE(c)->scratch_reg1;
                    if (t >= 0) {
                        int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, t);
                        if (sp >= 0) {
                            int32_t off = spill_base_offset + (sp + 1) * 8;
                            if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp));
                        } else {
                            /* Bits live in the reload temp's FP
                             * register: store them just below RSP
                             * and claim that slot (same shape as
                             * the -S emitter's FP stack args). */
                            int phys = regalloc_get_reg_for_temp(&c->regalloc, t);
                            if (phys >= 0 && BE(c)->core.emit_store_fp) {
                                int off = aligned_aarch64 ? pos * slot_sz : -slot_sz;
                                BE(c)->core.emit_store_fp(c, phys, BE(c)->sp_reg, off);
                                if (!aligned_aarch64) {
                                    BE(c)->core.emit_stack_adjust(c, -slot_sz);
                                    extra_sp += slot_sz;
                                }
                                fp_stack_done = true;
                            }
                        }
                    }
                }
            } else {
                int t = stack_meta_temp[pos];
                r = regalloc_get_reg_for_temp(&c->regalloc, t);
                int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, t);
                if (sp >= 0) {
                    int32_t off = spill_base_offset + (sp + 1) * 8;
                    if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp));
                    r = BE(c)->scratch_reg1;
                }
            }
            if (fp_stack_done) continue;
            stage_outgoing_slot(c, aligned_aarch64, r, pos, slot_sz, &extra_sp);
        }
    }

    /* Safe parallel move: push all src registers then pop into dst registers */
    if (is_ms_call) {
        static const int win64_int_regs[] = {1, 2, 8, 9};
        int ms_int_slots[4];
        int ms_int_temps[4];
        int ms_int_count = 0;
        for (int a = 0; a < total_arg_count && ms_int_count < 4; a++) {
            if (call_arg_is_fp[a] == 0) {
                int pos = call_arg_stack_pos[a];
                if (pos >= 240 && pos < 244) {
                    ms_int_temps[ms_int_count] = call_arg_temps[a];
                    ms_int_slots[ms_int_count] = pos - 240;
                    ms_int_count++;
                }
            }
        }
        for (int a = 0; a < ms_int_count; a++) {
            int r = regalloc_get_reg_for_temp(&c->regalloc, ms_int_temps[a]);
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, ms_int_temps[a]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp));
                r = BE(c)->scratch_reg1;
            }
            BE(c)->core.emit_push_reg(c, r);
            extra_sp += slot_sz;
        }
        for (int a = ms_int_count - 1; a >= 0; a--) {
            int dst_reg = win64_int_regs[ms_int_slots[a]];
            BE(c)->core.emit_pop_reg(c, dst_reg);
            extra_sp -= slot_sz;
        }
    } else if (c->tgt.isa == ISA_X86_64 && (instr->alias_group & X86_FIB_LEA_ARG)) {
        x86_fib_emit_arg(c, instr, NULL);
    } else {
        int n_args = (arg_count < int_arg_count) ? arg_count : int_arg_count;
        int chain_idx = -1;
        if (chain_temp >= 0) {
            chain_idx = n_args;
            arg_temps[n_args++] = chain_temp;
        }
        /* The scratch area lives below the outgoing stack arguments and
         * is removed before the call. Snapshot all register inputs before
         * any destination register can overwrite another argument. */
        int staging = aligned_aarch64 ? (n_args * slot_sz + 15) & ~15 : 0;
        if (staging) {
            aarch64_adjust_call_stack(c, -staging);
            extra_sp += staging;
        }
        for (int a = 0; a < n_args; a++) {
            int r = regalloc_get_reg_for_temp(&c->regalloc, arg_temps[a]);
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, arg_temps[a]);
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                if (BE(c)->core.emit_load) BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp));
                r = BE(c)->scratch_reg1;
            }
            stage_outgoing_slot(c, aligned_aarch64, r, a, slot_sz, &extra_sp);
        }
        for (int a = n_args - 1; a >= 0; a--) {
            int dst_reg = a == chain_idx ? (c->tgt.isa == ISA_AARCH32 ? 12 : 7)
                                         : backend_get_int_arg_reg(BE(c), a);
            if (dst_reg < 0) {
                /* Argument is stack-passed, skip register assignment */
                continue;
            }
            if (aligned_aarch64) {
                BE(c)->core.emit_load(c, dst_reg, BE(c)->sp_reg, a * slot_sz);
            } else {
                BE(c)->core.emit_pop_reg(c, dst_reg);
                extra_sp -= slot_sz;
            }
        }
        if (staging) {
            aarch64_adjust_call_stack(c, staging);
            extra_sp -= staging;
        }
    }

    /* System V AMD64 ABI: For variadic functions (or unprototyped/indirect
     * calls that may reach a variadic definition), %al must hold the number
     * of SSE registers used. Skip when calling a known non-variadic prototype. */
    bool need_variadic_al = !is_ms_call;
    if (fn_name) {
        const ZeroCCFunction *callee_fn = zero_cc_find_function_by_symbol(c, fn_name);
        if (callee_fn && callee_fn->has_prototype && !callee_fn->is_variadic) {
            need_variadic_al = false;
        }
    }
    if (need_variadic_al && BE(c)->core.emit_variadic_al_setup) {
        BE(c)->core.emit_variadic_al_setup(c, fp_reg_idx);
    }

    if (is_ms_call) {
        int ms_fp_slots[4];
        int ms_fp_temps[4];
        int ms_fp_count = 0;
        for (int a = 0; a < total_arg_count && ms_fp_count < 4; a++) {
            if (call_arg_is_fp[a] == 1) {
                int pos = call_arg_stack_pos[a];
                if (pos >= 240 && pos < 244) {
                    ms_fp_temps[ms_fp_count] = call_arg_temps[a];
                    ms_fp_slots[ms_fp_count] = pos - 240;
                    ms_fp_count++;
                }
            }
        }
        for (int a = 0; a < ms_fp_count; a++) {
            int sp = regalloc_get_spill_slot_for_temp(&c->regalloc, ms_fp_temps[a]);
            int r;
            if (sp >= 0) {
                int32_t off = spill_base_offset + (sp + 1) * 8;
                if (BE(c)->core.emit_load_fp) {
                    BE(c)->core.emit_load_fp(c, 15, zero_cc_frame_base_reg(c), zero_cc_frame_disp_at(c, -off, extra_sp));
                }
                r = 15;
            } else {
                r = regalloc_get_reg_for_temp(&c->regalloc, ms_fp_temps[a]);
            }
            if (BE(c)->core.emit_store_fp) BE(c)->core.emit_store_fp(c, r, BE(c)->sp_reg, -slot_sz);
            if (BE(c)->core.emit_stack_adjust) BE(c)->core.emit_stack_adjust(c, -slot_sz);
            extra_sp += slot_sz;
        }
        for (int a = ms_fp_count - 1; a >= 0; a--) {
            int dst_reg = ms_fp_slots[a];
            if (BE(c)->core.emit_load_fp) BE(c)->core.emit_load_fp(c, dst_reg, BE(c)->sp_reg, 0);
            if (BE(c)->core.emit_stack_adjust) BE(c)->core.emit_stack_adjust(c, slot_sz);
            extra_sp -= slot_sz;
        }
    }

    if (is_ms_call && BE(c)->core.emit_stack_adjust) {
        BE(c)->core.emit_stack_adjust(c, -32);
    }

    /* Caller-saved registers across calls on AArch64 (x0-x18) are
     * handled by live_range_compute() marking intervals that span
     * an OP_CALL with spans_call=true, and alloc_reg() in regalloc.h
     * restricting spans_call intervals to callee-saved registers
     * (x19-x28) or stack spill slots. */
    /* Emit the call (or sibling tail jump) */
    if (fn_name && (instr->alias_group & ZC_CALL_FLAG_SIBLING) != 0 && BE(c)->core.emit_tail_jmp != NULL) {
        if (!c->lowering.is_frameless) {
            const int *callee_saved = BE(c)->conv->callee_saved_gpr;
            int count = BE(c)->conv->callee_saved_gpr_count;
            uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
            for (int k = 0; k < count; k++) {
                int reg = callee_saved[k];
                if (!((mask >> reg) & 1u)) continue;
                int offset = BE(c)->conv->callee_save_slot_offsets[k];
                BE(c)->core.emit_load(c, reg, zero_cc_frame_base_reg(c), (int32_t)zero_cc_frame_disp(c, -offset));
            }
            if (BE(c)->core.emit_leave) {
                BE(c)->core.emit_leave(c);
            }
        }
        BE(c)->core.emit_tail_jmp(c, fn_name);
        return;
    }

    if (!fn_name && indirect_callee_temp >= 0 && BE(c)->core.emit_call_reg) {
        BE(c)->core.emit_call_reg(c, BE(c)->scratch_reg2 /* r11 */);
    } else {
        BE(c)->core.emit_call(c, fn_name);
    }

    /* Caller cleans up stack-passed arguments (and alignment pad) */
    if (is_ms_call) {
        int total_cleanup = 32 + (n_stack > 0 ? (stack_bytes + stack_pad) : 0);
        if (BE(c)->core.emit_stack_adjust) {
            BE(c)->core.emit_stack_adjust(c, total_cleanup);
        }
    } else if (n_stack > 0) {
        if (aligned_aarch64) aarch64_adjust_call_stack(c, stack_bytes + stack_pad);
        else BE(c)->core.emit_stack_adjust(c, stack_bytes + stack_pad);
    }

    /* Handle struct return (9-16 bytes) unpacking */
    if (instr->call_ret_size > 0) {
        int struct_size = (int)instr->call_ret_size;
        if (struct_size > 8 && struct_size <= 16) {
            /* Physical rdx contains upper 8 bytes */
            /* This is handled by caller store logic */
        }
    }
}
