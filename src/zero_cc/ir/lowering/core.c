/* AST Lowering - AST to Machine Code Pipeline (Coordinator)
 *
 * This file coordinates the lowering of AST to IR, live range analysis,
 * linear-scan register allocation, callee-save preservation, stack spill
 * slot lowering, and machine code generation.
 *
 * The implementation is organized into modular source files:
 *   - lowering/stmt.c: AST statement lowering to IR (lower_stmt_*, lower_node)
 *   - lowering/expr.c: AST expression lowering to IR (lower_expr)
 *   - asm_emitter.c:      IR to assembly emission (emit_ir_to_asm)
 *   - lowering/mc/mc.c:   IR to machine code emission (emit_ir_to_machine_code)
 */

#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/lowering/a64_pair.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/cx_half_abi.h"
#include "zero_cc/ir/lowering/a64_var_hfa_lower.h"
#include "zero_cc/ir/lowering/a64_hfa_ret.h"
#include "zero_cc/ir/lowering/x87_ld_convert.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/ir/lowering/a32_vfp_groups.h"
#include "zero_cc/ir/lowering/a32_param_save.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/opt/cfg.h"
#include "zero_cc/opt/opt_temp_renumber.h"
#include "zero_cc/opt/opt_fmul_isolate.h"
#include "zero_cc/opt/opt_struct_addr.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/ir/lowering/emit_allocated_ir.h"
#include "zero_cc/ir/lowering/x86_fib_loop.h"
#include "zero_cc/ir/lowering/x86_scalar_reduce.h"
#include "zero_cc/ir/lowering/struct_scalar_loop.h"
#include "zero_cc/ir/lowering/x86_scalar_copy.h"
#include "zero_cc/ir/lowering/x86_scalar_scan.h"
#include "zero_cc/ir/lowering/x86_hash_mix.h"
#include "zero_cc/ir/lowering/x86_threeway_cmp.h"
#include "zero_cc/ir/lowering/matmul_nest.h"
#include "zero_cc/ir/lowering/late_branch_tests.h"
#include "zero_cc/ir/lowering/sysv_param.h"
#include "zero_cc/ir/lowering/rv64_u32.h"

static void emit_lowered_ir(ZeroCCCompiler *c, size_t current_fn_idx, bool is_ms_fn,
                            const ISACallingConvention *orig_conv, bool struct_loop,
                            bool scalar_copy, bool fib_loop, bool scalar_scan);

/* =========================================================================
 * Sprint 37: static-local mirror
 *
 * A `static` block-scope local is a data-section object (registered in
 * the global table under sym->static_global_name) whose stack slot is a
 * per-call mirror. The prologue (before the body) copies
 * data -> slot; the single shared epilogue (every return jumps to the
 * epilogue label, and natural fallthrough reaches it) copies
 * slot -> data. All access sites remain frame-relative, and the value
 * persists across calls. Frame slots are aligned to >=8 bytes, and the
 * data allocation is rounded up to 8, so native word chunks never spill
 * into a neighbouring object.
 *
 * The global's base address is loaded ONCE per direction and each chunk
 * adds its own offset: a K-byte static costs 1 relocation instead of
 * K/word_size. c-torture execute/memclr.c (2048 statics x 88 B) hit the 32k text
 * reloc cap with the per-chunk version - the overflow was a SILENT drop
 * (unpatched imm64 = 0 -> load from address 64 -> segfault).
 * ========================================================================= */

/* =========================================================================
 * Sprint 72: pre-scan for address-taken static locals
 *
 * A `static` block-scope local is normally a data-section object mirrored
 * into a per-call stack slot (Sprint 37). That mirror is UNSOUND when the
 * object's ADDRESS is materialized in the function (address-of, array
 * decay, or a member/pointer escape): the escaped pointer must be the
 * stable data-section object, and every access (value AND address) must
 * target it - a frame-relative slot is invalid once the function returns
 * (c-torture execute/20041218-1: `static struct V v; return &v;` handed
 * out a dead stack address and the epilogue mirror-out clobbered the
 * object a callee had written).
 *
 * We therefore run a pre-scan over the body BEFORE lowering and mark every
 * static local whose address can be materialized (sym->static_addr_taken).
 * For marked statics the mirror is skipped and all accesses go to the data
 * section directly. The scan is conservative (marks whole arrays, marks on
 * any `&`), which is safe: over-marking only loses the mirror fast path.
 * ========================================================================= */
/* Copy native words: an ILP32 dereference loads four bytes.
 * Keep the existing input and output instruction order on LP64. */
/* data -> stack slot (prologue) */
static void static_local_mirror_in(ZeroCCCompiler *c, ZeroCCSym *ss) {
    size_t sz = ss->type.size ? (size_t)ss->type.size : 8;
    size_t alloc_sz = (sz + 7) & ~(size_t)7;
    bool ilp32 = zc_target_is_32bit(c);
    size_t step = ilp32 ? 4 : 8;
    int base = zc_alloc_temp(c);
    ir_emit_mov_global(c, (uint32_t)base, ss->static_global_name);
    for (size_t off = 0; off < alloc_sz; off += step) {
        int addr = base;
        if (off != 0) {
            int o = zc_alloc_temp(c);
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)off);
            addr = zc_alloc_temp(c);
            ir_emit_add(c, (uint32_t)addr, (uint32_t)base, (uint32_t)o);
        }
        int val = zc_alloc_temp(c);
        ir_emit_deref(c, val, addr);
        int sa = zc_alloc_temp(c);
        ir_emit_lea(c, sa, BE(c)->fp_reg, (int32_t)off - ss->stack_offset);
        if (ilp32) ir_emit_store_32(c, (uint32_t)val, (uint32_t)sa);
        else ir_emit_store_64(c, (uint32_t)val, (uint32_t)sa);
    }
}

/* stack slot -> data (epilogue). Plain allocator temps are fine here
 * because the caller wraps the whole block with a VREG_0 (return value)
 * save/restore through the frame - see zero_cc_lower_ast(). */
static void static_local_mirror_out(ZeroCCCompiler *c, ZeroCCSym *ss) {
    size_t sz = ss->type.size ? (size_t)ss->type.size : 8;
    size_t alloc_sz = (sz + 7) & ~(size_t)7;
    bool ilp32 = zc_target_is_32bit(c);
    size_t step = ilp32 ? 4 : 8;
    int base = zc_alloc_temp(c);
    ir_emit_mov_global(c, (uint32_t)base, ss->static_global_name);
    for (size_t off = 0; off < alloc_sz; off += step) {
        int sa = zc_alloc_temp(c);
        ir_emit_lea(c, sa, BE(c)->fp_reg, (int32_t)off - ss->stack_offset);
        int val = zc_alloc_temp(c);
        ir_emit_deref(c, val, sa);
        int addr = base;
        if (off != 0) {
            int o = zc_alloc_temp(c);
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)off);
            addr = zc_alloc_temp(c);
            ir_emit_add(c, (uint32_t)addr, (uint32_t)base, (uint32_t)o);
        }
        if (ilp32) ir_emit_store_32(c, (uint32_t)val, (uint32_t)addr);
        else ir_emit_store_64(c, (uint32_t)val, (uint32_t)addr);
    }
}

/* Phase 3a: by-reference capture takes the ADDRESS of the captured
 * enclosing local. If any nested function defined in this body captures
 * one of THIS function's parameters by reference, that parameter needs a
 * stable frame slot - parameter promotion (value kept in a vreg, no slot)
 * would make the captured address bogus. The snapshot index ci refers to
 * the enclosing function's locals at parse time, params first, so
 * ci < param_count identifies a captured parameter. */
static bool zero_cc_param_captured_by_nested(const ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    size_t fn_idx = (size_t)(fn - c->syms.functions);
    for (size_t f = 0; f < c->syms.function_count; f++) {
        const ZeroCCFunction *nf = &c->syms.functions[f];
        if (!nf->is_nested || nf->nested_enclosing_fn_idx != fn_idx) continue;
        if (!nf->nested_capture_byref) continue;
        for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
            if (nf->nested_capture_byref[ci] && ci < fn->param_count) return true;
        }
    }
    return false;
}

/* Phase 3b: true when this (nested) function's own hidden params include
 * a by-reference capture pointer. Such params must NOT be promoted: a
 * promoted param lives in a vreg holding the POINTER value, and body
 * accesses would use the vreg directly instead of dereferencing it
 * (c-torture execute/20030501-1: frameless nested fn read the enclosing
 * local's address as the local's value). */
static bool zero_cc_fn_has_capture_mirror(const ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    (void)c;
    if (!fn->is_nested || !fn->nested_capture_byref) return false;
    for (size_t ci = 0; ci < fn->nested_captured_count; ci++) {
        if (fn->nested_capture_byref[ci]) return true;
    }
    return false;
}

/* Phase 3a: true when any nested function in this body captures ANY local
 * of this function by reference. The captured locals must keep stable
 * frame slots in this function: the nested call site materializes their
 * addresses (zc_sym_addr) and the nested mirror-out writes back through
 * them - mem2reg promoting a captured local would leave both dangling.
 * Used to disable mem2reg for the enclosing function. */
static bool zero_cc_any_byref_capture(const ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    size_t fn_idx = (size_t)(fn - c->syms.functions);
    for (size_t f = 0; f < c->syms.function_count; f++) {
        const ZeroCCFunction *nf = &c->syms.functions[f];
        if (!nf->is_nested || nf->nested_enclosing_fn_idx != fn_idx) continue;
        if (!nf->nested_capture_byref) continue;
        for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
            if (nf->nested_capture_byref[ci]) return true;
        }
    }
    return false;
}

/* Single canonical reset owner for all paired [FUNC] state on ZeroCCCompiler. */
void zero_cc_reset_func_state(ZeroCCCompiler *c, size_t current_fn_idx) {
    memset(&c->lowering, 0, sizeof(c->lowering));
    c->lowering.current_func_idx = current_fn_idx;
    memset(&c->label_patcher, 0, sizeof(c->label_patcher));
    c->loc.lookup_bound = -1;
    c->asm_st.operand_count = 0;
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    c->expr.cx_valid = 0;
    c->expr.half_bits_temp = TEMP_NONE;
    c->expr.half_value_temp = TEMP_NONE;
    regalloc_init(&c->regalloc);
    regalloc_set_isa(&c->regalloc, c->tgt.isa);
    c->ir.next_temp_id = VREG_USER_START;
    c->ir.next_label = 0;
    c->opts.pgo_block_seq = 0;
    c->opts.pgo_fn_name_rodata_offset = (size_t)-1;
    label_patcher_init(&c->label_patcher);
    ir_reset(c);
}

void zero_cc_lower_ast(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef root) {
    /* The function being lowered is the most recently registered one at
     * entry (unless the caller pinned it explicitly via
     * pending_lowering_fn_idx - nested functions registered while parsing
     * the enclosing body would otherwise shadow it in c->syms.functions).
     * Body lowering can append entries to c->syms.functions afterwards
     * (builtins mapped to libc symbols register their extern during
     * lowering), so capture the identity now for the implicit-`return 0`
     * check, diagnostics, and the -dump-ir label below. */
    size_t current_fn_idx;
    if (c->syms.has_pending_lowering_fn && c->syms.pending_lowering_fn_idx < c->syms.function_count) {
        current_fn_idx = c->syms.pending_lowering_fn_idx;
    } else {
        current_fn_idx = (c->syms.function_count > 0) ? (c->syms.function_count - 1) : 0;
        while (current_fn_idx > 0 && c->syms.functions[current_fn_idx].is_prototype) {
            current_fn_idx--;
        }
    }
    c->syms.has_pending_lowering_fn = false;
    ZeroCCFunction *lowering_fn = (c->syms.function_count > 0)
        ? &c->syms.functions[current_fn_idx] : NULL;
    /* Reset all paired [FUNC] state in one place */
    zero_cc_reset_func_state(c, current_fn_idx);

    const ISACallingConvention *orig_conv = BE(c) ? BE(c)->conv : NULL;
    bool is_ms_fn = (c->tgt.isa == ISA_X86_64) && lowering_fn && (lowering_fn->is_ms_abi || c->is_win64_abi);
    if (is_ms_fn) {
        if (BE(c)) ((ZeroCCISABackend *)BE(c))->conv = x86_64_get_win64_conv();
        c->regalloc.custom_callee_saved_gpr_mask = (1u << 3) | (1u << 6) | (1u << 7) |
                                                   (1u << 12) | (1u << 13) | (1u << 14) | (1u << 15);
        if (!c->is_win64_abi) c->regalloc.call_clobbered_gpr_mask = (1u << 6) | (1u << 7);
    }
    /* Prescan AST for address-taken variables (both static locals and automatic locals) */
    zero_cc_prescan_static_addr_taken(c, arena, root);

    /* SROA candidate identification (Sprint 231):
     * Non-escaping local structs with scalar fields get independent 8-byte aligned slots */
    for (size_t i = 0; i < c->loc.count; i++) {
        ZeroCCSym *s = &c->loc.syms[i];
        if (s->is_param || s->is_static_local || s->is_vla || s->is_vla_struct) continue;
        if (s->addr_taken || s->has_bare_use || (c->opts.ext80_long_double && zc_type_has_ld_member(&s->type))) continue;
        /* Sprint 579: a by-reference captured local must keep its
         * contiguous slot - the nested body accesses the object
         * through &local, so SROA member slots would go stale
         * (uninitialized captured struct assigned inside the nested
         * function read back garbage member-wise). */
        {
            bool captured = false;
            for (size_t f = 0; f < c->syms.function_count && !captured; f++) {
                const ZeroCCFunction *nf = &c->syms.functions[f];
                if (!nf->is_nested) continue;
                /* Enclosing index is registration-order based and
                 * unreliable with several nested functions; matching
                 * by capture name may over-exclude SROA in another
                 * function (perf only), never under-exclude. */
                if (!nf->nested_capture_byref || !nf->enclosing_local_snapshot) continue;
                for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
                    if (nf->nested_capture_byref[ci] &&
                        strcmp(nf->enclosing_local_snapshot[ci].name, s->name) == 0) {
                        captured = true;
                        break;
                    }
                }
            }
            if (captured) continue;
        }
        if (s->type.tag != TYPE_STRUCT) continue;
        if (s->type.member_count == 0 || s->type.member_count > 16) continue;
        bool ok = true;
        for (size_t m = 0; m < s->type.member_count; m++) {
            ZeroTypeTag tag = s->type.members[m].tag;
            if (tag == TYPE_STRUCT || tag == TYPE_UNION || tag == TYPE_ARRAY) {
                ok = false;
                break;
            }
            /* Bit-fields need RMW on the shared unit; SROA slots drop
             * masking (c-torture 921016-1, 20031211-2, compndlit-1). */
            if (s->type.members[m].is_bitfield) { ok = false; break; }
            /* 16-byte scalar members (__int128, __float128,
             * _Decimal128) do not fit the 8-byte SROA slot model:
             * their loads/stores use the contiguous-object paths. */
            if (tag == TYPE_INT128 || tag == TYPE_UINT128 ||
                s->type.members[m].is_float128 ||
                (zc_long_double_is_binary128(c) && s->type.members[m].is_long_double) ||
                (s->type.members[m].is_decimal && s->type.members[m].size == 16)) {
                ok = false;
                break;
            }
            /* Sprint 715: a 64-bit integer member on a 32-bit target is
             * a (lo,hi) pair value; its assign/compound/atomic paths
             * (Sprint 170 guard) store through the contiguous-object
             * lvalue address while SROA reads load one word from the
             * member slot, so the stored value was dropped. Keep such
             * structs contiguous on ILP32 (double members stay SROA:
             * FLOAD/FSTORE move all 8 bytes). */
            if (zc_target_is_32bit(c) &&
                (tag == TYPE_INT64 || tag == TYPE_UINT64)) {
                ok = false;
                break;
            }
        }
        /* Sprint 998: flattened anonymous-union members share byte
         * ranges; independent SROA slots break aliasing between them
         * (a.i=41; a.j read garbage). Any member overlap keeps the
         * object contiguous. Regression
         * test/jit/anon_union_member_alias.c. */
        if (ok) {
            for (size_t a = 0; a < s->type.member_count && ok; a++) {
                for (size_t b = a + 1; b < s->type.member_count; b++) {
                    size_t a0 = s->type.members[a].offset;
                    size_t a1 = a0 + s->type.members[a].size;
                    size_t b0 = s->type.members[b].offset;
                    size_t b1 = b0 + s->type.members[b].size;
                    if (a0 < b1 && b0 < a1) { ok = false; break; }
                }
            }
        }
        if (!ok) continue;

        s->is_sroa = true;
        for (size_t m = 0; m < s->type.member_count; m++) {
            c->loc.stack_frame += 8;
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            s->sroa_offsets[m] = c->loc.stack_frame;
        }
    }

    /* Determine stack protector requirements */
    bool needs_protect = false;
    if (c->opts.stack_protector == 2) {
        /* -fstack-protector-all: protect every function */
        needs_protect = true;
    } else if (c->opts.stack_protector != 0) {
        for (size_t i = 0; i < c->loc.count; i++) {
            ZeroCCSym *s = &c->loc.syms[i];
            if (s->is_vla) {
                needs_protect = true;
                break;
            }
            if (s->type.tag == TYPE_ARRAY) {
                if (c->opts.stack_protector == 3 || s->type.size >= 8) {
                    needs_protect = true;
                    break;
                }
            }
            if (c->opts.stack_protector == 3) {
                if (zc_type_contains_array(c, &s->type)) {
                    needs_protect = true;
                    break;
                }
                if (s->addr_taken) {
                    needs_protect = true;
                    break;
                }
            }
        }
    }
    c->lowering.has_stack_protector = needs_protect;
    c->lowering.canary_stack_off = needs_protect ? c->loc.canary_offset : 0;

    /* Determine if incoming parameters can be kept directly in virtual registers (frameless leaf) */
    bool can_promote_params = false;
    if (!needs_protect && lowering_fn && !c->dwarf.enabled && !is_ms_fn) {
        ZeroCCFunction *fn = lowering_fn;
        int max_int_params = zc_target_traits(c)->max_promoted_int_params;
        if (!fn->is_variadic && !zero_cc_abi_type_uses_sret(c, &fn->return_type) &&
            c->loc.count == fn->param_count &&
            !zero_cc_ast_has_call(arena, root, NULL) &&
            !zero_cc_ast_has_asm(arena, root) &&
            !zero_cc_param_captured_by_nested(c, fn) &&
            !zero_cc_fn_has_capture_mirror(c, fn)) {
            /* Member access on a parameter (p->m / s.m) is rejected: the
             * member base-load paths read the parameter from its frame slot
             * (stack_offset, which is 0 when promoted) instead of the
             * promoted vreg -- in a frameless function that slot is the
             * caller's saved %rbp. See zero_cc_ast_member_on_param. */
            if (!zero_cc_ast_addr_of_param(arena, root, fn->param_names, (int)fn->param_count) &&
                !zero_cc_ast_member_on_param(arena, root, fn->param_names, (int)fn->param_count) &&
                !zero_cc_ast_assigns_to_param(arena, root, fn->param_names, (int)fn->param_count)) {
                can_promote_params = true;
                int chk_int = 0;
                int chk_fp = 0;
                for (size_t p = 0; p < fn->param_count && p < (size_t)c->loc.count; p++) {
                    ZeroCCSym *sym = &c->loc.syms[p];
                    if (!sym->is_param) continue;
                    /* GNU 128-bit parameters consume TWO consecutive GP
                     * argument units and the promoted-vreg model has no
                     * (lo,hi) pair form - use the frame path (chunked
                     * PARAM_SAVE_INT x2), which handles both the register
                     * window and the caller-stack overflow. */
                    if (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
                        can_promote_params = false; break;
                    }
                    /* Sprint 172 (rv32 i64 ABI): 64-bit parameters consume TWO
                     * GP argument units on rv32/aarch32 - use the frame path (is_64_scalar). */
                    if (zc_scalar_i64_pair(c, &sym->type)) {
                        can_promote_params = false; break;
                    }
                    /* Complex and HFA parameters need frame storage for their lanes. */
                    if (zero_cc_type_is_complex(&sym->type) || zc_hfa_named_layout(c, fn, sym).lanes ||
                        zc_short_vector_layout(c, &sym->type, false).lane == ZC_SHORT_VEC_A64_D) {
                        can_promote_params = false; break;
                    }
                    /* _Float16 (FP-register ABI): the promoted-vreg model
                     * holds binary16 bits in a GPR temp, but the argument
                     * arrives in an FP register - use the frame path
                     * (PARAM_SAVE_FP cond 5), like TYPE_FLOAT above. */
                    if (zc_half_fp_abi(c, &sym->type)) {
                        can_promote_params = false; break;
                    }
                    /* __bf16: same FP-register arrival as _Float16. */
                    if (zc_bf16_fp_abi(c, &sym->type)) {
                        can_promote_params = false; break;
                    }
                    /* __float128 / _Float128 / _Float64x: 16-byte FP type
                     * passed in 2 consecutive XMM registers. The promoted
                     * vreg model has no (lo,hi) pair form for FP registers
                     * - use the frame path (PARAM_SAVE_FP x2) like __int128. */
                    if (zc_zt_is_quad(c, &sym->type)) { can_promote_params = false; break; }
                    /* Sprint 526: fixed long double arrives in a SysV
                     * memory-class stack slot, not an FP register - the
                     * promoted-vreg model has no stack-slot form. */
                    if (sym->type.is_long_double && zc_abi_sysv_x87(c, false)) {
                        can_promote_params = false; break;
                    }
                    /* _Decimal128: 16-byte BID object arriving in one
                     * XMM register (SSE+SSEUP); the value is an
                     * address-form object - no promotion. */
                    if (sym->type.is_decimal && sym->type.size == 16) {
                        can_promote_params = false; break;
                    }
                    bool is_fp = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
                    if (is_fp) {
                        if (sym->type.tag == TYPE_FLOAT) { can_promote_params = false; break; }
                        if (chk_fp >= BE(c)->conv->fp_arg_reg_count) { can_promote_params = false; break; }
                        chk_fp++;
                    } else {
                        /* RV32 aggregates larger than XLEN need both incoming words.
                         * The frameless parameter promotion holds only one GPR. */
                        size_t max_agg_reg_size = c->tgt.isa == ISA_RISCV32 ? 4 : 8;
                        if ((zero_cc_type_is_struct_or_union(&sym->type) && sym->type.size > max_agg_reg_size) ||
                            (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type))) {
                            /* Multiword aggregates and vectors of any size: the value
                             * in a register has no addressable object; the
                             * per-lane / copy machinery needs the frame slot. */
                            can_promote_params = false; break;
                        }
                        if (chk_int >= max_int_params) { can_promote_params = false; break; }
                        chk_int++;
                    }
                }
            }
        }
    }

    /* C99 6.7.6.2: a VLA parameter dimension expression (e.g.
     * `int f(int i, int a[i++])`) is evaluated at entry in parameter
     * order; it may read/write earlier parameters, which requires the
     * params in frame slots - so promotion must be off. */
    if (can_promote_params && lowering_fn && lowering_fn->param_dim_exprs) {
        for (size_t p = 0; p < lowering_fn->param_count; p++) {
            if (lowering_fn->param_dim_exprs[p] != AST_NULL) {
                can_promote_params = false;
                break;
            }
        }
    }

    /* Sprint 99: nonlocal goto pairs must stay in frame slots - the
     * goto lowering and multi-level forwarding reload them by name at
     * the jump/call sites, where a promoted vreg would be dead (clobbered
     * by intervening calls). */
    if (can_promote_params && lowering_fn && lowering_fn->is_nested &&
        lowering_fn->goto_pair_count > 0) {
        can_promote_params = false;
    }

    /* C99 6.7.6.2: reserve a runtime size slot for each VLA parameter
     * (the dim value evaluated at entry below) - runtime `sizeof` on a
     * VLA param type (e.g. `sizeof(a[0])` for `char a[2][N]`) loads it
     * via NODE_VLA_SLOT. Must run before the body lowers so the frame
     * still grows - and BEFORE the param-save loop: a VLA struct
     * parameter's size word arrives as an ABI argument stored into this
     * slot during the save. */
    if (lowering_fn && lowering_fn->param_count > 0) {
        for (size_t p = 0; p < lowering_fn->param_count && p < c->loc.count; p++) {
            if (!c->loc.syms[p].is_param || c->loc.syms[p].vla_slot_off) continue;
            ZeroCCType t = c->loc.syms[p].type;
            while (t.tag == TYPE_PTR && t.base) t = *t.base;
            if (zc_type_chain_has_vla(t) &&
                (t.tag != TYPE_ARRAY || (lowering_fn->param_dim_exprs && lowering_fn->param_dim_exprs[p] != AST_NULL))) {
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                c->loc.syms[p].vla_slot_off = (int32_t)c->loc.stack_frame;
            }
        }
    }

    /* VLA struct parameters must stay in frame slots: the slot holds the
     * object pointer (member access loads it) and the size word lives in
     * a separate VLA slot - a single promoted vreg cannot model both. */
    if (can_promote_params && lowering_fn) {
        for (size_t p = 0; p < lowering_fn->param_count && p < (size_t)c->loc.count; p++) {
            ZeroCCSym *ps = &c->loc.syms[p];
            if (ps->is_param && zc_type_is_vla_struct_obj(&ps->type)) {
                can_promote_params = false;
                break;
            }
        }
    }

    bool a32_group_mode = lowering_fn && zc_group_uses_a32_vfp(c, lowering_fn->param_types,
        lowering_fn->param_count, lowering_fn->is_variadic);
    if (a32_group_mode || (lowering_fn && lowering_fn->has_variadic_chain))
        can_promote_params = false;
    if (lowering_fn && lowering_fn->has_variadic_chain) {
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        lowering_fn->variadic_chain_off = c->loc.stack_frame;
    }
    bool struct_loop_unsigned = false;
    bool struct_loop = struct_loop_match(c, arena, root, lowering_fn, is_ms_fn, &struct_loop_unsigned);
    bool scalar_copy = x86_copy_match(c, arena, root, lowering_fn, is_ms_fn);
    bool fib_loop = x86_fib_match(c, arena, root, lowering_fn, is_ms_fn);
    bool scalar_scan = x86_scan_match(c, arena, root, lowering_fn, is_ms_fn);
    if (can_promote_params || struct_loop || scalar_copy || fib_loop || scalar_scan) {
        c->loc.stack_frame = 0;
        ZeroCCFunction *fn = lowering_fn;
        int int_idx = 0;
        int fp_idx = 0;
        for (size_t p = 0; p < fn->param_count && p < (size_t)c->loc.count; p++) {
            ZeroCCSym *sym = &c->loc.syms[p];
            if (!sym->is_param) continue;
            sym->stack_offset = 0;
            sym->is_promoted = true;
            sym->promoted_vreg = zc_alloc_temp(c);
            /* Phase 3b: a by-ref capture's ABI param is a POINTER (GPR),
             * but sym->type is retyped to the pointee for body lowering -
             * a double capture would misclassify as an FP arg here. */
            bool cap_byref = (p < fn->nested_captured_count && fn->nested_capture_byref &&
                              fn->nested_capture_byref[p]);
            bool is_fp = !cap_byref && (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
            int arg_idx = is_fp ? fp_idx++ : int_idx++;
            ir_emit_param_load(c, sym->promoted_vreg, arg_idx, is_fp);
            if (!is_fp) {
                zero_cc_emit_int_extend(c, sym->promoted_vreg, &sym->type);
            }
        }
    } else if (lowering_fn) {
        ZeroCCFunction *fn = lowering_fn;
        int xmm_idx = 0;
        int int_idx = 0;
        int stack_idx = 0;
        int caller_arg_base = c->tgt.isa == ISA_RISCV64 ? zc_target_caller_arg_offset(c) : 16;
        int a32_vfp[ZC_A32_VFP_MAX];
        uint32_t a32_group_used = 0;
        bool a32_vfp_on = false, a32_double_window = false;
        bool public_args = !fn->is_nested || fn->has_variadic_chain;
        bool rv32_fixed_nested = c->tgt.isa == ISA_RISCV32 && fn->is_nested && zc_rv32_nested_forwards(fn);
        zc_a32_param_vfp(c, fn, a32_vfp, &a32_vfp_on, &a32_double_window);

        /* Struct returns that use hidden sret pointer:
         * - System V AMD64 ABI (x86-64): RDI (param_idx=0), real params start at RSI (int_idx=1)
         * - RISC-V LP64D ABI: a0 (param_idx=0), real params start at a1 (int_idx=1)
         * - AArch64 AAPCS64 ABI: x8 (Indirect Result Location Register, param_idx=8), real params start at x0 (int_idx=0) */
        ZcGroupResult group_result = zc_group_decl_result(c, &fn->return_type, is_ms_fn, zc_a32_base_pcs(c, fn->is_variadic));
        bool uses_sret = group_result.indirect;
        /* >16B struct/union params: pending hidden-pointer copies to run
         * after ALL param saves (see the branch below for why). */
        int32_t big_param_pt_off[64];
        int32_t big_param_dst_off[64];
        size_t big_param_size[64];
        int big_param_copy_count = 0;
        /* Defer caller-stack FP loads and x87 conversions until all
         * argument registers have been saved or spilled. */
        int32_t ld_convert_src[2 * ZERO_CC_MAX_PARAMS], ld_convert_dst[2 * ZERO_CC_MAX_PARAMS];
        int ld_convert_count = 0;
        const ZeroCCType *ld_param_type[64];
        int32_t ld_param_off[64];
        int ld_param_count = 0;
        int32_t fpstack_src_off[2 * ZERO_CC_MAX_PARAMS], fpstack_dst_off[2 * ZERO_CC_MAX_PARAMS];
        uint8_t fpstack_is_flt[2 * ZERO_CC_MAX_PARAMS];
        int fpstack_copy_count = 0;
        ZcA64IncomingHfas hfa_stack = {.count = 0};
        ZcRvCxParamCopy rv_cx_copy[64];
        int rv_cx_count = 0;
        bool hfa_result = zc_a64_hfa_ret(c, &fn->return_type).lanes != 0;
        if (uses_sret && !hfa_result) {
            ir_emit_param_save_int(c, group_result.save_index, fn->sret_stack_offset);
            int_idx = (int)group_result.reserved_gp;
        }

        if (is_ms_fn) {
            int ms_slot = uses_sret ? 1 : 0;
            for (size_t p = 0; p < fn->param_count && p < (size_t)c->loc.count; p++) {
                ZeroCCSym *sym = &c->loc.syms[p];
                if (!sym->is_param) continue;
                int slot = ms_slot++;
                bool ext80 = zc_zt_is_ext80(c, &sym->type) || (sym->type.is_complex && zc_zt_is_ext80(c, sym->type.base));
                /* Vectors, _Complex and __int128 follow the record rule. */
                bool record_like = zero_cc_type_is_vector(&sym->type) || zero_cc_type_is_complex(&sym->type) ||
                                   sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128;
                bool is_fp = !ext80 && !record_like &&
                             (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
                bool is_struct = ext80 || record_like || sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION;
                bool is_pass_by_ref_struct = is_struct && (sym->type.size != 1 && sym->type.size != 2 &&
                                                           sym->type.size != 4 && sym->type.size != 8);

                if (slot < 4) {
                    if (is_fp) {
                        ir_emit_param_save_fp(c, slot, sym->stack_offset, sym->type.tag == TYPE_FLOAT ? 1 : 0);
                    } else if (is_pass_by_ref_struct) {
                        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                        c->loc.stack_frame += 8;
                        int32_t pt_off = c->loc.stack_frame;
                        ir_emit_param_save_int(c, slot, pt_off);
                        if (big_param_copy_count < 64) {
                            big_param_pt_off[big_param_copy_count] = pt_off;
                            big_param_dst_off[big_param_copy_count] = sym->stack_offset;
                            big_param_size[big_param_copy_count] = sym->type.size;
                            big_param_copy_count++;
                        }
                    } else {
                        ir_emit_param_save_int(c, slot, sym->stack_offset);
                    }
                } else {
                    int32_t caller_off = 16 + slot * 8;
                    stack_idx = slot - 3; /* incoming stack args bar _Alignas realign */
                    if (is_pass_by_ref_struct) {
                        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                        c->loc.stack_frame += 8;
                        int32_t pt_off = c->loc.stack_frame;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -pt_off);
                        if (big_param_copy_count < 64) {
                            big_param_pt_off[big_param_copy_count] = pt_off;
                            big_param_dst_off[big_param_copy_count] = sym->stack_offset;
                            big_param_size[big_param_copy_count] = sym->type.size;
                            big_param_copy_count++;
                        }
                    } else {
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -sym->stack_offset);
                    }
                }
            }
        } else {
        for (size_t p = fn->has_variadic_chain ? fn->nested_captured_count : 0;
             p < fn->param_count && p < (size_t)c->loc.count; p++) {
            ZeroCCSym *sym = &c->loc.syms[p];
            if (!sym->is_param) continue;
            /* Phase 3b: a by-ref capture's ABI param is a POINTER (GPR),
             * but sym->type is retyped to the pointee for body lowering -
             * a double/float capture would misclassify as an FP arg (750:
             * group save included) and the stub placement would not match. */
            bool cap_byref = (p < fn->nested_captured_count && fn->nested_capture_byref &&
                              fn->nested_capture_byref[p]);
            if (!cap_byref && a32_group_mode && zc_a32_group_save_param(c, sym, &a32_group_used, &stack_idx, &fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt)) {
                xmm_idx += (int)zc_a32_vfp_shape(&sym->type).units; continue; /* 744 */
            }
            if (!cap_byref && (a32_group_mode || zc_a32_base_pcs(c, fn->is_variadic)) && /* 825, 1436 */
                zc_a32_group_save_composite(c, sym, &int_idx, &stack_idx, fn->is_variadic)) continue;
            ZcHfaLayout hfa = cap_byref ? (ZcHfaLayout){0} : zc_hfa_named_layout(c, fn, sym);
            if (zc_fp_record_save_named(c, hfa, sym, &hfa_stack, &xmm_idx, &stack_idx, &int_idx)) continue;
            bool a32_base_fp = zc_vfp_arg_abi(c) && zc_a32_base_pcs(c, fn->is_variadic) && public_args &&
                               !cap_byref && zc_a32_base_fp_scalar(&sym->type);
            bool is_fp = !cap_byref && !a32_base_fp &&
                         (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
            /* A _Float16 parameter arrives in an FP register (gcc ABI
             * on every target), not a GPR - see the is_half_fp branch
             * in the save chain below. Nested functions keep the internal
             * capture convention. */
            bool is_half_fp = !cap_byref && (zc_half_fp_abi(c, &sym->type) || zc_bf16_fp_abi(c, &sym->type));
            bool is_multi_chunk_struct = !cap_byref && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION ||
                                          (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type))) &&
                                         (sym->type.size > 8 || zc_abi_sysv_unaligned_record(c, &sym->type));
            /* A 128-bit integer uses the same two GP units as a 16-byte struct chunk. */
            bool is_128_scalar = !cap_byref && (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128);
            if (is_128_scalar || (!cap_byref && (zc_rv64_scalar_quad(c) || zc_rv32_scalar_quad(c)) && zc_zt_is_quad(c, &sym->type)))
                is_multi_chunk_struct = true;
            bool is_64_scalar = !cap_byref && zc_scalar_i64_pair(c, &sym->type);
            ZcShortVectorLayout a64_vec;
            ZcSysvParam sysv = ZC_SYSV_PARAM_NONE;
            if (is_multi_chunk_struct && !is_128_scalar && !zc_type_is_vla_struct_obj(&sym->type))
                sysv = zc_sysv_save_param(c, &sym->type, sym->stack_offset, is_ms_fn, caller_arg_base,
                                          &int_idx, &xmm_idx, &stack_idx);
            if (sysv != ZC_SYSV_PARAM_NONE) {
                if (sysv == ZC_SYSV_PARAM_STACK && ld_param_count < 64 &&
                    zc_type_has_ld_member(&sym->type)) {
                    ld_param_type[ld_param_count] = &sym->type;
                    ld_param_off[ld_param_count] = sym->stack_offset;
                    ld_param_count++;
                }
            } else if (!cap_byref && (!fn->is_nested || c->opts.ext80_long_double) && c->tgt.isa == ISA_X86_64 && !is_ms_fn && (sym->type.is_long_double || (zero_cc_type_is_complex(&sym->type) && sym->type.base && sym->type.base->is_long_double))) {
                /* Sprint 524/526: LD/_Complex LD param (fixed or named variadic): SysV x87 stack slot. */
                bool cx = zero_cc_type_is_complex(&sym->type); if (stack_idx & 1) stack_idx++;
                int32_t caller_off = caller_arg_base + 8 * stack_idx;
                for (int half = 0; half < (cx ? 2 : 1); half++) {
                    ld_convert_src[ld_convert_count] = caller_off + 16 * half;
                    ld_convert_dst[ld_convert_count++] = -(sym->stack_offset - 16 * half);
                }
                stack_idx += cx ? 4 : 2;
            } else if (is_64_scalar && c->tgt.isa == ISA_AARCH32 && !fn->is_variadic) {
                zc_a32_save_core_pair_param(c, sym->stack_offset, &int_idx, &stack_idx);
            } else if (is_64_scalar || (a32_base_fp && zc_scalar_layout_zt(c, &sym->type).words == 2)) {
                const Abi32A32PairRule *rule = c->tgt.isa == ISA_AARCH32 &&
                    zc_a32_base_pcs(c, fn->is_variadic) && public_args
                    ? abi32_a32_base_pair_rule(is_64_scalar ? ABI32_INT64 : ABI32_FP64) : NULL;
                ZcScalarPair pair;
                if (rule) {
                    Abi32A32Pair p = abi32_a32_take_base_pair(rule, &int_idx, &stack_idx, NULL);
                    pair = (ZcScalarPair){p.gpr, p.gpr >= 0 ? rule->words : 0, p.stack};
                } else {
                    pair = zc_scalar_arg32_pair(c, is_64_scalar && c->tgt.isa == ISA_RISCV32,
                                                BE(c)->conv->int_arg_reg_count, &int_idx, &stack_idx);
                }
                for (int w = 0; w < 2; w++) {
                    int32_t dst = sym->stack_offset - 4 * w;
                    if (w < pair.gpr_words) {
                        ir_emit_param_save_int(c, pair.gpr + w, dst);
                    } else {
                        int32_t off = zc_target_caller_arg_offset(c) + 4 * (pair.stack + w - pair.gpr_words);
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
                    }
                }
            } else if (!cap_byref && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) &&
                zc_type_is_vla_struct_obj(&sym->type)) {
                /* VLA struct parameter (GNU): two consecutive GPR units -
                 * the object pointer (stored in the sym slot; member
                 * access loads it through sym->is_vla_struct) and the
                 * total runtime size (stored in the reserved VLA slot for
                 * runtime sizeof). */
                for (int unit = 0; unit < 2; unit++) {
                    int32_t dst = (unit == 0) ? sym->stack_offset
                                               : (sym->vla_slot_off > 0 ? sym->vla_slot_off : sym->stack_offset);
                    if (int_idx < BE(c)->conv->int_arg_reg_count) {
                        ir_emit_param_save_int(c, int_idx, dst);
                        int_idx++;
                    } else {
                        int32_t caller_off = caller_arg_base + 8 * stack_idx;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
                        stack_idx++;
                    }
                }
            } else if (is_multi_chunk_struct && (sym->type.size > zero_cc_abi_agg_ref_threshold(c, sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) ||
                       /* SysV __int128 is never split (records took the shared placement). */
                       (is_128_scalar && zc_sysv_record_needs_fit(c, sym->type.size, is_ms_fn) &&
                        zc_sysv_record_spills(false, false, false, int_idx,
                                              BE(c)->conv->int_arg_reg_count, xmm_idx,
                                              BE(c)->conv->fp_arg_reg_count))) &&
                (zc_target_is_32bit(c) || !zc_abi_vector_class(c, &sym->type) ||
                 (sym->type.size > 16 && c->tgt.isa != ISA_X86_64))) {
                if (zc_target_traits(c)->pass_large_struct_by_value_on_stack) {
                    /* Sprint 158 (x86-64): a >16B struct/union parameter is
                     * a System V MEMORY argument - the caller placed the
                     * value in the CALLER STACK at this argument's order
                     * position (8-byte aligned, ceil(size/8) slots, no
                     * register consumed). Read the chunks from there; the
                     * pre-158 hidden-pointer convention only applies to the
                     * psABI ISAs (AArch64/RISC-V). */
                    /* Sprint 527: MEMORY arg keeps type alignment. */
                    ZcGroupLayout group = zc_group_layout(sym->type.size, sym->type.align, 8);
                    int slots = (int)(group.slot_align_bytes / group.unit_bytes);
                    stack_idx = (stack_idx + slots - 1) & ~(slots - 1);
                    int nch = (int)group.units;
                    for (int ch = 0; ch < nch; ch++) {
                        int32_t chunk_off = sym->stack_offset - ch * 8;
                        int32_t caller_off = caller_arg_base + 8 * stack_idx + 8 * ch;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -chunk_off);
                    }
                    stack_idx += nch;
                    if (c->tgt.isa == ISA_X86_64 && !is_ms_fn &&
                        ld_param_count < 64 && zc_type_has_ld_member(&sym->type)) {
                        ld_param_type[ld_param_count] = &sym->type;
                        ld_param_off[ld_param_count] = sym->stack_offset;
                        ld_param_count++;
                    }
                } else {
                /* psABI ABI: a >16B struct/union parameter arrives as a hidden
                 * pointer in ONE argument slot. Save the pointer into the
                 * first chunk's frame slot now (while every argument
                 * register is still live) but defer the pointer->storage
                 * copy until AFTER the whole param-save loop: the copy loop
                 * emits fresh temps that the register allocator may place in
                 * not-yet-saved argument registers (rsi/rdx/...), corrupting
                 * the later PARAM_SAVE_INTs (c-torture execute/20030914-2). */
                int32_t pt_off = sym->stack_offset;
                if (int_idx < BE(c)->conv->int_arg_reg_count) {
                    ir_emit_param_save_int(c, int_idx, pt_off);
                    int_idx++;
                } else {
                    /* Sprint 442: 32-bit targets use their own caller offset and 4-byte slots. */
                    int32_t caller_off = zc_target_is_32bit(c) ? zc_target_caller_arg_offset(c) + zc_target_slot_size(c) * stack_idx : caller_arg_base + 8 * stack_idx;
                    ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                    ir_emit_store(c, VREG_0, BE(c)->fp_reg, -pt_off);
                    stack_idx++;
                }
                if (big_param_copy_count < 64) {
                    big_param_pt_off[big_param_copy_count] = pt_off;
                    big_param_dst_off[big_param_copy_count] = sym->stack_offset;
                    big_param_size[big_param_copy_count] = sym->type.size;
                    big_param_copy_count++;
                }
                }
            } else if (!cap_byref && !fn->is_variadic && !fn->is_nested &&
                       (a64_vec = zc_short_vector_layout(c, &sym->type, false)).bytes) {
                zc_a64_save_short_vector(c, a64_vec.bytes, sym->stack_offset, &xmm_idx, &stack_idx,
                                         &fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt);
            } else if (is_multi_chunk_struct && sym->type.tag == TYPE_USER_0 &&
                       zero_cc_abi_vec512_in_zmm(c, &sym->type, is_ms_fn) &&
                       xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                /* SysV x86-64 + AVX-512F: a 64-byte vector (__m512 & co)
                 * arrives whole in one ZMM register. */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 4);
                xmm_idx++;
            } else if (is_multi_chunk_struct && sym->type.tag == TYPE_USER_0 &&
                       zero_cc_abi_vec256_in_ymm(c, &sym->type, is_ms_fn) &&
                       xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                /* SysV x86-64 + AVX: a 32-byte vector (__m256 & co) arrives
                 * whole in one YMM register. */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 3);
                xmm_idx++;
            } else if (is_multi_chunk_struct && zc_abi_vector_class(c, &sym->type) && sym->type.size == 16 &&
                       zc_target_traits(c)->pass_large_struct_by_value_on_stack &&
                       xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                /* SysV x86-64: a 16-byte vector parameter (__m128 & co) is
                 * SSE class: the whole value arrives in one XMM register
                 * (mirrors the caller's ZC_FPSLOT_V128 placement). */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 2);
                xmm_idx++;
            } else if (is_multi_chunk_struct && zc_abi_vector_class(c, &sym->type) &&
                       sym->type.size >= 16 &&
                       zc_target_traits(c)->pass_large_struct_by_value_on_stack) {
                /* SysV x86-64: a vector parameter that did not take one of
                 * the register paths above (past the SSE register window,
                 * or wider than the enabled ISAs hold in one register) is a
                 * MEMORY-class argument: the caller laid the value on its
                 * stack at this argument's order position (8-byte slots, no
                 * register consumed).  Read it back chunk by chunk; matches
                 * the caller-side big_mem_arg placement. */
                int nch = (int)((sym->type.size + 7) / 8);
                stack_idx = (stack_idx + nch - 1) & ~(nch - 1); /* type-aligned slot */
                for (int ch = 0; ch < nch; ch++) {
                    int32_t chunk_off = sym->stack_offset - ch * 8;
                    int32_t caller_off = caller_arg_base + 8 * stack_idx + 8 * ch;
                    ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                    ir_emit_store(c, VREG_0, BE(c)->fp_reg, -chunk_off);
                }
                stack_idx += nch;
            } else if (is_multi_chunk_struct && zc_rv64_scalar_quad(c) && zc_zt_is_quad(c, &sym->type)) {
                ZcRv64QuadArg slots = zc_rv64_quad_arg(&int_idx, &stack_idx,
                                                       BE(c)->conv->int_arg_reg_count, false);
                for (int w = 0; w < 2; w++) {
                    int dst = sym->stack_offset - w * 8;
                    if (w < slots.gp_words) {
                        ir_emit_param_save_int(c, slots.gp_first + w, dst);
                    } else {
                        int caller_off = caller_arg_base + 8 * (slots.stack_first + w - slots.gp_words);
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
                    }
                }
            } else if (!cap_byref && !(fn->is_nested && p < fn->nested_captured_count) &&
                       zc_sysv_sse8(c, &sym->type, is_ms_fn)) {
                bool word = sym->type.size <= 4;
                if (xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                    ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, word ? 1 : 0);
                } else {
                    if (fpstack_copy_count < 64) {
                        fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                        fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                        fpstack_is_flt[fpstack_copy_count] = word ? 1 : 0;
                        fpstack_copy_count++;
                    }
                    stack_idx++;
                }
                xmm_idx++;
            } else if (is_multi_chunk_struct) {
                int num_chunks = (int)((sym->type.size + 7) / 8);
                if (c->tgt.isa == ISA_AARCH64 && num_chunks == 2 && zc_a64_even_pair(&sym->type)) { /* C.10 */
                    if (int_idx < BE(c)->conv->int_arg_reg_count) int_idx += int_idx & 1;
                    if (int_idx >= BE(c)->conv->int_arg_reg_count) stack_idx += stack_idx & 1;
                }
                if (c->tgt.isa == ISA_AARCH64 && num_chunks == 2 && sym->type.tag != TYPE_USER_0 && !sym->type.is_vla_struct &&
                    int_idx == BE(c)->conv->int_arg_reg_count - 1) int_idx++; /* C.13 */
                if (c->tgt.isa == ISA_RISCV64 && sym->type.size == 16 && sym->type.align == 16 &&
                    !(fn->is_nested && p < fn->nested_captured_count) &&
                    int_idx >= BE(c)->conv->int_arg_reg_count) stack_idx += stack_idx & 1;
                for (int ch = 0; ch < num_chunks; ch++) {
                    int32_t chunk_off = sym->stack_offset - ch * 8;
                    if (int_idx < BE(c)->conv->int_arg_reg_count) {
                        ir_emit_param_save_int(c, int_idx, chunk_off);
                        int_idx++;
                    } else {
                        int32_t caller_off = caller_arg_base + 8 * stack_idx;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -chunk_off);
                        stack_idx++;
                    }
                }
            } else if (is_fp && zc_vfp_arg_abi(c) && zc_a32_base_pcs(c, fn->is_variadic) && public_args &&
                       zc_a32_save_var_cx_param(c, sym, &int_idx, &stack_idx)) {
            } else if (!cap_byref && zero_cc_type_is_complex(&sym->type) && sym->type.base &&
                       zc_cx_half_is_fp(c, sym->type.base->is_half) &&
                       zc_cx_half_param(c, sym->stack_offset, &xmm_idx, &stack_idx,
                           &fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt)) {
            } else if (is_fp && zero_cc_type_is_complex(&sym->type)) {
                /* psABI: _Complex float takes ONE FP register, wider parts two. */
                int32_t esz = sym->type.base ? (int32_t)sym->type.base->size : 8; if (esz != 4 && esz != 8 && esz != 16) esz = 8; /* LD stride 16 */
                ZcComplexLayout layout = zc_complex_layout(c, (size_t)esz, sym->type.size, true);
                bool is_flt = (layout.part_bytes == 4);
                if (zc_cx_rv_param_incoming(c, fn->is_nested, fn->is_variadic, esz,
                                            sym->stack_offset, xmm_idx, &int_idx, &stack_idx,
                                            rv_cx_copy, &rv_cx_count)) {
                } else if (layout.fp_units == 1) {
                    if (xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                        ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 0);
                    } else {
                        if (fpstack_copy_count < 64) {
                            fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                            fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                            fpstack_is_flt[fpstack_copy_count] = 0;
                            fpstack_copy_count++;
                        }
                        stack_idx++;
                    }
                    xmm_idx++;
                } else {
                    bool whole = zc_sysv_cx_spills(c, (size_t)esz, is_ms_fn, xmm_idx,
                                                   BE(c)->conv->fp_arg_reg_count);
                    int kept = xmm_idx;
                    if (whole) xmm_idx = BE(c)->conv->fp_arg_reg_count;
                    for (int half = 0; half < 2; half++) {
                        int32_t half_off = sym->stack_offset - (int32_t)half * esz;
                        if (xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                            ir_emit_param_save_fp(c, xmm_idx, half_off, is_flt);
                        } else if (c->tgt.isa == ISA_RISCV32 && is_flt) zc_cx32_save_word(c, half_off, &int_idx, &stack_idx);
                        else if (zc_target_is_32bit(c) && !is_flt)
                            zc_cx32_save_stack_pair(c, half_off, &stack_idx, &fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt);
                        else {
                            /* Stack half: defer the load until after the
                             * variadic spill (see fpstack_* above). */
                            if (fpstack_copy_count < 64) {
                                fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                                fpstack_dst_off[fpstack_copy_count] = half_off;
                                fpstack_is_flt[fpstack_copy_count] = is_flt ? 1 : 0;
                                fpstack_copy_count++;
                            }
                            stack_idx++;
                        }
                        xmm_idx++;
                    }
                    if (whole) xmm_idx = kept;
                }
            } else if (!cap_byref && !is_fp && (zero_cc_type_is_complex(&sym->type) ||
                                   (zc_target_is_32bit(c) && zero_cc_type_is_struct_or_union(&sym->type) &&
                                    sym->type.size > 4 && sym->type.size <= 8) ||
                                   /* Sprint 1022: RISC-V32 vec8 parameter is
                                    * two core words; save both lanes. */
                                   (c->tgt.isa == ISA_RISCV32 && zero_cc_type_is_vector(&sym->type) &&
                                    sym->type.size > 4 && sym->type.size <= 8))) {
                /* Integer complex parameter: <= 8 bytes fits one GPR, 16 bytes takes
                 * two (real then imag). On 32-bit targets, char/short included (1471),
                 * every 4-byte word is its own register or stack word, real first. */
                bool cx32 = zc_target_is_32bit(c);
                /* Sprint 1022: AAPCS32 align-8 composite starts on an
                 * even core register (r2/r3 after an sret r0) or an
                 * even stack word; skip the dummy word. */
                if (c->tgt.isa == ISA_AARCH32 && zero_cc_type_is_struct_or_union(&sym->type) &&
                    zc_a32_dword_aligned(&sym->type) && sym->type.size > 4 && sym->type.size <= 8) {
                    if ((int_idx & 1) && int_idx < BE(c)->conv->int_arg_reg_count) int_idx++;
                    if (int_idx >= BE(c)->conv->int_arg_reg_count && (stack_idx & 1)) stack_idx++;
                }
                if (c->tgt.isa == ISA_RISCV32 &&
                    (zero_cc_type_is_struct_or_union(&sym->type) || zero_cc_type_is_vector(&sym->type)) &&
                    zc_rv32_dword_aligned(&sym->type) && sym->type.size > 4 && sym->type.size <= 8 &&
                    int_idx >= BE(c)->conv->int_arg_reg_count && (stack_idx & 1))
                    stack_idx++;
                /* AAPCS32 C.5: no r3/stack split after a VFP overflow. */
                if (c->tgt.isa == ISA_AARCH32 &&
                    (zero_cc_type_is_struct_or_union(&sym->type) || zero_cc_type_is_complex(&sym->type)) &&
                    sym->type.size > 4 && int_idx == 3 && stack_idx > 0) int_idx = 4;
                int cx_chunk = cx32 ? 4 : 8;
                int num_chunks = (int)((sym->type.size + (size_t)cx_chunk - 1) / (size_t)cx_chunk);
                int cx_resume = zc_cx_int_pair_reserve(c, sym->type.size, is_ms_fn, &int_idx,
                                                       BE(c)->conv->int_arg_reg_count);
                for (int ch = 0; ch < num_chunks; ch++) {
                    int32_t chunk_off = sym->stack_offset - ch * cx_chunk;
                    if (int_idx < BE(c)->conv->int_arg_reg_count) {
                        ir_emit_param_save_int(c, int_idx, chunk_off);
                        int_idx++;
                    } else {
                        int32_t caller_off = cx32 ? zc_target_caller_arg_offset(c) + zc_target_slot_size(c) * stack_idx : caller_arg_base + 8 * stack_idx;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -chunk_off);
                        stack_idx++;
                    }
                }
                if (cx_resume >= 0) int_idx = cx_resume;
            } else if (is_half_fp) {
                /* _Float16: the bits arrive in the next XMM register (cond 5 saves
                 * 2 bytes) or an 8-byte slot of the shared FP stack stream. */
                if ((c->tgt.isa == ISA_AARCH32 && zc_a32_base_pcs(c, fn->is_variadic)) ||
                    ((c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) &&
                     xmm_idx >= BE(c)->conv->fp_arg_reg_count)) {
                    /* AAPCS base PCS: in a variadic function every named
                     * parameter, _Float16/__bf16 included, arrives in the
                     * core register/stack word stream, not an S lane (the
                     * VFP variant applies to fixed prototypes only). Save
                     * the whole word: the object's 2 bytes are its low
                     * half and the slot's 8-byte rounding absorbs the
                     * rest; body reads are 2-byte loads. */
                    if (int_idx < BE(c)->conv->int_arg_reg_count) {
                        ir_emit_param_save_int(c, int_idx, sym->stack_offset);
                        int_idx++;
                    } else {
                        int32_t caller_off = zc_target_caller_arg_offset(c) +
                                             zc_target_slot_size(c) * stack_idx;
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -sym->stack_offset);
                        stack_idx++;
                    }
                    continue;
                } else if (xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                    ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 5);
                } else {
                    if (fpstack_copy_count < 64) {
                        fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                        fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                        fpstack_is_flt[fpstack_copy_count] = 0;
                        fpstack_copy_count++;
                    }
                    stack_idx++;
                }
                xmm_idx++;
            } else if (!cap_byref && sym->type.is_decimal && sym->type.size == 16 && zc_dec_active(c) &&
                       xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                /* _Decimal128 parameter: the whole 16-byte BID
                 * pattern arrives in ONE XMM register (SSE+SSEUP),
                 * like __float128 - width code 2 saves all 16 bytes
                 * into the parameter's frame object. */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 2);
                xmm_idx++;
            } else if (!cap_byref && sym->type.is_decimal && sym->type.size == 16 && zc_dec_active(c)) {
                /* _Decimal128 past the FP register window: 2 stack
                 * slots at a 16-byte-aligned position in the shared
                 * stack stream (mirrors the __float128 placement). */
                stack_idx = (stack_idx + 1) & ~1;
                if (fpstack_copy_count < 64) {
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx + 8;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset - 8;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                }
                stack_idx += 2;
                xmm_idx++;
            } else if (!cap_byref && a32_group_mode && sym->type.is_float128) {
                zc_a32_group_save_f128(c, sym, &a32_group_used, &stack_idx, &fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt);
                xmm_idx += 2;
            } else if (!cap_byref && zc_zt_is_quad(c, &sym->type) &&
                       xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                /* __float128 / _Float128 / _Float64x parameter (quad
                 * model, x86-64): under gcc's System V ABI the whole
                 * 16-byte value arrives in ONE XMM register (SSE+SSEUP)
                 * - width code 2 saves all 16 bytes into the parameter's
                 * frame object, the same placement as a __m128 param. */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 2);
                xmm_idx++;
            } else if (!cap_byref && zc_zt_is_quad(c, &sym->type)) {
                /* Quad model, past the FP register window: 2 stack
                 * slots at a 16-byte-aligned position in the shared
                 * stack stream (mirrors the caller's stack placement). */
                stack_idx = (stack_idx + 1) & ~1;
                if (fpstack_copy_count < 64) {
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx + 8;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset - 8;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                }
                stack_idx += 2;
                xmm_idx++;
            } else if (!cap_byref && sym->type.is_float128 && xmm_idx + 1 < BE(c)->conv->fp_arg_reg_count) {
                /* __float128 / _Float128 / _Float64x parameter (legacy
                 * double model, non-x86-64 targets): 16 bytes = 2
                 * consecutive FP registers. Save low 8 bytes (the double
                 * value model) in xmmN, high 8 bytes (zero) in xmmN+1. */
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, 0);
                ir_emit_param_save_fp(c, xmm_idx + 1, sym->stack_offset - 8, 0);
                xmm_idx += 2;
            } else if (!cap_byref && sym->type.is_float128) {
                /* Past the FP register window: 2 stack slots. */
                if (fpstack_copy_count < 64) {
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx + 8;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset - 8;
                    fpstack_is_flt[fpstack_copy_count] = 0;
                    fpstack_copy_count++;
                }
                stack_idx += 2;
                xmm_idx += 2;
            } else if (is_fp && a32_vfp_on && xmm_idx < ZC_A32_VFP_MAX && a32_vfp[xmm_idx] >= 0) {
                int pl = a32_vfp[xmm_idx];
                if (pl >= 64) ir_emit_param_save_fp(c, pl - 64, sym->stack_offset, 6);
                else ir_emit_param_save_fp(c, pl, sym->stack_offset, 0);
                xmm_idx++;
            } else if (is_fp && a32_vfp_on && xmm_idx < ZC_A32_VFP_MAX && a32_vfp[xmm_idx] == -1) {
                /* Sprint 585: plain AAPCS-VFP argument past the s0..s15
                 * lanes (or a double with no aligned pair left): the
                 * caller stacked it in the shared word stream - a float
                 * in one 4-byte slot, a double in an 8-aligned pair.
                 * Deferred like the other caller-stack FP copies. */
                if (sym->type.tag == TYPE_FLOAT) {
                    if (fpstack_copy_count < ZERO_CC_MAX_PARAMS) {
                        fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 4 * stack_idx;
                        fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                        fpstack_is_flt[fpstack_copy_count++] = 1;
                    }
                    stack_idx++;
                } else {
                    if (stack_idx & 1) stack_idx++;
                    if (fpstack_copy_count < ZERO_CC_MAX_PARAMS) {
                        fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 4 * stack_idx;
                        fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                        fpstack_is_flt[fpstack_copy_count++] = 0;
                    }
                    stack_idx += 2;
                }
                xmm_idx++;
            } else if (is_fp && xmm_idx < BE(c)->conv->fp_arg_reg_count) {
                ir_emit_param_save_fp(c, xmm_idx, sym->stack_offset, sym->type.tag == TYPE_FLOAT ? 1 : 0);
                xmm_idx++;
            } else if (is_fp && c->tgt.isa == ISA_RISCV64 && !fn->is_nested &&
                       zc_rv64_named_fp(&sym->type)) {
                if (int_idx < BE(c)->conv->int_arg_reg_count) {
                    ir_emit_param_save_int(c, int_idx++, sym->stack_offset);
                } else {
                    int bits = zc_alloc_temp(c);
                    ir_emit_load(c, bits, BE(c)->fp_reg, zc_target_caller_arg_offset(c) + 8 * stack_idx++);
                    ir_emit_store(c, bits, BE(c)->fp_reg, -sym->stack_offset);
                }
                xmm_idx++;
            } else if (is_fp && c->tgt.isa == ISA_RISCV32 && sym->type.tag == TYPE_FLOAT &&
                       (public_args || rv32_fixed_nested)) {
                /* Keep the raw single-precision bits in the integer stream. */
                Abi32Rv32Word place = abi32_rv32_take_named_word(&int_idx, &stack_idx,
                                                               BE(c)->conv->int_arg_reg_count);
                if (place.gpr >= 0) {
                    ir_emit_param_save_int(c, place.gpr, sym->stack_offset);
                } else {
                    int32_t src = zc_target_caller_arg_offset(c) + 4 * place.stack;
                    int word = zc_alloc_temp(c);
                    ir_emit_load(c, word, BE(c)->fp_reg, src);
                    ir_emit_store(c, word, BE(c)->fp_reg, -sym->stack_offset);
                }
                xmm_idx++;
            } else if (is_fp && (a32_double_window || c->tgt.isa == ISA_RISCV32) &&
                       sym->type.tag == TYPE_DOUBLE && !sym->type.is_long_double &&
                       (public_args || rv32_fixed_nested)) {
                /* Mirror the caller's named-double overflow word stream. */
                int cap = BE(c)->conv->int_arg_reg_count;
                bool rv32 = c->tgt.isa == ISA_RISCV32;
                bool shared = rv32 && cap == ABI32_RV32_CORE_REGS &&
                              !sym->type.is_decimal && !sym->type.is_complex && !sym->type.is_float128;
                Abi32Rv32Pair pair = {0};
                if (shared) pair = abi32_rv32_take_named_scalar_pair(&int_idx, &stack_idx);
                if (shared ? !pair.gpr_words : (!rv32 || int_idx >= cap)) {
                    if (!shared && (stack_idx & 1)) stack_idx++;
                    int first_stack = shared ? pair.stack : stack_idx;
                    /* Preserve later register args before loading from the caller stack. */
                    if (fpstack_copy_count < 64) {
                        fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 4 * first_stack;
                        fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                        fpstack_is_flt[fpstack_copy_count++] = 0;
                    }
                    if (!shared) stack_idx += 2;
                } else {
                    int first_gp = shared ? pair.gpr : int_idx++;
                    ir_emit_param_save_int(c, first_gp, sym->stack_offset);
                    if (shared ? pair.gpr_words == 2 : int_idx < cap) {
                        int second_gp = shared ? pair.gpr + 1 : int_idx++;
                        ir_emit_param_save_int(c, second_gp, sym->stack_offset - 4);
                    } else {
                        int first_stack = shared ? pair.stack : stack_idx++;
                        int32_t src = zc_target_caller_arg_offset(c) + 4 * first_stack;
                        int word = zc_alloc_temp(c);
                        ir_emit_load(c, word, BE(c)->fp_reg, src);
                        ir_emit_store(c, word, BE(c)->fp_reg, -(sym->stack_offset - 4));
                    }
                }
                xmm_idx++;
            } else if (is_fp) {
                a32_double_window = false;
                /* FP argument beyond the register window: shared
                 * caller-stack stream in argument order.  Deferred like
                 * the complex stack halves (see fpstack_* above). */
                if (fpstack_copy_count < 64) {
                    fpstack_src_off[fpstack_copy_count] = zc_target_caller_arg_offset(c) + 8 * stack_idx;
                    fpstack_dst_off[fpstack_copy_count] = sym->stack_offset;
                    fpstack_is_flt[fpstack_copy_count] = (sym->type.tag == TYPE_FLOAT) ? 1 : 0;
                    fpstack_copy_count++;
                }
                stack_idx++;
                xmm_idx++;
            } else if (!is_fp && int_idx < BE(c)->conv->int_arg_reg_count) {
                ir_emit_param_save_int(c, int_idx, sym->stack_offset);
                int_idx++;
            } else if (!is_fp) {
                int32_t caller_off = zc_target_caller_arg_offset(c) +
                                     zc_target_slot_size(c) * stack_idx;
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                ir_emit_store(c, VREG_0, BE(c)->fp_reg, -sym->stack_offset);
                stack_idx++;
            }
        }
        }

        /* 1612: Apple arm64 variadic stack model; named slots for va_start. */
        if (fn->is_variadic && c->tgt.isa == ISA_AARCH64 && c->tgt.is_darwin && !fn->has_variadic_chain) fn->variadic_gp_save_off = stack_idx;
        else if (fn->is_variadic && c->tgt.isa == ISA_RISCV64) { /* native cursor, actual placement */
            c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + ZC_RV64_VA_WORD;
            fn->variadic_gp_save_off = c->loc.stack_frame;
            ir_emit_variadic_spill(c, zc_rv64_va_first(int_idx, stack_idx), fn->variadic_gp_save_off);
        } else if (fn->is_variadic && zc_target_is_32bit(c)) {
            c->loc.stack_frame = ((c->loc.stack_frame + 3) & ~3) + ZC_VA32_WORD;
            fn->variadic_gp_save_off = c->loc.stack_frame;
            int entry = zc_target_caller_arg_offset(c);
            int first = zc_va32_first(entry, BE(c)->conv->int_arg_reg_count, int_idx, stack_idx);
            ir_emit_variadic_spill(c, first, fn->variadic_gp_save_off);
        } else if (fn->is_variadic) {
            /* AAPCS64 banks rise toward their top fields; other targets
             * retain the existing descending spill area and cursor. */
            bool a64 = c->tgt.isa == ISA_AARCH64;
            int slot_size = zc_target_traits(c)->is_32bit ? 4 : 8;
            int va_slots = BE(c)->conv->int_arg_reg_count + BE(c)->conv->fp_arg_reg_count;
            int32_t base_spill_offset = a64 ? (c->loc.stack_frame + 15) & ~15
                                           : c->loc.stack_frame + slot_size;
            int va_vec_bytes = (c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !fn->is_ms_abi &&
                                BE(c)->conv->fp_arg_reg_count == 8) ? 128 : 0;
            int save_bytes = a64 ? ZC_A64_VA_SAVE_BYTES : va_slots * slot_size + va_vec_bytes;
            c->loc.stack_frame = (int32_t)(((size_t)(base_spill_offset + save_bytes) + 15) & ~(size_t)15);
            int named_count = (int)fn->param_count;
            if (fn->has_variadic_chain) named_count -= (int)fn->nested_captured_count;
            if (a64 || fn->has_variadic_chain) fn->variadic_gp_save_off = base_spill_offset;
            ir_emit_variadic_spill(c, named_count, base_spill_offset);
        }

        c->lowering.incoming_stack_args = (stack_idx > 0);

        /* Public argument registers are saved before resolving the capture mirrors. */
        if (fn->has_variadic_chain) {
            int chain = zc_alloc_temp(c);
            ir_emit_load(c, chain, BE(c)->fp_reg, -fn->variadic_chain_off);
            for (size_t p = 0; p < fn->nested_captured_count; p++) {
                int ptr = zc_alloc_temp(c);
                int addr = chain;
                if (p) {
                    int offset = zc_alloc_temp(c);
                    addr = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, offset, (int64_t)(32 * p));
                    ir_emit_add(c, addr, chain, offset);
                }
                ir_emit_load_32(c, ptr, addr);
                ir_emit_store(c, ptr, BE(c)->fp_reg, -c->loc.syms[p].stack_offset);
            }
        }

        /* All argument registers are saved; deferred copies can use temps. */
        zc_a64_hfa_reload_named(c, &hfa_stack);
        for (int bp = 0; bp < big_param_copy_count; bp++) {
            int pt = zc_alloc_temp(c);
            ir_emit_load(c, pt, BE(c)->fp_reg, -big_param_pt_off[bp]);
            int dst_addr = zc_alloc_temp(c);
            ir_emit_lea(c, dst_addr, BE(c)->fp_reg, -big_param_dst_off[bp]);
            zc_emit_mem_copy(c, pt, dst_addr, big_param_size[bp]);
        }

        for (int ld = 0; ld < ld_convert_count; ld++)
            zc_x87_ld_param_in(c, ld_convert_src[ld], ld_convert_dst[ld], is_ms_fn);

        zc_reload_fpstack_params(c, fpstack_copy_count, fpstack_src_off, fpstack_dst_off, fpstack_is_flt);

        zc_cx_rv_convert_params(c, rv_cx_copy, rv_cx_count);

        /* Deferred inbound LD-member conversion (see ld_param_* above). */
        for (int lp = 0; lp < ld_param_count; lp++) {
            int la = zc_alloc_temp(c);
            ir_emit_lea(c, la, BE(c)->fp_reg, -ld_param_off[lp]);
            zc_convert_ld_members(c, la, ld_param_type[lp], false);
        }
    }

    /* Phase 3b: by-reference captures - the hidden pointer params are
     * routed through directly by zc_sym_load/store/addr (no mirror slot),
     * but mem2reg must still stay off: the pointer param's frame slot is
     * a stable address every access reloads. */
    if (lowering_fn && lowering_fn->is_nested && lowering_fn->nested_captured_count > 0 &&
        lowering_fn->nested_capture_byref) {
        for (size_t ci = 0; ci < lowering_fn->nested_captured_count; ci++) {
            if (lowering_fn->nested_capture_byref[ci]) { c->lowering.has_capture_mirror = true; break; }
        }
    }

    /* Phase 3a: the ENCLOSING function must also keep its captured locals
     * in stack slots (see zero_cc_any_byref_capture) - disable mem2reg for
     * it as well. */
    if (lowering_fn && !lowering_fn->is_nested && zero_cc_any_byref_capture(c, lowering_fn)) {
        c->lowering.has_capture_mirror = true;
    }

    /* C99 6.7.6.2: evaluate VLA parameter dimension expressions in
     * parameter order; all params are already in their frame slots and
     * a dimension may reference earlier params (the array storage lives
     * in the caller's frame, so only the side effects matter). */
    if (lowering_fn && lowering_fn->param_dim_arena && lowering_fn->param_dim_exprs) {
        ZeroCCASTArena *dim_arena = (ZeroCCASTArena *)lowering_fn->param_dim_arena;
        for (size_t p = 0; p < lowering_fn->param_count; p++) {
            /* A param can have several VLA dims (chained via next,
             * outermost-to-innermost): evaluate them all (side effects),
             * and save the INNERMOST value - it determines the pointed-to
             * array size that runtime sizeof reads. */
            ASTRef dim = lowering_fn->param_dim_exprs[p];
            int last_val = -1;
            int tail[ZC_VM_LEVELS];
            int bounds = 0;
            while (dim != AST_NULL) {
                ZeroCCASTNode *dn = zero_cc_ast_get(dim_arena, dim);
                last_val = lower_expr(c, dim_arena, dim);
                if (bounds == ZC_VM_LEVELS) {
                    memmove(tail, tail + 1, (ZC_VM_LEVELS - 1) * sizeof(tail[0]));
                    bounds--;
                }
                tail[bounds++] = last_val;
                dim = dn ? dn->next : AST_NULL;
            }
            if (last_val >= 0 && p < c->loc.count && c->loc.syms[p].vla_slot_off > 0) {
                ir_emit_store(c, last_val, BE(c)->fp_reg, -c->loc.syms[p].vla_slot_off);
            }
            if (p < c->loc.count && c->loc.syms[p].type.tag == TYPE_PTR) {
                int levels = 0;
                for (const ZeroCCType *t = c->loc.syms[p].type.base; t && t->tag == TYPE_ARRAY; t = t->base)
                    levels += t->is_vla;
                int next = bounds - levels;
                int level = 0;
                for (const ZeroCCType *t = c->loc.syms[p].type.base; next >= 0 && t && t->tag == TYPE_ARRAY;
                     t = t->base, level++) {
                    if (t->is_vla) zc_vm_save_dim(c, p, level, tail[next++]);
                }
            }
        }
    }

    c->lowering.epilogue_label = c->ir.next_label++;
    /* After every parameter save: the lea may use an argument register. */
    c->lowering.epilogue_converts_result =
        lowering_fn && (zc_a64_hfa_ret(c, &lowering_fn->return_type).lanes ||
                        zc_sysv_sse8(c, &lowering_fn->return_type, lowering_fn->is_ms_abi));
    bool a64_hfa_sret = lowering_fn && zc_a64_hfa_ret(c, &lowering_fn->return_type).lanes &&
                        zc_group_current_result(c, &lowering_fn->return_type).indirect;
    if (a64_hfa_sret)
        zc_a64_hfa_ret_entry(c, &lowering_fn->return_type, lowering_fn->sret_stack_offset);

    /* Sprint 37: static locals. When the function has at least one, reserve
     * an 8-byte frame slot that shields VREG_0 (return value / sret
     * pointer) across the epilogue mirror-out below: the mirror-out uses
     * allocator temps that may be mapped onto the return register, and the
     * return value is already live in VREG_0 by the time the epilogue runs.
     * (Must happen before the frame size is computed below.) */
    c->lowering.static_local_rt_off = 0;
    c->lowering.static_local_rt2_off = 0;
    bool pool_owner = lowering_fn && lowering_fn->has_tramp_pool_children;
    if (pool_owner) zc_x86_tramp_pool_init_frame(c);
    bool need_rt_slot = pool_owner;
    for (size_t i = 0; i < c->loc.count; i++) {
        if (c->loc.syms[i].is_static_local) { need_rt_slot = true; break; }
    }
    if (need_rt_slot) {
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        c->lowering.static_local_rt_off = (int)c->loc.stack_frame;
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        c->lowering.static_local_rt2_off = (int)c->loc.stack_frame;
    }

    /* Sprint 99: nonlocal goto - if a nested function with goto pairs is
     * defined in THIS function, call sites (direct call or address-taking)
     * must pass this function's body-time SP as the pair's rsp half. The
     * exact value depends on the prologue mode (OFP / red-zone / realign),
     * so the prologue stores SP into a reserved frame slot right after
     * frame setup and the call site loads that slot. MUST run before
     * lower_node - the call sites read the offset while lowering the body.
     * loc.stack_frame is final here (params + locals + VLA/variadic
     * extensions all happened earlier). */
    c->lowering.sp_snap_off = 0;
    c->lowering.fp_snap_off = 0;
    if (lowering_fn && c->syms.function_count > 0) {
        size_t cur_idx = c->lowering.current_func_idx;
        for (size_t fi = 0; fi < c->syms.function_count; fi++) {
            const ZeroCCFunction *nf2 = &c->syms.functions[fi];
            if (nf2->is_nested && nf2->goto_pair_count > 0 &&
                nf2->nested_enclosing_fn_idx == cur_idx) {
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                c->lowering.sp_snap_off = (int32_t)c->loc.stack_frame;
                c->loc.stack_frame += 8;
                c->lowering.fp_snap_off = (int32_t)c->loc.stack_frame;
                break;
            }
        }
    }

    /* Sprint 37: static locals - data section -> stack slot, once per call,
     * before any body statement can read the (mirrored) slot.  Sprint 72:
     * skip the mirror for address-taken statics - their slot is never used
     * (every access goes to the data section directly). */
    for (size_t i = 0; i < c->loc.count; i++) {
        if (c->loc.syms[i].is_static_local && !c->loc.syms[i].static_addr_taken)
            static_local_mirror_in(c, &c->loc.syms[i]);
    }

    /* Tail call entry label (Sprint 229) */
    c->lowering.tail_call_entry_label = c->ir.next_label++;
    ir_emit_label(c, c->lowering.tail_call_entry_label);

    /* PGO Function Entry Hit */
    if (c->opts.profile_generate && lowering_fn && lowering_fn->name[0]) {
        if (strcmp(lowering_fn->name, "main") == 0 && c->opts.profile_file &&
            strcmp(c->opts.profile_file, "default.zcprof") != 0) {
            size_t ro_off = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section, c->opts.profile_file, strlen(c->opts.profile_file) + 1);
            int t_path = zc_alloc_temp(c);
            ir_emit_lea_rip(c, t_path, ro_off);
            ir_emit_call(c, "__zc_pgo_set_file");
            if (ir_get_count(c) > 0) {
                Instr *last = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
                last->temp_dest = 1;
                last->temp_src1 = (uint32_t)t_path;
                last->imm = 0x000000FF;
                last->cond = 0;
                last->width = 0;

            }
        }
        zc_pgo_emit_hit(c, lowering_fn->name, 0);
    }

    /* AddressSanitizer: initialize shadow memory at main entry and poison stack redzones */
    if (c->opts.sanitize_address) {
        if (lowering_fn && strcmp(lowering_fn->name, "main") == 0) {
            ir_emit_call(c, "__asan_init");

        }
        for (size_t li = 0; li < c->loc.count; li++) {
            ZeroCCSym *sym = &c->loc.syms[li];
            if (!sym->is_param && !sym->is_extern && !sym->is_static_local && sym->stack_offset > 0) {
                size_t sz = sym->type.size;
                if (sz > 8 || sym->type.tag == TYPE_ARRAY || sym->type.tag == TYPE_STRUCT) {
                    int t_addr = zc_alloc_temp(c);
                    int t_sz = zc_alloc_temp(c);
                    int t_rz = zc_alloc_temp(c);
                    ir_emit_lea(c, t_addr, BE(c)->fp_reg, -sym->stack_offset);
                    ir_emit_mov_imm(c, t_sz, (int64_t)sz);
                    ir_emit_mov_imm(c, t_rz, 16);
                    ir_emit(c, (Instr){
                        .op = OP_CALL,
                        .temp_dest = 3,
                        .temp_src1 = (uint32_t)t_addr,
                        .temp_src2 = (uint32_t)t_sz,
                        .imm = IR_CALL_ARG01_REG,
                        .imm64 = (int64_t)(intptr_t)"__asan_poison_stack_var",
                        .label_idx = 0
                    });
                    ir_emit_call_arg(c, (uint32_t)t_rz, 0, 255);
                }
            }
        }
        if (lowering_fn && strcmp(lowering_fn->name, "main") == 0) {
            for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
                ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
                if (!gv->name[0] || gv->lto_eliminated || gv->is_tls || gv->alias_target[0] || gv->size == 0) continue;
                int t_addr = zc_alloc_temp(c);
                int t_sz = zc_alloc_temp(c);
                int t_rz = zc_alloc_temp(c);
                ir_emit_global_addr(c, (uint32_t)t_addr, gv);
                ir_emit_mov_imm(c, t_sz, (int64_t)gv->size);
                ir_emit_mov_imm(c, t_rz, 32);
                ir_emit(c, (Instr){
                    .op = OP_CALL,
                    .temp_dest = 3,
                    .temp_src1 = (uint32_t)t_addr,
                    .temp_src2 = (uint32_t)t_sz,
                    .imm = IR_CALL_ARG01_REG,
                    .imm64 = (int64_t)(intptr_t)"__asan_poison_global_var",
                    .label_idx = 0
                });
                ir_emit_call_arg(c, (uint32_t)t_rz, 0, 255);

            }
        }
    }
    /* Temporaries take frame slots from the counter as the body is lowered,
     * so it starts past the callee-saved save area (Sprint 1342). */
    int32_t frame_before = c->loc.stack_frame;
    int32_t frame_floor = zc_csr_save_bytes(c, is_ms_fn);
    if (frame_before < frame_floor) c->loc.stack_frame = frame_floor;
    /* Lower AST to IR (instruction selection). */
    if (struct_loop) struct_loop_emit(c, struct_loop_unsigned);
    else if (scalar_copy) x86_copy_emit(c);
    else if (fib_loop) x86_fib_emit(c, lowering_fn);
    else if (scalar_scan) x86_scan_emit(c);
    else if (!x86_lower_scalar_reduce(c, arena, root, lowering_fn, is_ms_fn) &&
        !x86_lower_unsigned_mix(c, arena, root, lowering_fn, is_ms_fn) &&
        !x86_lower_threeway_cmp(c, arena, root, lowering_fn, is_ms_fn) &&
        !lower_matmul_nest(c, arena, root, lowering_fn, is_ms_fn)) lower_node(c, arena, root);
    if (pool_owner && c->lowering.has_setjmp)
        diag_report_error_at_token(c, "W^X callback prototype does not support setjmp in an owning function");
    /* C99 5.1.2.2.3p1: reaching the '}' that terminates main returns 0.
     * Test the captured entry-time identity: lowering the body may have
     * appended extern entries after main (builtins mapped to libc symbols),
     * so re-reading functions[function_count - 1] here would miss main. */
    if (lowering_fn && strcmp(lowering_fn->name, "main") == 0) {
        ir_emit_mov_imm(c, VREG_0, 0);
    }
    ir_emit_label(c, c->lowering.epilogue_label);

    /* Sprint 37: static locals - stack slot -> data section. Every return
     * jumps to the epilogue label and natural fallthrough reaches it, so
     * this single block runs on every exit path.
     *
     * The mirror-out's allocator temps may be assigned to the return
     * registers, so protect VREG_0 AND VREG_2 in reserved frame slots
     * around the block (9-16B integer struct returns live in rax/rdx;
     * c-torture execute/pr92618). The integer-only mirror-out cannot touch
     * FP results. CALLEE_SAVE_LOADS runs after the restore. */
    if (c->lowering.static_local_rt_off != 0) {
        ir_emit_store(c, VREG_0, BE(c)->fp_reg, -c->lowering.static_local_rt_off);
        ir_emit_store(c, VREG_2, BE(c)->fp_reg, -c->lowering.static_local_rt2_off);
        if (pool_owner) zc_x86_tramp_pool_retire_frame(c);
        for (size_t i = 0; i < c->loc.count; i++) {
            /* Sprint 72: skip the mirror-out for address-taken statics - the
             * slot is stale scratch and flushing it would clobber the data
             * section object a callee may have written through the escaped
             * pointer. */
            if (c->loc.syms[i].is_static_local && !c->loc.syms[i].static_addr_taken)
                static_local_mirror_out(c, &c->loc.syms[i]);
        }
        ir_emit_load(c, VREG_2, BE(c)->fp_reg, -c->lowering.static_local_rt2_off);
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -c->lowering.static_local_rt_off);
    }
    if (lowering_fn)
        zc_a64_hfa_ret_exit(c, &lowering_fn->return_type, a64_hfa_sret,
                            lowering_fn->sret_stack_offset);
    if (lowering_fn && zc_sysv_sse8(c, &lowering_fn->return_type, lowering_fn->is_ms_abi))
        zc_sse8_ret_exit(c, &lowering_fn->return_type);
    if (lowering_fn) zc_rv64_widen_u32_result(c, &lowering_fn->return_type);

    if (zc_vfp_arg_abi(c) && lowering_fn && zc_a32_base_pcs(c, lowering_fn->is_variadic) &&
        !is_ms_fn && (!lowering_fn->is_nested || lowering_fn->has_variadic_chain) &&
        zc_a32_base_fp_scalar(&lowering_fn->return_type)) {
        /* Every return has staged its ABI-width value in s0/d0. Move the
         * raw bits to r0 or r0:r1 for base PCS at the common exit. */
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        int32_t slot = c->loc.stack_frame;
        bool single = zc_scalar_layout_zt(c, &lowering_fn->return_type).words == 1;
        if (single) {
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
            ir_emit_vstoress_raw(c, addr, VREG_F0);
        } else {
            ir_emit_fstore(c, VREG_F0, TEMP_NONE, -slot);
            ir_emit_load(c, VREG_2, BE(c)->fp_reg, -slot + 4);
        }
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -slot);
    }
    /* No slot was taken: a function without frame needs keeps no frame. */
    if (frame_before < frame_floor && c->loc.stack_frame == frame_floor) c->loc.stack_frame = frame_before;
    emit_lowered_ir(c, current_fn_idx, is_ms_fn, orig_conv, struct_loop, scalar_copy, fib_loop, scalar_scan); }
void zero_cc_backend_emit_ir(ZeroCCCompiler *c, size_t current_fn_idx, bool is_ms_fn, const ISACallingConvention *orig_conv) {
    emit_lowered_ir(c, current_fn_idx, is_ms_fn, orig_conv, false, false, false, false);
}
static void emit_lowered_ir(ZeroCCCompiler *c, size_t current_fn_idx, bool is_ms_fn,
                            const ISACallingConvention *orig_conv, bool struct_loop,
                            bool scalar_copy, bool fib_loop, bool scalar_scan) {
    ZeroCCFunction *lowering_fn = current_fn_idx < c->syms.function_count ? &c->syms.functions[current_fn_idx] : NULL; /* Sprint 151 (plan item 9): temp-ID renumbering by liveness.
     * If lowering churned near the 64k limit, compact before optimization. */
    /* Keep the closed fib loop's few operand lifetimes distinct. Otherwise
     * a recycled id merges dead-before-call and born-after-call temps into
     * an unnecessary callee-save interval. Keep the normal churn guard. */
    if ((!fib_loop || c->ir.next_temp_id >= 64) &&
        !opt_temp_renumber(c, lowering_fn ? lowering_fn->name : "<anon>")) {
        return;
    }

    if (c->opts.dump_ir && lowering_fn) ir_dump_producer_tag_ids(c, lowering_fn->name, stderr);
    /* 1. Run IR optimization passes FIRST (before register allocation) */
    opt_init(c->opts.opt_level);
    opt_run_passes(c);
    opt_shutdown();

    /* Dump optimized IR before the allocation-only input isolation. */
    if (getenv("ZC_DUMP_IR_OPT")) ir_dump(c, stderr);
    opt_reuse_struct_element_addr(c);
    opt_fmul_isolate_single_use_loads(c);
    if (struct_loop) struct_loop_fold_offsets(c);
    /* 2. Compute live ranges and allocate registers on optimized IR */
    LiveRangeAnalyzer lra;
    live_range_init(&lra);
    live_range_scan_ir(&lra, ir_get_buffer(c), ir_get_count(c), c);
    live_range_compute(&lra, &c->regalloc, c);

    c->regalloc.spill_across_calls = c->lowering.has_setjmp;
    regalloc_allocate(&c->regalloc);

    /* Sprint 135: inline-asm register pressure - an operand temp that could
     * not be kept in a register is a clean reject (the template text needs
     * the value in a register at the asm site). */
    if (c->regalloc.asm_pressure_fail) {
        diag_report_error_at_token(c,
            "inline asm: register pressure - cannot keep an asm operand in a register");
        c->diag.had_error = 1;
    }

    /* Sprint 135: clobbered registers. An interval live across an OP_ASM
     * whose assigned register the template clobbers cannot keep its value
     * there - mark it spilled (the emitters already materialize spilled
     * temps through the frame spill slots). The asm's own operand temps are
     * exempt (they must be in registers at the site); the pre-colored
     * return-value temps are a clean reject (their value would be lost). */
    {
        bool asm_clobber_lost = false;
        size_t icount = ir_get_count(c);
        for (size_t i = 0; i < icount; i++) {
            const Instr *ins = ir_get(c, i);
            if (!ins || ins->op != OP_ASM) continue;
            /* Sprint 154: the clobber mask is packed into the anchor's imm
             * (14-bit GPR pool mask). */
            uint32_t clobber_mask = (uint32_t)(uint16_t)ins->imm;
            if (clobber_mask == 0) continue;
            for (int pool = 0; pool < 16; pool++) {
                if (!(clobber_mask & (1u << pool))) continue;
                for (size_t k = 0; k < c->regalloc.interval_count; k++) {
                    LiveInterval *iv = &c->regalloc.intervals[k];
                    if (iv->assigned_reg != pool || iv->is_spilled) continue;
                    if (iv->start > i || iv->end < i) continue;  /* not live at asm */
                    if (iv->temp_id == VREG_0 || iv->temp_id == VREG_2) {
                        /* Pending return value: dangerous only if the
                         * materializing store can FLOW into the asm. Every
                         * return site the lowering emits either jumps to the
                         * epilogue right after storing the return value or
                         * is the function's trailing store (epilogue
                         * directly after - no asm between). Scan back to the
                         * nearest def of this temp before the asm. */
                        bool def_flows = true;
                        for (size_t d = i; d > 0; d--) {
                            const Instr *di = ir_get(c, d - 1);
                            if (!di) continue;
                            if (di->temp_dest != (uint32_t)iv->temp_id) continue;
                            const Instr *dn = ir_get(c, d);
                            def_flows = !(dn && (dn->op == OP_JMP ||
                                dn->op == OP_JMP_LABEL || dn->op == OP_JMP_INDIRECT ||
                                dn->op == OP_JE || dn->op == OP_JNE ||
                                dn->op == OP_JL || dn->op == OP_JLE ||
                                dn->op == OP_JG || dn->op == OP_JCOND ||
                                dn->op == OP_RET));
                            break;
                        }
                        if (def_flows) asm_clobber_lost = true;
                        continue;
                    }
                    bool is_operand = false;
                    /* Sprint 154: the operand temps are the in-stream
                     * OP_ASM_ARG run following the anchor. */
                    int op_count = (int)ins->temp_dest;
                    for (int o = 0; o < op_count; o++) {
                        const Instr *arg = ir_get(c, i + 1 + (size_t)o);
                        if (!arg || arg->op != OP_ASM_ARG) break;
                        if ((uint32_t)iv->temp_id == arg->temp_src1) { is_operand = true; break; }
                    }
                    if (is_operand) {
                        /* Safety net: allocation already forbids clobbered
                         * registers for asm operands (forbidden_mask); if one
                         * still landed here the value would be destroyed. */
                        asm_clobber_lost = true;
                        continue;
                    }
                    spill_interval(&c->regalloc, iv);
                }
            }
        }
        if (asm_clobber_lost) {
            diag_report_error_at_token(c,
                "inline asm: clobbers a register holding the pending return value or an asm operand");
            c->diag.had_error = 1;
        }
    }

    /* Functions calling setjmp must save and restore all allocatable callee-saved
     * GPRs in their prologue/epilogue: a child frame may modify any CSR before
     * calling longjmp (which unwinds past the child's epilogue), so this frame's
     * epilogue is responsible for restoring its caller's full CSR state. */
    if (c->lowering.has_setjmp && BE(c)->conv && BE(c)->conv->callee_saved_gpr) {
        const int *callee_regs = BE(c)->conv->callee_saved_gpr;
        int count = BE(c)->conv->callee_saved_gpr_count;
        for (int i = 0; i < count; i++) {
            int reg = callee_regs[i];
            if (regalloc_is_callee_saved_gpr(&c->regalloc, reg)) {
                c->regalloc.used_callee_saved_gpr_mask |= (1u << reg);
            }
        }
    }

    if (zc_target_traits(c)->regs.initial_used_callee_saved_mask &&
        (c->regalloc.next_spill_slot > 0 || c->regalloc.used_callee_saved_gpr_mask != 0)) {
        c->regalloc.used_callee_saved_gpr_mask |= zc_target_traits(c)->regs.initial_used_callee_saved_mask;
    }

    if (c->opts.dump_ir) {
        fprintf(stderr, "=== Allocated Intervals (%zu) ===\n", c->regalloc.interval_count);
        for (size_t i = 0; i < c->regalloc.interval_count; i++) {
            LiveInterval *inv = &c->regalloc.intervals[i];
            fprintf(stderr, "temp r%d (class %d): start=%zu, end=%zu -> reg %d (hi=%d) (spill=%d)\n",
                    inv->temp_id, inv->reg_class, inv->start, inv->end, inv->assigned_reg, inv->assigned_reg_hi, inv->spill_slot);
        }
    }

    /* Emit callee-save IR instructions after register allocation (Phase D: IR-based callee-save) */
    uint32_t callee_save_mask = c->regalloc.used_callee_saved_gpr_mask;
    if (callee_save_mask) {
        ir_emit_callee_save_stores(c, callee_save_mask);
        ir_emit_callee_save_loads(c, callee_save_mask);
    }

    /* Callee-save IR append (Phase D) mutated the IR: invalidate CFG cache. */
    c->ir.cfg_version++;

    /* x86 float-compare CC remap (C12): on this host class (WSL2),
     * comisd/ucomisd sets CF/ZF but NOT SF/OF, so the signed condition
     * codes (setl/setle/setg/setge) misfire on float compares while
     * integer cmp (which sets SF) is unaffected. For ordered values the
     * CF/ZF bits encode the total order, so remap CC_LT/LE/GT/GE on the
     * COND_SET that follows an FP CMP to the CF/ZF-only variants
     * (setb/setbe/seta/setae) - the same scheme gcc uses for doubles. */
    if (c->tgt.isa == ISA_X86_64) {
        size_t n = ir_get_count(c);
        for (size_t i = 1; i < n; i++) {
            Instr *cur = ir_get(c, i);
            Instr *prev = ir_get(c, i - 1);
            if (!cur || !prev) break;
            if (cur->op == OP_COND_SET && prev->op == OP_CMP && cur->cond <= 5) {
                RegClass rc1 = regalloc_get_class_for_temp(&c->regalloc, prev->temp_src1);
                RegClass rc2 = regalloc_get_class_for_temp(&c->regalloc, prev->temp_src2);
                if (rc1 == REG_CLASS_XMM || rc1 == REG_CLASS_VEC ||
                    rc2 == REG_CLASS_XMM || rc2 == REG_CLASS_VEC) {
                    if (cur->cond == 0) { /* CC_LT: swap operands and use CC_A (8) */
                        uint32_t tmp = prev->temp_src1;
                        prev->temp_src1 = prev->temp_src2;
                        prev->temp_src2 = tmp;
                        ir_get(c, i)->cond = 8;
                    } else if (cur->cond == 1) { /* CC_LE: swap operands and use CC_AE (9) */
                        uint32_t tmp = prev->temp_src1;
                        prev->temp_src1 = prev->temp_src2;
                        prev->temp_src2 = tmp;
                        ir_get(c, i)->cond = 9;
                    } else if (cur->cond == 2) { /* CC_GT: use CC_A (8) */
                        ir_get(c, i)->cond = 8;
                    } else if (cur->cond == 3) { /* CC_GE: use CC_AE (9) */
                        ir_get(c, i)->cond = 9;
                    } else if (cur->cond == 4) { /* CC_EQ: use CC_FP_EQ (10) */
                        ir_get(c, i)->cond = 10;
                    } else if (cur->cond == 5) { /* CC_NE: use CC_FP_NE (11) */
                        ir_get(c, i)->cond = 11;
                    }
                }
            }
        }
        /* In-place IR mutation: invalidate the cached CFG (Phase 2). */
        c->ir.cfg_version++;
    }

    /* Sprint 492 (S-D): fold single-use MOV_IMM into the consumer's
     * immediate form: temp_src2 becomes TEMP_NONE, value moves to
     * imm64. Runs after regalloc, before the 491 fusion, so passes
     * keep plain MOV_IMM shapes and JCOND picks up the immediate below.
     * Sprint 538 (S-D part 2): every backend with immediate forms
     * participates via its alu_imm_encodable predicate. -O1+ (528). */
    if (c->opts.opt_level >= OPT_LEVEL_O1 && BE(c)->core.emit_alu_imm &&
        BE(c)->core.alu_imm_encodable) {
        size_t irn = ir_get_count(c);
        size_t folded = 0;
        /* Sprint 523: single-use from whole-function counts (the old
         * forward scan truncated on packed OP_CALL/OP_ASM temp_dest
         * and missed jump-over/back-edge uses). */
        ZeroCCIRTempCounts counts;
        bool have_counts = zero_cc_ir_temp_counts(c, &counts);
        for (size_t i = 0; i < irn; i++) {
            Instr *mi = ir_get(c, i);
            if (!mi || mi->op != OP_MOV_IMM) continue;
            uint32_t t = mi->temp_dest;
            if (t == TEMP_NONE || t == 0) continue;
            if (!have_counts) break;
            if (regalloc_get_class_for_temp(&c->regalloc, t) != REG_CLASS_GPR) continue;
            int64_t k = mi->imm64;
            size_t use_idx = 0;
            int as_src1 = 0;
            if (zero_cc_ir_temp_uses(&counts, t) == 1 &&
                zero_cc_ir_temp_defs(&counts, t) == 1) {
                for (size_t j = 0; j < irn; j++) {
                    Instr *ins = ir_get(c, j);
                    if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                    if (ins->temp_src1 == t) { use_idx = j; as_src1 = 1; }
                    if (ins->temp_src2 == t) use_idx = j;
                }
            } else if (cfg_temp_reaching_use_count(c, i, t, &use_idx, &as_src1) != 1 ||
                       !cfg_temp_def_observes_use(c, i, use_idx, t, k)) {
                /* Sprint 528: a join use (&& result: MOV_IMM 0/1 on the
                 * two paths) must observe this def on all paths. */
                continue;
            }
            if (use_idx <= i) continue; /* keep the old forward shape */
            Instr *cons = ir_get(c, use_idx);
            if (!BE(c)->core.alu_imm_encodable(c, cons->op, k)) continue;
            switch (cons->op) {
            case OP_CMP:
                /* cmp reg, $imm: only as src2 (src1 needs a cond-code
                 * rewrite everywhere; RISC-V predicate says no). */
                if (as_src1) continue;
                if (cons->temp_src1 == TEMP_NONE) continue;
                if (!BE(c)->core.emit_cmp_imm) continue;
                break;
            case OP_SUB:
                if (as_src1) continue;
                if (cons->temp_src1 == TEMP_NONE) continue;
                break;
            case OP_ADD: case OP_AND: case OP_OR: case OP_XOR:
                if (as_src1) {
                    /* An earlier fold already made this op immediate-form:
                     * its src2 is TEMP_NONE and src1 holds the remaining
                     * operand. Swapping would move TEMP_NONE into src1. */
                    if (cons->temp_src2 == TEMP_NONE) continue;
                    cons->temp_src1 = cons->temp_src2;
                } else if (cons->temp_src1 == TEMP_NONE) {
                    continue; /* degenerate: src1 must be a real temp */
                }
                break;
            case OP_SHL: case OP_SHR: case OP_SAR:
                if (as_src1) continue;
                if (cons->temp_src1 == TEMP_NONE) continue;
                break;
            default:
                continue;
            }
            cons->temp_src2 = TEMP_NONE;
            cons->imm64 = k;
            mi->op = OP_DEAD;
            if (t < counts.size) {
                if (counts.uses[t] > 0) counts.uses[t]--;
                if (counts.defs[t] > 0) counts.defs[t]--;
            }
            folded++;
        }
        if (have_counts) zero_cc_ir_temp_counts_free(&counts);
        if (folded) {
            c->ir.cfg_version++;
            if (c->opts.dump_ir)
                fprintf(stderr, "imm-fold: %zu MOV_IMM folded into consumers\n", folded);
        }
    }

    zc_finalize_branch_tests(c);

    live_range_free(&lra);

    bool win64_seh = zc_win64_seh(c);
    int min_reserve = zc_frame_spill_reserve(c, is_ms_fn, win64_seh && zc_win64_seh_needs_xmm(ir_get_buffer(c), ir_get_count(c)));
    /* Allocate frame spill slots for any temps that were spilled. */
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->lowering.ms_xmm_off = 0;
    if (lowering_fn && lowering_fn->is_ms_abi && !c->is_win64_abi && c->tgt.isa == ISA_X86_64 &&
        zc_win64_seh_needs_xmm(ir_get_buffer(c), ir_get_count(c))) {
        if (c->loc.stack_frame < min_reserve) c->loc.stack_frame = min_reserve;
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 10 * 16;
        c->lowering.ms_xmm_off = c->loc.stack_frame;
    }
    /* Ensure spill_base_offset is at least CALLEE_SAVE_FRAME_RESERVE to avoid overlapping with callee-saved register area,
     * unless the function has no frame needs (no stack slots, no spills, and no callee-saved registers). */
    if (c->loc.stack_frame < min_reserve &&
        (c->loc.stack_frame != 0 || c->regalloc.next_spill_slot != 0 ||
         c->regalloc.used_callee_saved_gpr_mask != 0 || c->lowering.seh_save_xmm)) {
        c->loc.stack_frame = min_reserve;
    }
    int32_t spill_base_offset = c->loc.stack_frame;
    c->regalloc.spill_base_offset = spill_base_offset;
    if (c->regalloc.next_spill_slot > 0) {
        c->loc.stack_frame += c->regalloc.next_spill_slot * 8;
    }

    /* Calculate total 16-byte aligned stack frame size */
    /* Both JIT and assembly need 16-byte alignment for proper call alignment */
    /* After push rbp (8 bytes), RSP is 0 mod 16. After sub rsp, frame_size, RSP should be 0 mod 16. */
    /* So frame_size must be 0 mod 16 (16-byte aligned). */
    /* C11 6.7.5: local alignment N > 16 needs a runtime SP realign (the
     * frame base is only 16-aligned and its mod-N residue varies per call
     * site, so an N-aligned slot in an N-rounded frame is not actually
     * N-aligned). The frame is rounded to N and anchored to a realigned
     * base SP'; every slot stays delta-based with frame_delta = frame,
     * so slot k lands at [SP + frame - k] = [SP' - k]. The realign is
     * emitted per-ISA in the prologue:
     *   x86-64   : push rbp; mov rbp, rsp; and $-N, rsp; sub $frame, rsp
     *              (epilogue: leave - rbp = entry-SP-8 restored exactly)
     *   aarch64  : stp x29,x30,[sp,#-16]!; mov x29, sp; then
     *              mov x16, sp; and x16, x16, #mask; sub x16, x29, x16;
     *              sub sp, sp, x16; sub sp, sp, #frame
     *              (SP cannot be the destination of a logical op - the
     *              mask goes through x16 = IP0; epilogue: mov sp, x29;
     *              ldp x29, x30, [sp], #16 - the plain FP-mode leave)
     *   riscv    : addi sp, sp, -16; sd/w ra, 8(sp); sd/w s0, 0(sp);
     *              mv s0, sp; andi sp, sp, mask; sub sp, sp, frame
     *              (andi's 12-bit immediate caps N at 4096; epilogue:
     *              the plain FP-mode leave restores sp from the s0 value)
     * Eligible: power-of-two N <= 4096, no VLA / variadic / frame-address
     * (they assume the plain frame geometry); otherwise the local is
     * capped at 16 with a warning (never over-claimed). */
    size_t max_local_align = 0;
    size_t max_explicit_align = 0; /* non-vector locals (_Alignas / aligned types) */
    for (size_t i = 0; i < c->loc.count; i++) {
        if ((size_t)c->loc.syms[i].type.align > max_local_align)
            max_local_align = (size_t)c->loc.syms[i].type.align;
        /* Vector locals (and the __m512-style aggregates wrapping them)
         * are accessed with unaligned moves, so they never need the
         * realign guarantee; only scalar/array _Alignas locals do. */
        if (c->loc.syms[i].type.tag != TYPE_USER_0 &&
            c->loc.syms[i].type.tag != TYPE_STRUCT &&
            c->loc.syms[i].type.tag != TYPE_UNION &&
            (size_t)c->loc.syms[i].type.align > max_explicit_align)
            max_explicit_align = (size_t)c->loc.syms[i].type.align;
    }
    /* SysV: an outgoing stack argument keeps its type alignment (a
     * past-window vector is read by the callee with an aligned vector
     * load), so a function containing such a call must keep SP aligned
     * to the widest outgoing argument - reuse the _Alignas realign
     * machinery, which anchors the frame to the realigned SP. */
    if (c->lowering.max_outgoing_align > (int32_t)max_local_align)
        max_local_align = (size_t)c->lowering.max_outgoing_align;
    bool align_realign = false;
    if (max_local_align > 16 &&
        (max_local_align & (max_local_align - 1)) == 0 &&
        max_local_align <= 4096) {
        bool vla_local = false;
        for (size_t i = 0; i < c->loc.count; i++) {
            if (c->loc.syms[i].is_vla) { vla_local = true; break; }
        }
        bool va_fn = (lowering_fn != NULL) && lowering_fn->is_variadic;
        /* The realigned SP is not a constant distance from the entry
         * frame pointer, so incoming stack-passed parameters (addressed
         * through the FP-omission delta) would be misread: such a function
         * cannot realign either. */
        if (!vla_local && !va_fn && !c->lowering.has_frame_address &&
            !c->lowering.incoming_stack_args) {
            align_realign = true;
        } else if (max_explicit_align > 16) {
            /* Vector locals alone fall back to 16 silently: they are
             * accessed with unaligned vector moves. */
            diag_report_warning_at_token(c,
                "local _Alignas(%zu) cannot be guaranteed in this function "
                "(VLA/variadic/frame-address/stack parameters); using alignment 16",
                (unsigned long)max_local_align);
        }
    } else if (max_local_align > 16) {
        diag_report_warning_at_token(c,
            "local _Alignas(%zu) above 4096 or not a power of two; "
            "using alignment 16",
            (unsigned long)max_local_align);
    }
    if (c->tgt.isa == ISA_AARCH32 && c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve; /* d14/d15 save slots */
    zc_rv32_muldiv_begin(c); zc_rv32_softfp_begin(c, align_realign); zc_a32_softfp_begin(c, align_realign);
    size_t total_frame_size = (size_t)((c->loc.stack_frame + 15) & ~15);
    if (align_realign) {
        size_t N = max_local_align;
        total_frame_size = (c->loc.stack_frame + N - 1) & ~(N - 1);
        c->lowering.frame_align = (int32_t)N;
    }

    /* Determine if function is a leaf (no calls, no VLAs). With
     * -fsanitize-trap, an OP_OVF_TRAP site emits a runtime call to
     * __zerocsan_report (inside the emitter, not as an OP_CALL), so such
     * a function must not be treated as leaf/frameless: the call needs
     * 16-byte stack alignment and clobbers the red zone. */
    bool is_leaf = true;
    size_t ir_count = ir_get_count(c);
    const Instr *ir_buf = ir_get_buffer(c);
    for (size_t i = 0; i < ir_count; i++) {
        if (ir_buf[i].op == OP_CALL || ir_buf[i].op == OP_CALL_INDIRECT ||
            ir_buf[i].op == OP_VLA_ALLOC || ir_buf[i].op == OP_SYSCALL ||
            ir_buf[i].op == OP_CLONE ||
            ir_buf[i].op == OP_SETJMP || ir_buf[i].op == OP_LONGJMP ||
            ir_buf[i].op == OP_ASAN_CHECK ||
            (ir_buf[i].op == OP_OVF_TRAP && c->opts.sanitize_report) ||
            /* Sprint 579: the x86-64 cmpxchg16b emitter pushes its
             * fixed-register operands; in a red-zone leaf frame those
             * pushes overwrite frame slots (atomic complex param
             * snapshot read its own imag half as real at -O1). */
            ((ir_buf[i].op == OP_ATOMIC_CMPXCHG || ir_buf[i].op == OP_ATOMIC_CMPXCHG_BOOL) && ir_buf[i].imm == 16) ||
            (ir_buf[i].op == OP_TLS_LEA && c->tgt.isa == ISA_X86_64 && !c->jit.mode && c->opts.tls_model == 3)) {
            is_leaf = false;
            break;
        }
    }

    if (c->opts.sanitize_address) is_leaf = false;

    /* True leaves without stack, nonvolatile, or frame-address needs are frameless. */
    c->lowering.is_frameless = (!c->lowering.has_stack_protector && !c->tgt.is_v6m && /* v6m: BL */
                                !c->dwarf.enabled &&
                                is_leaf && total_frame_size == 0 &&
                                c->regalloc.used_callee_saved_gpr_mask == 0 &&
                                c->lowering.static_local_rt_off == 0 &&
                                !c->lowering.has_frame_address &&
                                (!win64_seh || zc_win64_seh_stack_free(ir_buf, ir_count)));

    /* System V leaf frames can use the red zone, Win64 SEH frames cannot. */
    size_t alloc_frame_size = total_frame_size;
    if (!win64_seh && zc_target_has_red_zone(c) && !c->lowering.has_stack_protector && !c->dwarf.enabled && is_leaf && total_frame_size <= (size_t)zc_target_red_zone_bytes(c) && !c->lowering.has_frame_address &&
        !align_realign) {
        alloc_frame_size = 0;
    }

    /* Option 4: Frame pointer omission for fixed-frame functions.
     * The frame pointer (%rbp / x29 / s0) is a constant anchor for every
     * frame slot. For a function whose frame is fully static (no runtime
     * VLA, which lowers SP dynamically on some targets) the same anchor
     * role is served by SP plus a per-function constant delta, so the
     * prologue/epilogue drop the FP setup/teardown and every slot offset
     * is rebased: disp_SP = disp_FP + (FP - final_SP).
     *
     * Per-ISA geometry (E = entry SP, alloc = alloc_frame_size, aligned =
     * 16-round-up(alloc)):
     *   x86-64  : FP = E-8 (push rbp); the prologue subtracts X = alloc+8
     *             (alloc==0: X = 8 to keep 16-byte call alignment; red-zone
     *             leaf: X = 0). delta = X - 8.
     *   aarch64 : FP = E-16 (stp x29,x30); X = aligned+16. delta = aligned.
     *   riscv   : FP = E-16 (s0 = sp+aligned); X = aligned+16. delta = aligned.
     * RISC-V additionally requires aligned+16 <= 2047 so the FP-less
     * epilogue (ld ra, aligned+8(sp); addi sp, sp, aligned+16) fits in
     * immediates; larger frames keep the FP.
     * Policy: on by default at -O1 and above (like gcc's -fomit-frame-
     * pointer); force with -fomit-frame-pointer / -fno-omit-frame-pointer. */
    c->lowering.omit_frame_pointer = false;
    c->lowering.frame_delta = 0;
    {
        bool omit_wanted = (c->opts.omit_frame_pointer == 1 ||
                           (c->opts.omit_frame_pointer < 0 && c->opts.opt_level >= OPT_LEVEL_O1 && !c->dwarf.enabled)) && !c->opts.sanitize_address;
        /* Disable frame pointer omission for variadic functions:
         * va_start offset computation assumes a stable frame pointer. */
        bool is_variadic_fn = (lowering_fn != NULL) && lowering_fn->is_variadic;
        /* Machine emitters can temporarily push scratch even in leaf
         * bodies. Keep an anchor unless this is a proven frameless leaf. */
        if (win64_seh) omit_wanted = false;
        if (align_realign) {
            /* C11 _Alignas(N>16) realign mode: the frame is anchored to the
             * realigned SP', so slots are SP-relative with delta = frame
             * (slot k at [SP' - k]). rbp is still set up by the prologue
             * (push rbp / mov rbp, rsp) - `leave` restores entry state -
             * so this is FP-omission geometry with a realign prefix. */
            c->lowering.omit_frame_pointer = true;
            c->lowering.frame_delta = (int32_t)total_frame_size;
        } else if (omit_wanted && !c->lowering.soft_fp_base && !c->lowering.is_frameless && !is_variadic_fn && !c->lowering.has_frame_address &&
                   c->tgt.isa != ISA_AARCH32) {
            bool has_vla = false;
            for (size_t i = 0; i < ir_count; i++) {
                if (ir_buf[i].op == OP_VLA_ALLOC) { has_vla = true; break; }
            }
            if (!has_vla) {
                size_t aligned = (alloc_frame_size + 15) & ~(size_t)15;
                if (c->tgt.isa == ISA_X86_64) {
                    size_t X = (alloc_frame_size == 0 && is_leaf) ? 0 : alloc_frame_size + 8;
                    c->lowering.frame_delta = (int32_t)X - 8;
                    c->lowering.omit_frame_pointer = true;
                } else {
                    c->lowering.frame_delta = (int32_t)aligned;
                    bool fits = (c->tgt.isa != ISA_RISCV64 && c->tgt.isa != ISA_RISCV32) ||
                                (aligned + 16 <= 2047);
                    if (fits) {
                        c->lowering.omit_frame_pointer = true;
                    } else {
                        c->lowering.frame_delta = 0;
                    }
                }
            }
        }
    }

    /* Sprint 99: persist this function's user label name -> IR label
     * mapping into the fn record, so a later-compiled nested function can
     * emit OP_NONLOCAL_GOTO to one of them (the label_patcher state is
     * per-lowering and would be clobbered by the next function). Runs for
     * both the MC and -S emission paths. */
    {
        ZeroCCFunction *rec = &c->syms.functions[c->lowering.current_func_idx];
        for (int li = 0; li < rec->nl_label_count; li++) {
            for (int ul = 0; ul < c->label_patcher.user_label_count; ul++) {
                if (strcmp(c->label_patcher.user_labels[ul].name,
                           rec->nl_labels[li]) == 0) {
                    rec->nl_label_ir[li] = c->label_patcher.user_labels[ul].ir_label;
                    break;
                }
            }
        }
    }

    opt_finalize_x86_scaled_memory(c);
    opt_finalize_x86_loop_counters(c);
    if (scalar_copy) x86_copy_finalize(c);
    if (scalar_scan) x86_scan_finalize(c);
    if (fib_loop) {
        x86_fib_finish_entry(c);
        x86_fib_finalize(c, lowering_fn);
    }
    zc_emit_allocated_ir(c, lowering_fn, is_ms_fn, fib_loop, alloc_frame_size, spill_base_offset);

    /* Emit return jumps after IR-to-MC */
    emit_return_jumps(c);
    /* Resolve all label patches */
    if ((BE(c)->simd128 && BE(c)->simd128->resolve_labels)) {
        BE(c)->simd128->resolve_labels(c);
    }

    /* Emit epilogue */
    if (c->opts.sanitize_address && alloc_frame_size > 0) {
        /* AddressSanitizer: unpoison stack frame before leave */
        size_t fsize = alloc_frame_size;
        size_t shadow_bytes = (fsize + 7) / 8;
        if (c->asm_st.emit) {
            FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
            uint32_t seq = c->asm_st.san_check_seq++;
            if (c->tgt.isa == ISA_X86_64) {
                fprintf(out, "\t# AddressSanitizer: unpoison stack frame\n");
                fprintf(out, "\tmovq\t%%rbp, %%r11\n");
                fprintf(out, "\tsubq\t$%zu, %%r11\n", fsize);
                fprintf(out, "\tshrq\t$3, %%r11\n");
                fprintf(out, "\tmovq\t__asan_shadow_offset(%%rip), %%r10\n");
                fprintf(out, "\ttestq\t%%r10, %%r10\n");
                fprintf(out, "\tjz\t.Lasan_unp_skip_%u\n", seq);
                fprintf(out, "\taddq\t%%r10, %%r11\n");
                fprintf(out, "\tmovq\t$%zu, %%r10\n", shadow_bytes);
                fprintf(out, ".Lasan_unp_%u:\n", seq);
                fprintf(out, "\tmovb\t$0, (%%r11)\n");
                fprintf(out, "\tincq\t%%r11\n");
                fprintf(out, "\tdecq\t%%r10\n");
                fprintf(out, "\tjnz\t.Lasan_unp_%u\n", seq);
                fprintf(out, ".Lasan_unp_skip_%u:\n", seq);
            } else if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\t// AddressSanitizer: unpoison stack frame\n");
                fprintf(out, "\tsub\tx16, x29, #%zu\n", fsize);
                fprintf(out, "\tlsr\tx16, x16, #3\n");
                fprintf(out, "\tadrp\tx17, __asan_shadow_offset\n");
                fprintf(out, "\tldr\tx17, [x17, :lo12:__asan_shadow_offset]\n");
                fprintf(out, "\tcbz\tx17, .Lasan_unp_skip_%u\n", seq);
                fprintf(out, "\tadd\tx16, x16, x17\n");
                fprintf(out, "\tmov\tx17, #%zu\n", shadow_bytes);
                fprintf(out, ".Lasan_unp_%u:\n", seq);
                fprintf(out, "\tstrb\twzr, [x16], #1\n");
                fprintf(out, "\tsubs\tx17, x17, #1\n");
                fprintf(out, "\tb.ne\t.Lasan_unp_%u\n", seq);
                fprintf(out, ".Lasan_unp_skip_%u:\n", seq);
            } else if (c->tgt.isa == ISA_RISCV64) {
                fprintf(out, "\t# AddressSanitizer: unpoison stack frame\n");
                fprintf(out, "\taddi\tt3, s0, -%zu\n", fsize);
                fprintf(out, "\tsrli\tt3, t3, 3\n");
                fprintf(out, "\tla\tt4, __asan_shadow_offset\n");
                fprintf(out, "\tld\tt4, 0(t4)\n");
                fprintf(out, "\tbeqz\tt4, .Lasan_unp_skip_%u\n", seq);
                fprintf(out, "\tadd\tt3, t3, t4\n");
                fprintf(out, "\tli\tt4, %zu\n", shadow_bytes);
                fprintf(out, ".Lasan_unp_%u:\n", seq);
                fprintf(out, "\tsb\tzero, 0(t3)\n");
                fprintf(out, "\taddi\tt3, t3, 1\n");
                fprintf(out, "\taddi\tt4, t4, -1\n");
                fprintf(out, "\tbnez\tt4, .Lasan_unp_%u\n", seq);
                fprintf(out, ".Lasan_unp_skip_%u:\n", seq);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\t@ AddressSanitizer: unpoison stack frame\n");
                fprintf(out, "\tpush\t{r0, r1}\n");
                fprintf(out, "\tmovw\tr12, #:lower16:__asan_shadow_offset\n");
                fprintf(out, "\tmovt\tr12, #:upper16:__asan_shadow_offset\n");
                fprintf(out, "\tldr\tr12, [r12]\n");
                fprintf(out, "\tcmp\tr12, #0\n");
                fprintf(out, "\tbeq\t.Lasan_unp_skip_%u\n", seq);
                fprintf(out, "\tsub\tr0, r11, #%zu\n", fsize);
                fprintf(out, "\tlsr\tr0, r0, #3\n");
                fprintf(out, "\tadd\tr0, r0, r12\n");
                fprintf(out, "\tmov\tr1, #%zu\n", shadow_bytes);
                fprintf(out, "\tmov\tr12, #0\n");
                fprintf(out, ".Lasan_unp_%u:\n", seq);
                fprintf(out, "\tstrb\tr12, [r0], #1\n");
                fprintf(out, "\tsubs\tr1, r1, #1\n");
                fprintf(out, "\tbne\t.Lasan_unp_%u\n", seq);
                fprintf(out, ".Lasan_unp_skip_%u:\n", seq);
                fprintf(out, "\tpop\t{r0, r1}\n");
            }
        } else if (c->tgt.isa == ISA_X86_64) {
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0x89);
            zero_cc_emit_u8(&c->out.text_section, 0xEB); /* movq %rbp, %r11 */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0x81);
            zero_cc_emit_u8(&c->out.text_section, 0xEB);
            zero_cc_emit_u32(&c->out.text_section, (uint32_t)fsize); /* subq $fsize, %r11 */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0xC1);
            zero_cc_emit_u8(&c->out.text_section, 0xEB);
            zero_cc_emit_u8(&c->out.text_section, 0x03); /* shrq $3, %r11 */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0xBA);
            if (c->jit.mode) {
                extern uintptr_t __asan_shadow_offset;
                uintptr_t s_off_addr = (uintptr_t)&__asan_shadow_offset;
                zero_cc_emit_u64(&c->out.text_section, s_off_addr); /* movabsq $&s_off, %r10 */
            } else {
                zero_cc_emit_u64(&c->out.text_section, 0);
                if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                    r->text_patch_offset = c->out.text_section.length - 8;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
                    r->is_call = false;
                    r->is_abs_call = false;
                    r->is_tls = false;
                }
            }
            zero_cc_emit_u8(&c->out.text_section, 0x4D);
            zero_cc_emit_u8(&c->out.text_section, 0x8B);
            zero_cc_emit_u8(&c->out.text_section, 0x12); /* movq (%r10), %r10 */
            zero_cc_emit_u8(&c->out.text_section, 0x4D);
            zero_cc_emit_u8(&c->out.text_section, 0x85);
            zero_cc_emit_u8(&c->out.text_section, 0xD2); /* testq %r10, %r10 */
            zero_cc_emit_u8(&c->out.text_section, 0x74);
            zero_cc_emit_u8(&c->out.text_section, 24);   /* jz skip loop (24 bytes) */
            zero_cc_emit_u8(&c->out.text_section, 0x4D);
            zero_cc_emit_u8(&c->out.text_section, 0x01);
            zero_cc_emit_u8(&c->out.text_section, 0xD3); /* addq %r10, %r11 */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0xC7);
            zero_cc_emit_u8(&c->out.text_section, 0xC2);
            zero_cc_emit_u32(&c->out.text_section, (uint32_t)shadow_bytes); /* movq $count, %r10 */
            /* loop: */
            zero_cc_emit_u8(&c->out.text_section, 0x41);
            zero_cc_emit_u8(&c->out.text_section, 0xC6);
            zero_cc_emit_u8(&c->out.text_section, 0x03);
            zero_cc_emit_u8(&c->out.text_section, 0x00); /* movb $0, (%r11) */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0xFF);
            zero_cc_emit_u8(&c->out.text_section, 0xC3); /* incq %r11 */
            zero_cc_emit_u8(&c->out.text_section, 0x49);
            zero_cc_emit_u8(&c->out.text_section, 0xFF);
            zero_cc_emit_u8(&c->out.text_section, 0xCA); /* decq %r10 */
            zero_cc_emit_u8(&c->out.text_section, 0x75);
            zero_cc_emit_u8(&c->out.text_section, 0xF4); /* jnz loop */
        } else if (c->tgt.isa == ISA_AARCH64) {
            if (fsize <= 4095) {
                zero_cc_emit_u32(&c->out.text_section, 0xD1000000u | ((uint32_t)(fsize & 0xFFF) << 10) | (29u << 5) | 16u);
            } else {
                zero_cc_emit_u32(&c->out.text_section, 0xD2800000u | ((uint32_t)(fsize & 0xFFFF) << 5) | 17u);
                zero_cc_emit_u32(&c->out.text_section, 0xCB1103B0u); /* sub x16, x29, x17 */
            }
            zero_cc_emit_u32(&c->out.text_section, 0xD343FC00u | (16u << 5) | 16u); /* lsr x16, x16, #3 */
            uint32_t adrp = 0x90000000u | 17u;
            uint32_t add  = 0x91000000u | (17u << 5) | 17u;
            zero_cc_emit_u32(&c->out.text_section, adrp);
            zero_cc_emit_u32(&c->out.text_section, add);
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = c->out.text_section.length - 4;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
                r->is_call = false;
                r->is_abs_call = false;
                r->is_tls = false;
            }
            zero_cc_emit_u32(&c->out.text_section, 0xF9400231u); /* ldr x17, [x17] */
            zero_cc_emit_u32(&c->out.text_section, 0x34000000u | ((uint32_t)6 << 5) | 17u); /* cbz x17, skip 5 instrs */
            zero_cc_emit_u32(&c->out.text_section, 0x8B110210u); /* add x16, x16, x17 */
            zero_cc_emit_u32(&c->out.text_section, 0xD2800000u | ((uint32_t)(shadow_bytes & 0xFFFF) << 5) | 17u);
            /* loop: strb wzr, [x16], #1 */
            zero_cc_emit_u32(&c->out.text_section, 0x3800161Fu);
            /* subs x17, x17, #1 */
            zero_cc_emit_u32(&c->out.text_section, 0xF1000631u);
            /* b.ne loop (-8 bytes -> 0x54FFFFC1) */
            zero_cc_emit_u32(&c->out.text_section, 0x54FFFFC1u);
        } else if (c->tgt.isa == ISA_RISCV64) {
            if ((int64_t)fsize <= 2047) {
                zero_cc_emit_u32(&c->out.text_section, rv64_I(28, 8, 0, -(int32_t)fsize, 0x13));
            } else {
                zero_cc_emit_u32(&c->out.text_section, rv64_I(29, 0, 0, (int32_t)fsize, 0x13));
                zero_cc_emit_u32(&c->out.text_section, rv64_R(28, 8, 29, 0, 0x20));
            }
            zero_cc_emit_u32(&c->out.text_section, rv64_I(28, 28, 5, 3, 0x13));
            uint32_t auipc = (uint32_t)(((uint32_t)29 << 7) | 0x17u);
            uint32_t addi  = (uint32_t)(((uint32_t)29 << 15) | ((uint32_t)29 << 7) | 0x13u);
            zero_cc_emit_u32(&c->out.text_section, auipc);
            zero_cc_emit_u32(&c->out.text_section, addi);
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = c->out.text_section.length - 4;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
                r->is_call = false;
                r->is_abs_call = false;
                r->is_tls = false;
            }
            zero_cc_emit_u32(&c->out.text_section, rv64_I(29, 29, 3, 0, 0x03)); /* ld t4, 0(t4) */
            zero_cc_emit_u32(&c->out.text_section, rv64_B(29, 0, 0, 24)); /* beqz t4, +24 bytes (skip 5 instrs) */
            zero_cc_emit_u32(&c->out.text_section, rv64_R(28, 28, 29, 0, 0)); /* add t3, t3, t4 */
            zero_cc_emit_u32(&c->out.text_section, rv64_I(29, 0, 0, (int32_t)shadow_bytes, 0x13));
            /* loop: sb zero, 0(t3) */
            zero_cc_emit_u32(&c->out.text_section, rv64_S(28, 0, 0, 0, 0x23));
            /* addi t3, t3, 1 */
            zero_cc_emit_u32(&c->out.text_section, rv64_I(28, 28, 0, 1, 0x13));
            /* addi t4, t4, -1 */
            zero_cc_emit_u32(&c->out.text_section, rv64_I(29, 29, 0, -1, 0x13));
            /* bnez t4, loop (-12 bytes) */
            zero_cc_emit_u32(&c->out.text_section, rv64_B(29, 0, 1, -12));
        } else if (c->tgt.isa == ISA_AARCH32) {
            /* push {r0, r1} */
            arm32_emit_u32(c, 0xE92D0003u);
            /* movw r12, #0; movt r12, #0 with reloc __asan_shadow_offset */
            arm32_emit_u32(c, 0xE300C000u);
            arm32_emit_u32(c, 0xE340C000u);
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = c->out.text_section.length - 4;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
                r->is_call = false;
                r->is_abs_call = false;
                r->is_tls = false;
            }
            /* ldr r12, [r12] */
            arm32_emit_u32(c, 0xE59CC000u);
            /* cmp r12, #0 */
            arm32_emit_u32(c, 0xE35C0000u);
            /* beq .skip */
            size_t br_skip = c->out.text_section.length;
            arm32_emit_u32(c, 0x0A000000u);
            /* sub r0, r11, #fsize */
            if (fsize <= 255) {
                arm32_emit_u32(c, 0xE24B0000u | (uint32_t)(fsize & 0xFF));
            } else {
                arm32_emit_u32(c, 0xE3000000u | (((fsize >> 12) & 0xF) << 16) | (fsize & 0xFFF));
                if (fsize > 0xFFFF) {
                    arm32_emit_u32(c, 0xE3400000u | ((((fsize >> 16) >> 12) & 0xF) << 16) | ((fsize >> 16) & 0xFFF));
                }
                arm32_emit_u32(c, 0xE04B0000u);
            }
            /* lsr r0, r0, #3 */
            arm32_emit_u32(c, 0xE1A001A0u);
            /* add r0, r0, r12 */
            arm32_emit_u32(c, 0xE080000Cu);
            /* movw r1, #shadow_bytes */
            arm32_emit_u32(c, 0xE3001000u | (((shadow_bytes >> 12) & 0xF) << 16) | (shadow_bytes & 0xFFF));
            /* mov r12, #0 */
            arm32_emit_u32(c, 0xE3A0C000u);
            /* loop: strb r12, [r0], #1 */
            size_t loop_top = c->out.text_section.length;
            arm32_emit_u32(c, 0xE4C0C001u);
            /* subs r1, r1, #1 */
            arm32_emit_u32(c, 0xE2511001u);
            /* bne loop (patched: A32 and Thumb-2 distances differ) */
            size_t br_loop = c->out.text_section.length;
            arm32_emit_u32(c, 0x1A000000u);
            BE(c)->simd128->patch_jmp(c, br_loop, loop_top);
            /* .skip: */
            BE(c)->simd128->patch_jmp(c, br_skip, c->out.text_section.length);
            /* pop {r0, r1} */
            arm32_emit_u32(c, 0xE8BD0003u);
        }
    }
    if (!c->asm_st.emit && c->lowering.has_stack_protector && BE(c)->core.emit_stack_guard_check) {
        BE(c)->core.emit_stack_guard_check(c, c->lowering.canary_stack_off);
    }
    BE(c)->core.emit_leave(c);
    BE(c)->core.emit_ret(c); zc_rv32_softfp_end(c); zc_rv32_muldiv_end(c); zc_a32_softfp_end(c);
    regalloc_destroy(&c->regalloc);

    /* Debug: Dump IR if requested */
    if (c->opts.dump_ir) {
        fprintf(stderr, "DEBUG: dump_ir flag is SET, function_count=%zu\n", c->syms.function_count);
        if (lowering_fn) {
            fprintf(stderr, "=== IR for function '%s' ===\n", lowering_fn->name);
            ir_dump(c, stderr);
            fprintf(stderr, "\n");
        } else {
            fprintf(stderr, "DEBUG: No functions found!\n");
        }
    }

    /* Debug: Dump CFG if requested (Sprint 35 Phase 2) */
    if (c->opts.dump_cfg) {
        cfg_dump(c, stderr);
        fprintf(stderr, "\n");
    }

    /* Clear IR buffer for next function */
    ir_clear(c);

    /* Resolve kind-5 and kind-6 data relocations (static label tables: &&label and &&l1 - &&l2) for this function */
    for (size_t r = 0; r < c->out.data_reloc_count; r++) {
        ZeroCCDataReloc *dr = &c->out.data_relocs[r];
        if (dr->target_kind == 5 && (size_t)dr->target_global_idx == current_fn_idx) {
            for (int u = 0; u < c->label_patcher.user_label_count; u++) {
                if (strcmp(dr->target_extern_name, c->label_patcher.user_labels[u].name) == 0) {
                    uint16_t ir_lbl = c->label_patcher.user_labels[u].ir_label;
                    size_t text_off = 0;
                    for (size_t lo = 0; lo < c->user_label_offset_count; lo++) {
                        if (c->user_label_offsets[lo].func_idx == current_fn_idx &&
                            c->user_label_offsets[lo].ir_label == ir_lbl) {
                            text_off = c->user_label_offsets[lo].text_offset;
                            break;
                        }
                    }
                    dr->target_data_offset = text_off;
                    snprintf(dr->target_extern_name, sizeof(dr->target_extern_name),
                             ".L%zu_%u", current_fn_idx, (unsigned)ir_lbl);
                    break;
                }
            }
        } else if (dr->target_kind == 6 && (size_t)dr->target_global_idx == current_fn_idx) {
            char name1[64] = {0}, name2[64] = {0};
            if (sscanf(dr->target_extern_name, "%63s - %63s", name1, name2) == 2) {
                size_t off1 = 0, off2 = 0;
                uint16_t ir_lbl1 = 0, ir_lbl2 = 0;
                for (int u = 0; u < c->label_patcher.user_label_count; u++) {
                    if (strcmp(name1, c->label_patcher.user_labels[u].name) == 0) {
                        ir_lbl1 = c->label_patcher.user_labels[u].ir_label;
                        for (size_t lo = 0; lo < c->user_label_offset_count; lo++) {
                            if (c->user_label_offsets[lo].func_idx == current_fn_idx &&
                                c->user_label_offsets[lo].ir_label == ir_lbl1) {
                                off1 = c->user_label_offsets[lo].text_offset;
                                break;
                            }
                        }
                    }
                    if (strcmp(name2, c->label_patcher.user_labels[u].name) == 0) {
                        ir_lbl2 = c->label_patcher.user_labels[u].ir_label;
                        for (size_t lo = 0; lo < c->user_label_offset_count; lo++) {
                            if (c->user_label_offsets[lo].func_idx == current_fn_idx &&
                                c->user_label_offsets[lo].ir_label == ir_lbl2) {
                                off2 = c->user_label_offsets[lo].text_offset;
                                break;
                            }
                        }
                    }
                }
                int64_t diff = (int64_t)off1 - (int64_t)off2;
                dr->target_data_offset = (size_t)diff;
                snprintf(dr->target_extern_name, sizeof(dr->target_extern_name),
                         ".L%zu_%u - .L%zu_%u", current_fn_idx, (unsigned)ir_lbl1,
                         current_fn_idx, (unsigned)ir_lbl2);
                size_t patch_sz = dr->rodata_offset ? dr->rodata_offset : 4;
                if (dr->data_patch_offset + patch_sz <= c->out.data_section.length) {
                    if (patch_sz == 8) {
                        memcpy(c->out.data_section.data + dr->data_patch_offset, &diff, 8);
                    } else {
                        int32_t diff32 = (int32_t)diff;
                        memcpy(c->out.data_section.data + dr->data_patch_offset, &diff32, 4);
                    }
                }
            }
        }
    }

    /* text_offset was already set in compile.h BEFORE the prologue was emitted,
     * so fn->text_offset correctly points to the function's first byte. */
    if (is_ms_fn && BE(c)) {
        ((ZeroCCISABackend *)BE(c))->conv = orig_conv;
        c->regalloc.custom_callee_saved_gpr_mask = 0;
        c->regalloc.call_clobbered_gpr_mask = 0;
    }
}
