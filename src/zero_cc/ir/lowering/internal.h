/* AST Lowering - Internal Declarations
 *
 * Private internal header for AST lowering module.
 * Contains forward declarations and shared types.
 */

#ifndef ZERO_CC_PARSER_AST_LOWERING_INTERNAL_H
#define ZERO_CC_PARSER_AST_LOWERING_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "zero_cc/types/types.h"
#include "zero_cc/types/type_funcs.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/ir/ir_emit_ops.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/emit_helpers.h"
#include "zero_cc/types/vregs.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/common/arena.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/opt/opt_pass.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/live_range.h"
#include "zero_cc/ir/lowering_state.h"
#include "zero_cc/ir/label_patcher.h"

/* Forward declarations */
void lower_node(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
int lower_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
ZeroCCFunction *zero_cc_resolve_callee(ZeroCCCompiler *c, const char *name);

/* GNU __int128 (Sprint 109): emit a constant-count 128-bit shift of the
 * (lo,hi) pair (s_lo,s_hi) into (dlo,dhi). op is TK_SHL or TK_SHR.  A TK_SHR
 * is logical (unsigned) or arithmetic (signed_ - sign-filling) per the
 * operand type. Defined in lowering/binop.c; shared with the
 * compound-assignment path. */
void zc_emit_128_shift_var(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi,
                           int n, uint32_t op, bool signed_);
void zc_emit_128_shift(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi,
                       int64_t N, uint32_t op, bool signed_);

/* Evaluate an AST node as a compile-time integer constant (NODE_INT/BOOL,
 * casts, constant unops/binops/ternaries, __builtin_choose_expr,
 * __builtin_object_size, bitop builtins). Returns false when the node is
 * not a compile-time constant. Defined in lowering/builtins/builtins.c. */
bool zc_ast_const_eval(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                       ASTRef ref, int64_t *out);

void emit_ir_to_machine_code(ZeroCCCompiler *c, int32_t spill_base_offset);
void zero_cc_backend_emit_ir(ZeroCCCompiler *c, size_t fn_idx, bool is_ms_fn, const ISACallingConvention *orig_conv); /* Sprint 636 */
void zero_cc_reset_func_state(ZeroCCCompiler *c, size_t fn_idx);
/* C99 6.3.1.5: integer -> floating conversion. cvtsi2sd reads 64-bit
 * *unsigned* sources (unsigned long / pointers) as signed, so values with
 * the high bit set come out as (v - 2^64); the u64-aware path computes
 * cvtsi2sd((v>>1)|(v&1)) * 2.0 instead. Returns the fresh FP temp and sets
 * c->expr.is_float. If the source is not a 64-bit unsigned, this is a
 * plain cvtsi2sd. */
int zc_emit_int_to_double(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti);
/* As above; when `to_f32` the destination is a float, so a 64-bit source is
 * first pre-rounded (see lower_int64_jam_for_float) to avoid double rounding. */
int zc_emit_int_to_fp(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti, bool to_f32);
int lower_int64_jam_for_float(ZeroCCCompiler *c, int v);
/* 32-bit targets (wide32.c): int <-> fp conversions beyond one signed word. */
int zc_wide32_int_to_fp(ZeroCCCompiler *c, int src, const TypeInfo *src_ti);
int zc_wide32_fp_to_u32(ZeroCCCompiler *c, int d);
int zc_wide32_fp_to_i64(ZeroCCCompiler *c, int d);
/* __int128 (GPR128 temp) -> float/double, correctly rounded (zero_rt helper). */
void zc_register_rt_helper(ZeroCCCompiler *c, const char *fn);
void zc_emit_rt_call_4int(ZeroCCCompiler *c, const char *fn, const int at[4]);
int zc_emit_global_fp_compound(ZeroCCCompiler *c, int op, bool is_f32, int gaddr, int rhs);
int zc_inline_ret_to_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef expr, int res);
int zc_emit_128_to_fp(ZeroCCCompiler *c, int src128, bool is_unsigned, bool to_f32);
int lower_local_init_value(ZeroCCCompiler *c, int src, const ZeroCCType *type, int is128);
/* True when AST node `n` has type float (single precision). */
bool zc_node_is_f32(ZeroCCCompiler *c, const ZeroCCASTNode *n);
/* True when AST node `n` has an 8-byte type. */
bool zc_node_is_64bit(ZeroCCCompiler *c, const ZeroCCASTNode *n);
bool zc_node_int_fits_32(ZeroCCCompiler *c, const ZeroCCASTNode *n);
/* Same, for the integer value of AST expression `ref`: takes the source type
 * from the node (a ULL/UL literal counts as unsigned 64-bit). */
int zc_emit_int_to_double_node(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int src_temp, bool to_f32);

/* Rodata offset of a double literal (8-byte aligned), registered on demand. */
int zc_rodata_double_offset(ZeroCCCompiler *c, double val);

/* Resolve a local variable's symbol using the index stashed at parse time
 * (node->aux.step = index into c->loc.syms + 1, 0 = not stashed), falling
 * back to a by-name lookup.  The by-name table is latest-wins: with sibling
 * blocks reusing a name it resolves the shadowing symbol, which is wrong
 * for type-dependent initializers (aggregate/string initializers must see
 * the symbol that owned the declaration they belong to). */
static inline ZeroCCSym *lowering_local_sym(ZeroCCCompiler *c, const ZeroCCASTNode *node,
                                            const char *name) {
    if (node && node->aux.step != 0) {
        size_t i = (size_t)(node->aux.step - 1);
        if (i < c->loc.count) return &c->loc.syms[i];
    }
    return name ? zero_cc_find_local(c, name) : NULL;
}

static inline bool zc_type_contains_array_depth(ZeroCCCompiler *c, const ZeroCCType *t, int depth) {
    if (!t || depth > 32) return false;
    if (t->tag == TYPE_ARRAY) return true;
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        const ZeroCCType *st = (!t->members && c && t->struct_name[0])
            ? zero_cc_find_struct(c, t->struct_name) : t;
        if (!st || !st->members) return false;
        for (size_t i = 0; i < st->member_count; i++) {
            const ZeroCCStructMember *m = &st->members[i];
            if (m->tag == TYPE_ARRAY) return true;
            if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
                if (zc_type_contains_array_depth(c, m->base, depth + 1)) return true;
            }
        }
    }
    return false;
}

static inline bool zc_type_contains_array(ZeroCCCompiler *c, const ZeroCCType *t) {
    return zc_type_contains_array_depth(c, t, 0);
}

/* Explicit expression-lowering result value (replaces c->expr.* side-channel). */
typedef struct {
    int temp;
    uint8_t is_float;
    uint8_t is_128;
    uint8_t is_64;
    uint8_t cx_valid;
    int cx_rr;
    int cx_ri;
    int cx_esz;
    int half_bits_temp;
    int half_value_temp;
} ZcExprVal;

ZcExprVal lower_expr_val(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);

/* Emit function prologue directly (without IR instruction) */
void emit_prologue_mc(ZeroCCCompiler *c, size_t frame_size);
void emit_return_jumps(ZeroCCCompiler *c);

/* Sprint 72: a static local whose ADDRESS is materialized in this function
 * (sym->static_addr_taken, set by the pre-scan) must be reached through its
 * stable data-section object, not its frame-relative mirror slot - the slot
 * is dead once the function returns and the epilogue mirror is skipped for
 * such statics. Value-only statics (and every non-static local) keep the
 * frame slot, so this is a no-op for the common case. */
static inline int zc_sym_uses_data_section(const ZeroCCSym *sym) {
    return sym && sym->is_static_local && sym->static_addr_taken;
}

/* Materialize the address of a local symbol (base + `extra` bytes) in a
 * fresh temp.  Uses the data-section object for address-taken statics and
 * the frame-relative slot otherwise. `extra` must be a compile-time
 * constant (runtime offsets are handled by the caller). A by-reference
 * capture pointer parameter yields the pointer VALUE (the storage
 * address itself) - `&captured` in the nested body is the enclosing
 * storage address. */
static inline int zc_sym_addr(ZeroCCCompiler *c, const ZeroCCSym *sym, int32_t extra) {
    int a = c->ir.next_temp_id++;
    if (sym->is_vla_struct) {
        /* The slot holds the object pointer (runtime-allocated storage),
         * not an inline copy - load it. */
        ir_emit_load(c, a, BE(c)->fp_reg, -sym->stack_offset);
        if (extra != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)extra);
            int na = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)na, (uint32_t)a, (uint32_t)o);
            a = na;
        }
        return a;
    }
    if (sym->is_capture_mirror) {
        if (sym->is_promoted) ir_emit_mov_reg(c, a, (uint32_t)sym->promoted_vreg);
        else ir_emit_load(c, a, BE(c)->fp_reg, -sym->stack_offset);
        if (extra != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)extra);
            int na = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)na, (uint32_t)a, (uint32_t)o);
            a = na;
        }
        return a;
    }
    if (zc_sym_uses_data_section(sym)) {
        ir_emit_mov_global(c, (uint32_t)a, sym->static_global_name);
        if (extra != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)extra);
            int na = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)na, (uint32_t)a, (uint32_t)o);
            a = na;
        }
    } else {
        ir_emit_lea(c, a, BE(c)->fp_reg, -sym->stack_offset + extra);
    }
    return a;
}

/* Load the 8 bytes at a local symbol's storage (+ `extra`) into `dest`.
 * Data-section object for address-taken statics, frame slot otherwise.
 * A by-reference capture pointer parameter dereferences the pointer
 * value first (the 8-byte read may over-read adjacent enclosing-frame
 * bytes for narrow types; the caller's int-extend fixes the value). */
static inline void zc_sym_load(ZeroCCCompiler *c, const ZeroCCSym *sym, int32_t extra, int dest) {
    if (sym->is_capture_mirror) {
        int p = zc_sym_addr(c, sym, 0);
        if (extra != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)extra);
            int p2 = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)p2, (uint32_t)p, (uint32_t)o);
            p = p2;
        }
        ir_emit_deref(c, dest, p);
        return;
    }
    if (zc_sym_uses_data_section(sym)) {
        int a = zc_sym_addr(c, sym, extra);
        ir_emit_deref(c, dest, a);
    } else {
        ir_emit_load(c, dest, BE(c)->fp_reg, -sym->stack_offset + extra);
    }
}

/* _Bool rvalue load: read the object byte, never the full 8-byte slot. A
 * _Bool can be narrow-written through a pointer (a byte store), leaving the
 * slot's upper bytes stale; an 8-byte load would read them and the 0/1
 * normalization would trip on their garbage. */
static inline void zc_sym_load_bool(ZeroCCCompiler *c, const ZeroCCSym *sym, int dest) {
    if (sym->is_capture_mirror) {
        int p = zc_sym_addr(c, sym, 0);
        ir_emit_load_byte(c, dest, p);
        return;
    }
    if (zc_sym_uses_data_section(sym)) {
        int a = zc_sym_addr(c, sym, 0);
        ir_emit_load_byte(c, dest, a);
    } else {
        int a = zc_alloc_temp(c);
        ir_emit_lea(c, a, BE(c)->fp_reg, -sym->stack_offset);
        ir_emit_load_byte(c, dest, a);
    }
}

/* Store the 8 bytes in `val` at a local symbol's storage (+ `extra`).
 * A by-reference capture pointer parameter stores through the pointer
 * with the symbol's own width (never wider - the storage is a narrow
 * enclosing local and an 8-byte store would clobber its neighbours). */
static inline void zc_sym_store(ZeroCCCompiler *c, const ZeroCCSym *sym, int32_t extra, int val) {
    if (sym->is_capture_mirror) {
        int p = zc_sym_addr(c, sym, 0);
        if (extra != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)extra);
            int p2 = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)p2, (uint32_t)p, (uint32_t)o);
            p = p2;
        }
        size_t w = sym->type.size > 0 ? sym->type.size : 8;
        if (w >= 8)      ir_emit_store_64(c, (uint32_t)val, (uint32_t)p);
        else if (w == 4) ir_emit_store_32(c, (uint32_t)val, (uint32_t)p);
        else if (w == 2) ir_emit_store_16(c, (uint32_t)val, (uint32_t)p);
        else             ir_emit_store_byte(c, (uint32_t)val, (uint32_t)p);
        return;
    }
    if (zc_sym_uses_data_section(sym)) {
        int a = zc_sym_addr(c, sym, extra);
        ir_emit_store_64(c, (uint32_t)val, (uint32_t)a);
    } else {
        ir_emit_store(c, val, BE(c)->fp_reg, -sym->stack_offset + extra);
    }
}

/* ILP32: store an 8-byte integer initializer leaf at frame offset `off`.
 * A 32-bit-wide source widens to a (lo,hi) pair first; a plain store wrote
 * only the low word. */
static inline bool zc_store_i64_leaf32(ZeroCCCompiler *c, ZeroCCASTNode *node,
                                       int val, int32_t off, size_t sz) {
    if (!zc_target_is_32bit(c) || sz != 8) return false;
    if (!c->expr.is_64) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        int w = zc_alloc_temp(c);
        if (ti && (ti->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext32_64(c, w, val);
        else ir_emit_sext32_64(c, w, val);
        val = w;
    }
    int a = zc_alloc_temp(c);
    ir_emit_lea(c, a, TEMP_NONE, off);
    ir_emit_store64(c, val, a, 0);
    c->expr.is_64 = 0;
    return true;
}

/* Sprint 170 (rv32 i64): 64-bit (lo,hi) pair load/store of a local symbol.
 * `dest`/`val` are GPR64 temps (a (lo,hi) 32-bit GPR pair). The value lives
 * as two adjacent 32-bit words at the symbol's frame slot (or data-section
 * object). Frame slots materialize the address with a LEA then use the
 * pointer-form 64-bit load/store (the frame-load OP_MOV convention only
 * expresses a single 32-bit word on rv32). rv32 only. */
static inline void zc_sym_load64(ZeroCCCompiler *c, const ZeroCCSym *sym, int32_t extra, int dest) {
    if (zc_sym_uses_data_section(sym)) {
        int a = zc_sym_addr(c, sym, extra);
        ir_emit_load64(c, dest, a, 0);
    } else {
        int a = c->ir.next_temp_id++;
        ir_emit_lea(c, a, BE(c)->fp_reg, -sym->stack_offset + extra);
        ir_emit_load64(c, dest, a, 0);
    }
}
static inline void zc_sym_store64(ZeroCCCompiler *c, const ZeroCCSym *sym, int32_t extra, int val) {
    if (zc_sym_uses_data_section(sym)) {
        int a = zc_sym_addr(c, sym, extra);
        ir_emit_store64(c, val, a, 0);
    } else {
        int a = c->ir.next_temp_id++;
        ir_emit_lea(c, a, BE(c)->fp_reg, -sym->stack_offset + extra);
        ir_emit_store64(c, val, a, 0);
    }
}

/* C99 narrow-integer width semantics. The machine word is 64 bits, so
 * 1/2/4-byte integer values must be explicitly extended to full width at
 * every load/use boundary, otherwise overflowed `int` results keep 64-bit
 * residue and compare/store wrong. Returns 1/2/4 for narrow int scalars,
 * 0 otherwise; *sign gets 1 for signed, 0 for unsigned. */
static inline int zero_cc_narrow_int_width(const ZeroCCType *t, int *sign) {
    if (!t) return 0;
    switch (t->tag) {
        case TYPE_BOOL:   *sign = 0; return 1;
        case TYPE_INT8:   *sign = 1; return 1;
        case TYPE_UINT8:  *sign = 0; return 1;
        case TYPE_INT16:  *sign = 1; return 2;
        case TYPE_UINT16: *sign = 0; return 2;
        case TYPE_INT32:  *sign = 1; return 4;
        case TYPE_UINT32: *sign = 0; return 4;
        case TYPE_ENUM:   *sign = 1; return 4;
        default: return 0;
    }
}

/* _Bool holds 0 or 1, never the source's low byte. Normalize an integer
 * temp in place with !!temp (two lnots: test+setcc+movzx each), safe on any
 * integer value. */
static inline void lower_bool_normalize(ZeroCCCompiler *c, int temp) {
    /* cmp + cond_set, the same idiom as `!` on a _Bool operand: OP_LNOT's
     * 32-bit riscv lowering is broken (emits x86 testq + a bogus sub), so
     * a double-LNOT normalize miscompiles on riscv32. */
    ir_emit_cmp_zero(c, temp);
    ir_emit_cond_set(c, temp, CC_NE);
}

/* _Bool from a double: value != 0.0 (C99 6.3.1.2), NOT a truncating
 * conversion - (_Bool)0.5 == 1 while cvttsd2si would give 0. Returns a
 * fresh integer temp holding 0 or 1. Mirrors the float-condition idiom in
 * ctrl.c. */
static inline int lower_bool_from_double(ZeroCCCompiler *c, int temp) {
    int zero_i = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero_i, 0);
    int zero_f = zc_alloc_temp(c);
    ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
    int cmp_i = zc_alloc_temp(c);
    ir_emit_cmp(c, temp, zero_f);
    ir_emit_cond_set(c, cmp_i, CC_NE);
    return cmp_i;
}

/* Emit in-place sext/zext for a narrow int temp (no-op for 8-byte/pointer types). */
static inline void zero_cc_emit_int_extend(ZeroCCCompiler *c, int temp, const ZeroCCType *t) {
    (void)c;
    if (t && t->tag == TYPE_BOOL) { lower_bool_normalize(c, temp); return; }
    int sign = 0;
    int w = zero_cc_narrow_int_width(t, &sign);
    if (w == 0) return;
    if (sign) ir_emit_sext(c, temp, w);
    else ir_emit_zext(c, temp, w);
}

/* Find type of a local or global identifier */
static inline const ZeroCCType *find_ident_zero_type(ZeroCCCompiler *c, const char *name) {
    ZeroCCSym *sym = zero_cc_find_local(c, name);
    if (sym) return &sym->type;
    ZeroCCGlobalVar *gv = find_global_var(c, name);
    if (gv) return &gv->type;
    return NULL;
}

/* Helper: Get function currently being lowered */
static inline ZeroCCFunction *zero_cc_get_current_fn(ZeroCCCompiler *c) {
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        return &c->syms.functions[c->lowering.current_func_idx];
    }
    return NULL;
}

/* Helper: Get current function's return type */
static inline ZeroCCType zero_cc_get_current_fn_ret_type(ZeroCCCompiler *c) {
    ZeroCCFunction *fn = zero_cc_get_current_fn(c);
    if (fn) {
        return fn->return_type;
    }
    return zero_cc_type_int();
}

/* Sprint 158 (external ABI interop): System V AMD64 class merge for the
 * 8-byte units of a 9-16 byte struct/union argument or return value.
 * Returns true when unit `u` (0 or 1, covering bytes [8u, 8u+8)) must
 * travel in an SSE register (XMM); false = INTEGER register (GPR).
 * Members are walked in declaration order: a unit is SSE when a
 * float/double member starts in it or straddles it (long double and
 * other >8B members are conservatively treated as integer units - the
 * x86-64 corner cases the interop corpus does not exercise).  All-int
 * structs stay GPR (the pre-Sprint-158 behavior); all-FP structs move
 * to the XMM pair (pre-158 they wrongly rode GPR chunks, which gcc
 * interop exposed in test/abi_interop/s03_struct16).  Per System V
 * AMD64 ABI §3.2.3, INTEGER dominates SSE: if any integer, pointer, or
 * non-zero bitfield member overlaps the eightbyte (including inside a
 * union), the eightbyte is INTEGER, not SSE.
 *
 * Sprint 449: the walk recurses through array, _Complex and nested
 * struct/union members, and the TypeInfo twin below must agree with
 * it exactly - caller-side marshalling classifies with TypeInfo while
 * callee-side parameter saves and returns classify with ZeroCCType.
 * Pointer members are never unwrapped: struct { float *p; ... } is
 * INTEGER in that unit however FP the pointee is. */
static inline int zc_zt_unit_class(const ZeroCCType *t, size_t off,
                                   size_t lo, size_t hi, int depth) {
    if (!t || depth > 16 || t->size == 0) return 0;
    if (off >= hi || off + t->size <= lo) return 0;
    if (t->is_complex) {
        if (t->base && (t->base->tag == TYPE_FLOAT || t->base->tag == TYPE_DOUBLE) &&
            !t->base->is_long_double && !t->base->is_float128 && !t->base->is_decimal) {
            return 1;
        }
        return 2;
    }
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) {
        if (!t->is_long_double && !t->is_float128 && t->size <= 8) {
            return 1;
        }
        return 2;
    }
    if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
        size_t esz = t->base->size;
        size_t count = t->array_len ? t->array_len : t->size / esz;
        size_t first = (lo > off) ? (lo - off) / esz : 0;
        int cls = 0;
        for (size_t i = first; i < count && off + i * esz < hi; i++) {
            cls |= zc_zt_unit_class(t->base, off + i * esz, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    if ((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->members) {
        int cls = 0;
        for (size_t m = 0; m < t->member_count; m++) {
            const ZeroCCStructMember *mm = &t->members[m];
            if (mm->size == 0) continue;
            if (mm->is_bitfield) {
                if (mm->bit_width == 0) continue;
                size_t mlo = off + mm->offset;
                if (mlo < hi && mlo + mm->size > lo) return 2;
                continue;
            }
            size_t mlo = off + mm->offset;
            if (mlo >= hi || mlo + mm->size <= lo) continue;
            if (mm->is_complex) {
                if (mm->base && (mm->base->tag == TYPE_FLOAT || mm->base->tag == TYPE_DOUBLE) &&
                    !mm->base->is_long_double && !mm->base->is_float128 && !mm->base->is_decimal) {
                    cls |= 1;
                } else {
                    return 2;
                }
            } else if (mm->tag == TYPE_FLOAT || mm->tag == TYPE_DOUBLE) {
                if ((!mm->base || (!mm->base->is_long_double && !mm->base->is_float128)) &&
                    mm->size <= 8) {
                    cls |= 1;
                } else {
                    return 2;
                }
            } else if (mm->tag == TYPE_ARRAY && mm->base && mm->base->size > 0) {
                size_t esz = mm->base->size;
                size_t count = mm->size / esz;
                size_t first = (lo > mlo) ? (lo - mlo) / esz : 0;
                for (size_t i = first; i < count && mlo + i * esz < hi; i++) {
                    cls |= zc_zt_unit_class(mm->base, mlo + i * esz, lo, hi, depth + 1);
                    if (cls & 2) return cls;
                }
            } else if ((mm->tag == TYPE_STRUCT || mm->tag == TYPE_UNION) && mm->base) {
                cls |= zc_zt_unit_class(mm->base, mlo, lo, hi, depth + 1);
            } else {
                return 2;
            }
            if (cls & 2) return cls;
        }
        return cls;
    }
    return 2;
}

static inline bool zc_struct_unit_is_fp(const ZeroCCType *t, int u) {
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION)) return false;
    size_t lo = (size_t)u * 8;
    return zc_zt_unit_class(t, 0, lo, lo + 8, 0) == 1;
}

/* Same classification for the semantic TypeInfo (fields with offsets and
 * member TypeInfo*s) - the form the call/return lowering usually holds.
 * Must agree with zc_zt_unit_class on every shape (Sprint 449). */
static inline int zc_ti_unit_class(const TypeInfo *t, size_t off,
                                   size_t lo, size_t hi, int depth) {
    if (!t || depth > 16) return 0;
    size_t sz = type_size(t);
    if (sz == 0 || off >= hi || off + sz <= lo) return 0;
    if (t->kind == TYPE_KIND_COMPLEX && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        if ((base->kind == TYPE_KIND_FLOAT || base->kind == TYPE_KIND_DOUBLE) &&
            !base->is_long_double && !base->is_float128 && !base->is_decimal) {
            return 1;
        }
        return 2;
    }
    if (t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE) {
        if (!t->is_long_double && !t->is_float128 && sz <= 8) {
            return 1;
        }
        return 2;
    }
    if (t->kind == TYPE_KIND_ARRAY && t->details.array.base) {
        const TypeInfo *base = t->details.array.base;
        size_t esz = type_size(base);
        if (esz == 0) return 0;
        size_t count = t->details.array.count ? t->details.array.count : sz / esz;
        size_t first = (lo > off) ? (lo - off) / esz : 0;
        int cls = 0;
        for (size_t i = first; i < count && off + i * esz < hi; i++) {
            cls |= zc_ti_unit_class(base, off + i * esz, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    if ((t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION) &&
        t->details.record.fields) {
        int cls = 0;
        for (size_t m = 0; m < t->details.record.field_count; m++) {
            const struct StructField *mm = &t->details.record.fields[m];
            if (!mm->type) continue;
            if (mm->is_bitfield) {
                if (mm->bit_width == 0) continue;
                size_t msz = type_size(mm->type);
                size_t mlo = off + mm->offset;
                if (mlo < hi && mlo + (msz ? msz : 1) > lo) return 2;
                continue;
            }
            cls |= zc_ti_unit_class(mm->type, off + mm->offset, lo, hi, depth + 1);
            if (cls & 2) return cls;
        }
        return cls;
    }
    return 2;
}

static inline bool zc_typeinfo_unit_is_fp(const TypeInfo *t, int u) {
    if (!t || (t->kind != TYPE_KIND_STRUCT && t->kind != TYPE_KIND_UNION)) return false;
    size_t lo = (size_t)u * 8;
    return zc_ti_unit_class(t, 0, lo, lo + 8, 0) == 1;
}

/* Decoupled ABI query: check if an 8B unit of a struct/union is an FP/SSE class unit */
static inline bool zc_abi_unit_is_fp(ZeroCCCompiler *c, const TypeInfo *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_typeinfo_unit_is_fp(t, u);
}

static inline bool zc_abi_struct_unit_is_fp(ZeroCCCompiler *c, const ZeroCCType *t, int u) {
    if (!zc_target_traits(c)->struct_units_split_fp) return false;
    return zc_struct_unit_is_fp(t, u);
}

/* FP-register ABI for scalar _Float16: the argument/return value
 * travels in an FP register - the binary16 bits in the low 16 bits -
 * sharing the single FP register stream with float/double. That is the
 * platform convention on every supported target: x86-64 System V
 * (gcc: xmm), AAPCS64/AAPCS (v/s registers) and the RISC-V psABI
 * (f registers, since ZeroCC's RISC-V targets always have FP regs).
 * MS-ABI and nested functions keep their existing conventions; those
 * call sites gate on that separately. */
static inline bool zc_isa_has_half_fp_abi(ZeroCCCompiler *c) {
    if (!c) return false;
    switch (c->tgt.isa) {
        case ISA_X86_64: case ISA_AARCH64: case ISA_AARCH32:
        case ISA_RISCV64: case ISA_RISCV32:
            return true;
        default:
            return false;
    }
}

static inline bool zc_half_fp_abi(ZeroCCCompiler *c, const ZeroCCType *t) {
    return t && t->is_half && t->size == 2 && zc_isa_has_half_fp_abi(c);
}

/* __bf16 travels exactly like _Float16 in the ABI (FP register, bits
 * in the low 16) on every supported target. */
static inline bool zc_bf16_fp_abi(ZeroCCCompiler *c, const ZeroCCType *t) {
    return t && t->is_bf16 && t->size == 2 && zc_isa_has_half_fp_abi(c);
}

/* _Float16 <-> double conversion emission (defined in
 * lowering/expr.c): emit the backend op where it is exact, else a
 * call to the zero_rt soft-float helpers (__truncdfhf2 single-rounding
 * / __extendhfdf2). Use these instead of ir_emit_cvtd2h/ir_emit_cvth2d
 * at value-semantics sites. */
void zc_emit_cvtd2h(ZeroCCCompiler *c, uint32_t dst, uint32_t src);
void zc_emit_cvth2d(ZeroCCCompiler *c, uint32_t dst, uint32_t src);
int zc_a32_reuse_half_store_bits(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int value);

/* __bf16 <-> double conversion emission (defined in
 * lowering/expr.c): narrowing calls the zero_rt helper
 * __truncdfbf2 (single-rounding); widening is native IR (bf16 bits
 * are a float's top 16 bits - shift, reinterpret, cvtss2sd). */
void zc_emit_cvtd2bf(ZeroCCCompiler *c, uint32_t dst, uint32_t src);
void zc_emit_cvtbf2d(ZeroCCCompiler *c, uint32_t dst, uint32_t src);

/* __float128 quad model (x86-64 only): a __float128 / _Float128 /
 * _Float64x rvalue is an ADDRESS-FORM 16-byte object holding true IEEE
 * binary128 bits (the _Complex/large-struct flow), and every operation
 * lowers to a libgcc-convention helper call against zero_rt's
 * soft_quad (__addtf3 & family: values travel in FP register pairs).
 * Other targets keep the historical double model (an 8-byte double in
 * the low half of a 16-byte object). Defined in lowering/expr.c. */
static inline bool zc_f128_active(ZeroCCCompiler *c) {
    return c && c->tgt.isa == ISA_X86_64;
}
/* Address of a fresh 16-byte frame object holding the constant. */
int zc_emit_f128_const(ZeroCCCompiler *c, uint64_t lo, uint64_t hi);
/* Address of a fresh object holding a copy of the object at src_addr. */
int zc_emit_f128_copy(ZeroCCCompiler *c, int src_addr);
/* Integer temp holding one 64-bit half (hi != 0: bits 64..127) of the
 * quad object at obj_addr. */
int zc_f128_half(ZeroCCCompiler *c, int obj_addr, int hi);
/* Address of a fresh object holding fn(a, b) for a tf3-style helper. */
int zc_emit_f128_binop(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr);
/* Integer temp holding the raw result of a tf2 compare helper. */
int zc_emit_f128_cmp_call(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr);
/* Conversions between an address-form quad object and scalar temps. */
int zc_emit_f128_to_double(ZeroCCCompiler *c, int addr);
int zc_emit_f128_to_float(ZeroCCCompiler *c, int addr);
int zc_emit_f128_to_int(ZeroCCCompiler *c, int addr, const TypeInfo *dst_ti);
int zc_emit_f128_to_int_sz(ZeroCCCompiler *c, int addr, size_t dsz, bool uns);
int zc_f128_convert_from(ZeroCCCompiler *c, int addr, int dst_kind,
                         size_t dst_size, bool dst_unsigned,
                         bool dst_is_half, bool dst_is_bf16);
int zc_f128_convert_from_zt(ZeroCCCompiler *c, int addr, const ZeroCCType *dst);
int zc_f128_convert_from_ti(ZeroCCCompiler *c, int addr, const TypeInfo *dst);
int zc_emit_f128_to_bool(ZeroCCCompiler *c, int addr);
int zc_emit_f128_from_double(ZeroCCCompiler *c, int fp_temp);
int zc_emit_f128_from_float(ZeroCCCompiler *c, int fp_temp);
int zc_emit_f128_from_int(ZeroCCCompiler *c, int int_temp, const TypeInfo *src_ti);
/* Convert an already-lowered temp (form described by ti and the
 * last_expr_is_* flags) to an address-form quad object. */
int zc_f128_convert_temp(ZeroCCCompiler *c, int temp, const TypeInfo *ti);
/* Lower an expression and return the address of an address-form quad
 * object holding its value, converting double/float/int/__int128
 * results through the tf helpers. Sets expr.is_float = 0. */
int zc_f128_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);

/* C23 decimal floating point (x86-64): BID bit patterns carried as
 * values — _Decimal32 in an integer temp (zero-extended pattern),
 * _Decimal64 in an FP temp (raw bits; only bit-preserving moves ever
 * touch it), _Decimal128 as an address-form 16-byte object like
 * __float128. Every operation lowers to a libgcc-convention __bid_*
 * helper call against zero_rt's soft_decimal. Defined in
 * lowering/expr.c. */
static inline bool zc_dec_active(ZeroCCCompiler *c) {
    return c && c->tgt.isa == ISA_X86_64;
}
/* 32/64/128 for a decimal TypeInfo / ZeroCCType, else 0. */
int zc_dec_width_ti(const TypeInfo *ti);
int zc_dec_width_zt(const ZeroCCType *zt);
/* Value temp holding the BID constant (lo, hi). */
int zc_emit_dec_const(ZeroCCCompiler *c, int width, uint64_t lo, uint64_t hi);
/* Value temp holding op(a, b) for a __bid_*3 helper ("add" etc.). */
int zc_emit_dec_binop(ZeroCCCompiler *c, int width, const char *op, int a, int b);
/* Integer temp holding the raw result of a __bid_*2 compare helper. */
int zc_emit_dec_cmp_call(ZeroCCCompiler *c, int width, const char *op, int a, int b);
/* Integer temp holding (value != 0) by exact BID bit inspection. */
int zc_emit_dec_to_bool(ZeroCCCompiler *c, int t, int width);
/* Convert an already-lowered value temp (type ti, form per the
 * last_expr_is_* flags) to the decimal type of the given width. */
int zc_dec_from_value(ZeroCCCompiler *c, int t, const TypeInfo *src_ti, int width);
/* Convert a decimal value temp of the given width to a non-decimal
 * (or other-width decimal) destination type. */
int zc_dec_to_value_ti(ZeroCCCompiler *c, int t, int width, const TypeInfo *dst_ti);
int zc_dec_to_value_zt(ZeroCCCompiler *c, int t, int width, const ZeroCCType *dst_zt);
/* Lower an expression and return its value converted to the decimal
 * type of the given width. */
int zc_dec_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int width);

/* Check if an AST reference evaluates to a struct/union in memory (an address temp) */
void zc_copy_object_words32(ZeroCCCompiler *c, int src, int32_t stack_offset, size_t sz);

/* Largest struct that fits one value temp: a pointer-sized word. Bigger
 * structs travel as an address (Sprint 441: 5-8B structs on 32-bit). */
static inline size_t zc_struct_value_max(ZeroCCCompiler *c) { return zc_target_is_32bit(c) ? 4 : 8; }

/* A 5-8B struct/union on a 32-bit target spans two words (Sprint 441). */
static inline bool zc_struct32_multiword(ZeroCCCompiler *c, const TypeInfo *ti, size_t sz) {
    return zc_target_is_32bit(c) && ti && sz > 4 && sz <= 8 &&
           (ti->kind == TYPE_KIND_STRUCT || ti->kind == TYPE_KIND_UNION);
}

static inline bool ast_expr_is_struct_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return false;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node) return false;
    if (node->tag == NODE_CALL) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) {
            bool is_ms = (c && c->tgt.isa == ISA_X86_64 && c->is_win64_abi);
            ZeroCCASTNode *cal = zero_cc_ast_get(arena, node->left);
            if (cal && cal->tag == NODE_IDENT && cal->s.str) {
                const ZeroCCFunction *cf = zero_cc_find_function(c, cal->s.str);
                if (!cf) cf = zero_cc_find_function_by_symbol(c, cal->s.str);
                if (cf && cf->is_ms_abi) is_ms = true;
            }
            if (!is_ms && cal) {
                TypeInfo *cti = ast_node_get_typeinfo(c, cal);
                if (cti && cti->kind == TYPE_KIND_POINTER && cti->details.pointer.base &&
                    cti->details.pointer.base->kind == TYPE_KIND_FUNCTION) {
                    if (cti->details.pointer.base->details.function.is_ms_abi) is_ms = true;
                } else if (cti && cti->kind == TYPE_KIND_FUNCTION) {
                    if (cti->details.function.is_ms_abi) is_ms = true;
                }
            }
            if (is_ms) {
                size_t sz = type_size(ti);
                if (sz != 1 && sz != 2 && sz != 4 && sz != 8) return true;
            }
            /* sret (address form) above the target's register-return limit:
             * 16 on 64-bit, 8 on RISC-V ILP32, 4 on AAPCS32. */
            if (type_size(ti) > (size_t)zc_target_ret_struct_max_regs_size(c)) return true;
        }
        /* Sprint 158: a 9-16B struct call with any SSE unit is
         * materialized into a stack object; consumers see its ADDRESS,
         * like the >16B sret form (value travels XMM, not GPR pair). */
        if (zc_target_traits(c)->struct_units_split_fp && type_is_struct_or_union(ti) &&
            type_size(ti) > 8 && type_size(ti) <= 16 &&
            (zc_typeinfo_unit_is_fp(ti, 0) || zc_typeinfo_unit_is_fp(ti, 1)))
            return true;
        /* Sprint 527: struct { long double x; } call returns in ST0 and
         * is materialized into a frame buffer (address form). */
        if (ti && ti->kind == TYPE_KIND_STRUCT && ti->details.record.tag &&
            c->tgt.isa == ISA_X86_64 && !c->is_win64_abi) {
            const ZeroCCType *st = zero_cc_find_struct(c, ti->details.record.tag);
            if (st && zc_abi_struct_x87_return(st)) return true;
        }
    } else if (node->tag == NODE_COMPOUND_LIT) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        /* Sprint 706: 9-16B FP-unit literals are address-form too (158). */
        if (type_is_struct_or_union(ti) && (type_size(ti) > (size_t)zc_target_ret_struct_max_regs_size(c) ||
            (type_size(ti) > 8 && type_size(ti) <= 16 && (zc_abi_unit_is_fp(c, ti, 0) || zc_abi_unit_is_fp(c, ti, 1))))) return true;
    } else if (node->tag == NODE_UNOP && (node->aux.op == '*' || node->aux.op == TK_STAR)) {
        /* A multi-chunk struct deref (p_size > 8) yields the ADDRESS (see
         * lower_expr_unop), so consumers read chunks from ptr + i*8. */
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti) && type_size(ti) > zc_struct_value_max(c)) return true;
        ZeroCCASTNode *in = zero_cc_ast_get(arena, node->left);
        if (in && in->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, in->s.str);
            if (sym && sym->type.base && zero_cc_type_is_struct_or_union(sym->type.base) && sym->type.base->size > zc_struct_value_max(c)) return true;
            ZeroCCGlobalVar *gv = find_global_var(c, in->s.str);
            if (gv && gv->type.base && zero_cc_type_is_struct_or_union(gv->type.base) && gv->type.base->size > zc_struct_value_max(c)) return true;
        }
    } else if (node->tag == NODE_INDEX) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
        ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
        if (ln && ln->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, ln->s.str);
            if (sym && sym->type.base && zero_cc_type_is_struct_or_union(sym->type.base)) return true;
        }
    } else if (node->tag == NODE_IDENT) {
        if (!zero_cc_find_local(c, node->s.str)) {
            ZeroCCGlobalVar *gv = find_global_var(c, node->s.str);
            if (gv && zero_cc_type_is_struct_or_union(&gv->type)) return true;
            ZeroCCFunction *xfn = zero_cc_find_function(c, node->s.str);
            if (xfn && xfn->is_external && zero_cc_type_is_struct_or_union(&xfn->return_type)) return true;
        }
    } else if (node->tag == NODE_MEMBER) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
    } else if (node->tag == NODE_ASSIGN) {
        /* A struct/union assignment expression (>8B) lowers to the
         * DESTINATION's address: the value stored is the expression's
         * value, so consumers (chained assigns `c = a = y;`, call args,
         * returns) copy from the destination object (c-torture
         * compile/pr71109 - the generic fallback in
         * zero_cc_emit_struct_copy_to_addr used to leave the value temp
         * undefined for these). */
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti) && type_size(ti) > zc_struct_value_max(c)) return true;
    } else if (node->tag == NODE_TERNARY) {
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti)) return true;
        if (ast_expr_is_struct_addr(c, arena, node->right) ||
            ast_expr_is_struct_addr(c, arena, node->aux.alt)) return true;
    } else if (node->tag == NODE_COMMA) {
        return ast_expr_is_struct_addr(c, arena, node->right);
    } else if (node->tag == NODE_VA_ARG) {
        /* va_arg(ap, struct S) with sizeof(S) > 16 yields the hidden
         * pointer to the caller's variadic copy (SysV ABI) - an address.
         * Sprint 451: on the 32-bit targets every aggregate over one
         * word is address-form - 9-16B arrives by hidden pointer and
         * 5-8B is materialized into a stack object by the va_arg
         * lowering. */
        TypeInfo *ti = ast_node_get_typeinfo(c, node);
        if (type_is_struct_or_union(ti) &&
            (type_size(ti) > 16 || (zc_target_is_32bit(c) && type_size(ti) > 4)))
            return true;
        /* Sprint 527: LD-member struct va_arg is MEMORY class at any
         * size; the reader materializes a converted buffer (address). */
        if (ti && ti->kind == TYPE_KIND_STRUCT && ti->details.record.tag &&
            c->tgt.isa == ISA_X86_64 && !c->is_win64_abi) {
            const ZeroCCType *st = zero_cc_find_struct(c, ti->details.record.tag);
            if (st && zc_abi_type_has_ld_member(st)) return true;
        }
    }
    return false;
}

/* Copy n bytes from src (address temp) to dst (address temp) with a real
 * IR loop of 8-byte chunks. A straight-line unroll would emit 4+ insns per
 * chunk - a 128KB by-value struct argument (c-torture execute/pr23135) is
 * 16K chunks and would blow both the JIT compile time and the 16-bit
 * per-function temp budget. A fixed set of temps is reused per iteration. */
/* Store the LOW `rem` (1..7) bytes of the 64-bit value `val` starting at
 * address temp `base_addr`.  rem 1,2,4 are a single narrow store; rem 3,5,6,7
 * spill the value to a scratch frame slot and copy byte-by-byte -
 * extracting a byte at offset >= 2 needs a shift temp, whose allocation
 * collides with live values in large functions and silently drops the byte
 * (c-torture execute/va-arg-22: an 11-byte struct's 3rd tail byte was
 * stored twice as the first). Shared by the struct-copy / 9-16B
 * secondary-register store paths in lowering/expr.c and
 * lowering/stmt.c. */
static inline void zc_store_low_bytes(ZeroCCCompiler *c, int val, int base_addr, size_t rem) {
    if (rem <= 2 || rem == 4) {
        if (rem == 4) ir_emit_store_32(c, val, base_addr);
        else if (rem == 2) ir_emit_store_16(c, val, base_addr);
        else ir_emit_store_byte(c, val, base_addr);
        return;
    }
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t scratch = c->loc.stack_frame;
    ir_emit_store(c, val, BE(c)->fp_reg, -scratch);
    int sa = c->ir.next_temp_id++;
    ir_emit_lea(c, sa, BE(c)->fp_reg, -scratch);
    for (size_t b = 0; b < rem; b++) {
        int bv = c->ir.next_temp_id++;
        int saddr = sa;
        int da = base_addr;
        if (b) {
            int t = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, t, (int)b);
            saddr = c->ir.next_temp_id++;
            ir_emit_add(c, saddr, sa, t);
            int t2 = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, t2, (int)b);
            da = c->ir.next_temp_id++;
            ir_emit_add(c, da, base_addr, t2);
        }
        ir_emit_load_byte(c, bv, saddr);
        ir_emit_store_byte(c, bv, da);
    }
}

static inline void zc_emit_mem_copy(ZeroCCCompiler *c, int src, int dst, size_t n) {
    if (n == 0) return;
    int word_sz = zc_target_slot_size(c);
    size_t full = n / (size_t)word_sz;
    size_t tail = n % (size_t)word_sz;
    int s = c->ir.next_temp_id++;
    int d = c->ir.next_temp_id++;
    int v = c->ir.next_temp_id++;
    int step = c->ir.next_temp_id++;
    ir_emit_mov_reg(c, s, src);
    ir_emit_mov_reg(c, d, dst);
    ir_emit_mov_imm(c, step, word_sz);
    if (full > 0) {
        int cnt = c->ir.next_temp_id++;
        int one = c->ir.next_temp_id++;
        ir_emit_mov_imm(c, cnt, (int32_t)full);
        ir_emit_mov_imm(c, one, 1);
        uint16_t loop = c->ir.next_label++;
        ir_emit_label(c, loop);
        if (word_sz == 4) {
            ir_emit_load_32(c, v, s);
            ir_emit_store_32(c, v, d);
        } else {
            ir_emit_deref(c, v, s);
            ir_emit_store_64(c, v, d);
        }
        ir_emit_add(c, s, s, step);
        ir_emit_add(c, d, d, step);
        ir_emit_sub(c, cnt, cnt, one);
        ir_emit_jne(c, cnt, loop);
    }
    if (tail > 0) {
        /* Tail: copy ALL `tail` bytes, decomposed into 4+2+1 units -
         * a single 4/2/1 unit drops the bytes beyond its width (a
         * 35-byte struct lost its 35th byte; c-torture
         * execute/va-arg-22). */
        size_t rem = tail;
        if (rem >= 4) {
            ir_emit_load_32(c, v, s);
            ir_emit_store_32(c, v, d);
            int o4 = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, o4, 4);
            ir_emit_add(c, s, s, o4);
            ir_emit_add(c, d, d, o4);
            rem -= 4;
        }
        if (rem >= 2) {
            ir_emit_load_16(c, v, s);
            ir_emit_store_16(c, v, d);
            int o2 = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, o2, 2);
            ir_emit_add(c, s, s, o2);
            ir_emit_add(c, d, d, o2);
            rem -= 2;
        }
        if (rem >= 1) {
            ir_emit_load_byte(c, v, s);
            ir_emit_store_byte(c, v, d);
        }
    }
}



/* Sprint 527: long double members inside a by-value struct. The internal
 * object model keeps a double-width value in the low 8 bytes of each
 * 16-byte LD slot; the SysV x86-64 boundary object carries true 80-bit
 * x87 values. Memory-struct copies crossing that boundary (caller stack
 * arg, callee param save, sret return both sides) must convert each LD
 * slot, or the other compiler reads 0/garbage. Collect LD slot offsets
 * recursively (nested structs/unions, arrays, _Complex long double =
 * two slots). Returns count, or -1 past the cap. */
static inline int zc_ld_offsets_walk(const ZeroCCType *t, size_t base_off,
                                     size_t *offs, int n, int cap) {
    if (!t || n < 0) return n;
    if (t->is_complex) {
        bool ld = t->is_long_double || (t->base && t->base->is_long_double);
        if (ld) {
            if (n + 2 > cap) return -1;
            offs[n++] = base_off;
            offs[n++] = base_off + 16;
        }
        return n;
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            size_t moff = base_off + m->offset;
            if (m->is_bitfield) continue;
            if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                size_t cnt = m->size / m->base->size;
                for (size_t k = 0; k < cnt; k++)
                    n = zc_ld_offsets_walk(m->base, moff + k * m->base->size,
                                           offs, n, cap);
            } else if (m->is_complex) {
                if (m->is_long_double) {
                    if (n + 2 > cap) return -1;
                    offs[n++] = moff;
                    offs[n++] = moff + 16;
                }
            } else if (m->is_long_double) {
                if (n + 1 > cap) return -1;
                offs[n++] = moff;
            } else if (m->base && (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION)) {
                n = zc_ld_offsets_walk(m->base, moff, offs, n, cap);
            }
            if (n < 0) return n;
        }
        return n;
    }
    if (t->tag == TYPE_ARRAY && t->base && t->base->size > 0) {
        size_t cnt = t->size / t->base->size;
        for (size_t k = 0; k < cnt; k++)
            n = zc_ld_offsets_walk(t->base, base_off + k * t->base->size,
                                   offs, n, cap);
        return n;
    }
    if (t->is_long_double) {
        if (n + 1 > cap) return -1;
        offs[n++] = base_off;
    }
    return n;
}

static inline bool zc_type_has_ld_member(const ZeroCCType *t) {
    size_t offs[8];
    return zc_ld_offsets_walk(t, 0, offs, 0, 8) != 0;
}

static inline void zc_x87_ld_out(ZeroCCCompiler *c, int32_t src, int32_t dst);
static inline void zc_x87_ld_in(ZeroCCCompiler *c, int32_t src, int32_t dst);
/* Convert every LD slot in place; x86-64 SysV only. */
static inline void zc_convert_ld_members(ZeroCCCompiler *c, int addr_temp,
                                         const ZeroCCType *t, bool outbound) {
    if (!t || addr_temp == TEMP_NONE) return;
    if (c->tgt.isa != ISA_X86_64 || c->is_win64_abi || zc_long_double_is_double(c)) return;
    size_t offs[256];
    int n = zc_ld_offsets_walk(t, 0, offs, 0, 256);
    if (n <= 0) return;
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int32_t scr_off = c->loc.stack_frame;
    int scr = c->ir.next_temp_id++;
    ir_emit_lea(c, scr, BE(c)->fp_reg, -scr_off);
    for (int i = 0; i < n; i++) {
        int aoff = addr_temp;
        if (offs[i] != 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, o, (int64_t)offs[i]);
            aoff = c->ir.next_temp_id++;
            ir_emit_add(c, aoff, addr_temp, o);
        }
        int aoff8 = c->ir.next_temp_id++;
        int o8 = c->ir.next_temp_id++;
        ir_emit_mov_imm(c, o8, 8);
        ir_emit_add(c, aoff8, aoff, o8);
        int scr8 = c->ir.next_temp_id++;
        ir_emit_add(c, scr8, scr, o8);
        int v = c->ir.next_temp_id++;
        if (outbound) {
            ir_emit_deref(c, v, aoff);
            ir_emit_store(c, v, BE(c)->fp_reg, -scr_off);
            zc_x87_ld_out(c, -scr_off, -scr_off);
            ir_emit_deref(c, v, scr);
            ir_emit_store_64(c, v, aoff);
            ir_emit_deref(c, v, scr8);
            ir_emit_store_64(c, v, aoff8);
        } else {
            ir_emit_deref(c, v, aoff);
            ir_emit_store(c, v, BE(c)->fp_reg, -scr_off);
            ir_emit_deref(c, v, aoff8);
            ir_emit_store(c, v, BE(c)->fp_reg, -(scr_off - 8));
            zc_x87_ld_in(c, -scr_off, -scr_off);
            ir_emit_deref(c, v, scr);
            ir_emit_store_64(c, v, aoff);
            ir_emit_mov_imm(c, v, 0);
            ir_emit_store_64(c, v, aoff8);
        }
    }
}

/* Check if an AST reference evaluates to a GNU vector object in memory
 * (an address temp). Vector-typed expressions lower to the vector's
 * address: binops/unops produce a per-lane stack temp, idents decay
 * (LEA), compound literals initialize in place. By-value vector call
 * results are materialized into an aligned stack temp (9-16B from the
 * VREG_0/VREG_2 pair, <=8B from VREG_0) and >16B (sret) results are the
 * hidden buffer address - so a NODE_CALL always yields an address. */
static inline bool ast_expr_is_vector_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return false;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node) return false;
    TypeInfo *ti = ast_node_get_typeinfo(c, node);
    if (!ti || !type_is_vector(ti)) return false;
    return true;
}

static inline void ir_emit_global_addr(ZeroCCCompiler *c, uint32_t temp, const ZeroCCGlobalVar *gv) {
    if (!gv) return;
    if (gv->is_tls && !c->jit.mode) ir_emit_tls_lea(c, temp, gv->name);
    else if (gv->is_dllimport) {
        char imp_name[140];
        snprintf(imp_name, sizeof(imp_name), "__imp_%s", gv->name);
        ir_emit_mov_global(c, temp, imp_name);
        ir_emit_deref(c, (int)temp, (int)temp);
    }
    else ir_emit_mov_global(c, temp, gv->name);
}

/* Phase 3b: lower the address of a function as a VALUE (assignment, call
 * argument, &f). Non-nested and capture-free nested functions are plain
 * symbols. A capturing nested function's mangled symbol has the hidden
 * capture params in its ABI, so the value must be its trampoline stub
 * instead: first build the static ctx object (by-reference capture =
 * address of the enclosing storage - or the pointer VALUE when the
 * resolved symbol is itself a capture pointer of the pointee type, as in
 * multi-level nesting where the name resolves to a mirror of a pointer
 * capture; by-value = the current value, or the address for >32B
 * objects, matching the big-struct pointer convention), then load the
 * stub's address. Returns the temp, or -1 on a diagnostic. */
static inline int zc_lower_fn_value(ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    /* Sprint 99: a nested function with nonlocal-goto pairs also needs
     * the trampoline + ctx (the pair words travel in the ctx even when
     * there are no captures). */
    if (!fn->is_nested ||
        (fn->nested_captured_count == 0 && fn->goto_pair_count == 0)) {
        int t = c->ir.next_temp_id++;
        ir_emit_mov_global(c, (uint32_t)t, zero_cc_fn_emit_symbol(fn));
        return t;
    }
    if (fn->tramp_stub_fn_idx < 0) {
        diag_report_error_at_token(c,
            "cannot take the address of nested function '%s' "
            "(capturing nested functions need trampoline support on this target)",
            fn->name);
        return -1;
    }
    ZeroCCGlobalVar *gv = find_global_var(c, fn->tramp_ctx_name);
    if (!gv) {
        diag_report_error_at_token(c, "internal: missing trampoline context for '%s'", fn->name);
        return -1;
    }
    int ctx = c->ir.next_temp_id++;
    ir_emit_global_addr(c, (uint32_t)ctx, gv);
    for (size_t ci = 0; ci < fn->nested_captured_count; ci++) {
        const char *cname = fn->param_names[ci];
        ZeroCCSym *sym = cname ? zero_cc_find_local(c, cname) : NULL;
        if (!sym) {
            diag_report_error_at_token(c,
                "cannot take the address of nested function '%s': captured variable not in scope",
                fn->name);
            return -1;
        }
        const ZeroCCType *pt = &fn->nested_capture_types[ci];
        /* ctx destination word: ctx + 32*ci (+8 for a second word) */
        int dst = ctx;
        if (ci > 0) {
            int o = c->ir.next_temp_id++;
            ir_emit_mov_imm(c, (uint32_t)o, (int64_t)(32 * ci));
            int d2 = c->ir.next_temp_id++;
            ir_emit_add(c, (uint32_t)d2, (uint32_t)ctx, (uint32_t)o);
            dst = d2;
        }
        if (fn->nested_capture_byref[ci]) {
            /* The ctx word must be the STORAGE ADDRESS the deeper
             * function's hidden pointer param should point at. For a
             * plain local that is &local; for a by-ref capture MIRROR
             * (multi-level nesting) the mirror's frame slot holds the
             * enclosing pointer itself, so zc_sym_addr returns that
             * pointer value - NOT the pointee (zc_sym_load would
             * dereference it, storing x instead of &x and making the
             * deeper function dereference an int as a pointer).
             * VLA params are never by-ref captures (scalar_small
             * excludes them), so no special case is needed. */
            int w = zc_sym_addr(c, sym, 0);
            ir_emit_store_64(c, (uint32_t)w, (uint32_t)dst);
        } else {
            size_t sz = pt->size ? pt->size : 8;
            if (sz > 32) {
                /* big-struct pointer convention: store the address */
                int a = zc_sym_addr(c, sym, 0);
                ir_emit_store_64(c, (uint32_t)a, (uint32_t)dst);
            } else {
                for (size_t off = 0; off < sz; off += 8) {
                    int v = c->ir.next_temp_id++;
                    zc_sym_load(c, sym, (int32_t)off, v);
                    if (off > 0) {
                        int o = c->ir.next_temp_id++;
                        ir_emit_mov_imm(c, (uint32_t)o, (int64_t)off);
                        int d2 = c->ir.next_temp_id++;
                        ir_emit_add(c, (uint32_t)d2, (uint32_t)dst, (uint32_t)o);
                        ir_emit_store_64(c, (uint32_t)v, (uint32_t)d2);
                    } else {
                        ir_emit_store_64(c, (uint32_t)v, (uint32_t)dst);
                    }
                }
            }
        }
    }
    /* Sprint 99: pair words after the captures (ctx offset 32*C + 16*i:
     * rbp at +0, rsp at +8). Same source rules as the direct-call site:
     * forward this function's own pair slots for the deeper ancestors,
     * and (LEA 0, SP snapshot) for this function's own frame. */
    if (fn->goto_pair_count > 0) {
        ZeroCCFunction *cur_fn3 = &c->syms.functions[c->lowering.current_func_idx];
        int my_depth = 0;
        for (size_t ai = cur_fn3->nested_enclosing_fn_idx;
             ai != (size_t)-1; ) {
            my_depth++;
            if (!c->syms.functions[ai].is_nested) break;
            ai = c->syms.functions[ai].nested_enclosing_fn_idx;
        }
        for (int pi = 0; pi < fn->goto_pair_count; pi++) {
            int base_off = (int)(32 * fn->nested_captured_count + 16 * pi);
            for (int w = 0; w < 2; w++) {
                int dst = c->ir.next_temp_id++;
                ir_emit_mov_imm(c, (uint32_t)dst, (int64_t)(base_off + 8 * w));
                int dst2 = c->ir.next_temp_id++;
                ir_emit_add(c, (uint32_t)dst2, (uint32_t)ctx, (uint32_t)dst);
                int val = c->ir.next_temp_id++;
                if (pi < my_depth) {
                    char nm[48];
                    snprintf(nm, sizeof(nm), w == 0 ? "__nlgbp_%d" : "__nlbsp_%d", pi);
                    ZeroCCSym *ps = zero_cc_find_local(c, nm);
                    if (ps) {
                        zc_sym_load(c, ps, 0, val);
                    } else {
                        diag_report_error_at_token(c,
                            "internal: nonlocal goto pair slot missing in '%s'",
                            cur_fn3->name);
                        return -1;
                    }
                } else {
                    if (w == 0) {
                        ir_emit_lea(c, val, BE(c)->fp_reg, 0);
                    } else {
                        if (c->lowering.sp_snap_off > 0) {
                            /* additive displacement; slot at -sp_snap_off */
                            ir_emit_load(c, val, BE(c)->fp_reg,
                                         -(int)c->lowering.sp_snap_off);
                        } else {
                            ir_emit_lea(c, val, BE(c)->fp_reg,
                                        -(int)c->loc.stack_frame);
                        }
                    }
                }
                ir_emit_store_64(c, (uint32_t)val, (uint32_t)dst2);
            }
        }
    }
    const ZeroCCFunction *sf = &c->syms.functions[fn->tramp_stub_fn_idx];
    int t = c->ir.next_temp_id++;
    ir_emit_mov_global(c, (uint32_t)t, zero_cc_fn_emit_symbol(sf));
    return t;
}


/* The scalar FP model holds every value as a double. An arithmetic result
 * whose C type is float must be rounded to single precision before it is
 * used again, otherwise chains such as a*b+c are evaluated in double and
 * differ from C (and from gcc) at every -O level. Round-trip the value
 * through single precision. Returns the rounded temp. */
static inline int lower_round_float_result(ZeroCCCompiler *c, int temp, const TypeInfo *ti) {
    if (!ti || ti->kind != TYPE_KIND_FLOAT) return temp;
    int ss = zc_alloc_temp(c);
    ir_emit_cvtsd2ss(c, (uint32_t)ss, (uint32_t)temp);
    int sd = zc_alloc_temp(c);
    ir_emit_cvtss2sd(c, (uint32_t)sd, (uint32_t)ss);
    return sd;
}

static inline void lower_extend_narrow(ZeroCCCompiler *c, int temp, const TypeInfo *ti) {
    (void)c;
    if (!ti) return;
    if (ti->kind == TYPE_KIND_BOOL) { lower_bool_normalize(c, temp); return; }
    if (ti->kind != TYPE_KIND_BOOL && ti->kind != TYPE_KIND_CHAR &&
        ti->kind != TYPE_KIND_SHORT && ti->kind != TYPE_KIND_INT &&
        ti->kind != TYPE_KIND_ENUM) return; /* enums are signed ints */
    size_t sz = type_size(ti);
    if (sz != 1 && sz != 2 && sz != 4) return;
    if (type_is_unsigned(ti)) ir_emit_zext(c, temp, (int)sz);
    else ir_emit_sext(c, temp, (int)sz);
}

static inline void lower_assign_conv_zt(ZeroCCCompiler *c, int temp, const ZeroCCType *zt) {
    (void)c;
    if (!zt) return;
    if (zt->tag == TYPE_BOOL) { lower_bool_normalize(c, temp); return; }
    if (zt->tag == TYPE_STRUCT || zt->tag == TYPE_UNION) return;
    if (zt->tag == TYPE_USER_0 && zero_cc_type_is_vector(zt)) return;
    if (zt->size != 1 && zt->size != 2 && zt->size != 4) return;
    if (zt->tag == TYPE_UINT8 || zt->tag == TYPE_UINT16 || zt->tag == TYPE_UINT32)
        ir_emit_zext(c, temp, (int)zt->size);
    else
        ir_emit_sext(c, temp, (int)zt->size);
}

static inline int lvalue_inc_step(const ZeroCCType *t) {
    if (!t) return 1;
    if (t->tag == TYPE_PTR) {
        if (t->base && t->base->size > 0) return (int)t->base->size;
        return 8;
    }
    return 1;
}

static inline bool zc_is_array_base(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *innermost, ZeroCCASTNode *base_node) {
    if (!innermost || !(innermost->flags & NODE_MEMBER_IS_ARROW)) return false;
    ZeroCCASTNode *bl = zero_cc_ast_get(arena, innermost->left);
    if (bl) {
        TypeInfo *ti = ast_node_get_typeinfo(c, bl);
        if (ti && ti->kind == TYPE_KIND_ARRAY) return true;
    }
    if (base_node && base_node->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, base_node->s.str);
        if (sym && !sym->is_extern && sym->type.tag == TYPE_ARRAY) return true;
        ZeroCCGlobalVar *gv = find_global_var(c, base_node->s.str);
        if (gv && gv->type.tag == TYPE_ARRAY) return true;
    }
    return false;
}

int lower_member_chain_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *head);
int zero_cc_expr_int_info(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int *is_unsigned);
bool zero_cc_binop_is_unsigned(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef left_ref, ASTRef right_ref);

static inline void lower_emit_shr_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                         ASTRef lhs_ref, int dst, int lhs, int rhs) {
    ZeroCCASTNode *ln = (lhs_ref != AST_NULL) ? zero_cc_ast_get(arena, lhs_ref) : NULL;
    const TypeInfo *lti = ln ? ast_node_get_typeinfo(c, ln) : NULL;
    int lu = 0;
    int lw = zero_cc_expr_int_info(c, arena, lhs_ref, &lu);
    if (lti) {
        lower_extend_narrow(c, lhs, lti);
    } else if (lw == 1 || lw == 2 || lw == 4) {
        if (!lu) ir_emit_sext(c, lhs, lw);
        else ir_emit_zext(c, lhs, lw);
    }
    if (!lu) ir_emit_sar(c, dst, lhs, rhs);
    else ir_emit_shr(c, dst, lhs, rhs);
}

int zero_cc_lower_lvalue_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
/* SROA-aware variant: a member of a non-escaping local struct
 * resolves to the member's SROA slot address. */
int zero_cc_lower_lvalue_addr_sroa(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
int zero_cc_sroa_member_offset(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
void zero_cc_emit_struct_copy_to_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      int dst_addr, size_t struct_sz,
                                      ASTRef rhs_ref, int rhs_temp);
void zero_cc_emit_vla_struct_copy(ZeroCCCompiler *c, int dst_addr, int src_addr, int size_temp);
/* Sprint 579: plain atomic load/store of wide _Complex objects. */
bool zc_atomic_cx_wide(ZeroCCCompiler *c, size_t elsz);
int zc_atomic_cx_snapshot(ZeroCCCompiler *c, int addr, size_t elsz);
int zc_atomic_cx_store(ZeroCCCompiler *c, int addr, int src_addr,
                       size_t elsz, bool want_old);
void zc_atomic_cx_copy_pub(ZeroCCCompiler *c, int src, int dst, size_t elsz);
int zc_atomic_cx_cas_lock(ZeroCCCompiler *c, int addr, int exp_addr,
                          int des_addr, size_t elsz, int *bool_temp);

bool lower_expr_builtin(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                        ZeroCCASTNode *node, const char *name,
                        int *out_temp);
int lower_expr_call(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_va_start(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_va_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_assign(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_binop(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_unop(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int lower_expr_cast(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);

/* Cross-module binop helpers (Sprint 114: shared with lowering/unop.c /
 * lowering/cast.c after the lowering/binop.c split). */
int zc_cx_fabs(ZeroCCCompiler *c, int ftemp);
int zc_cx_fselect(ZeroCCCompiler *c, int cond, int va, int vb);
int zero_cc_operand_int_width(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                              ASTRef operand, int *sign);
int zc_binop_bitfield_reduce(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                             ASTRef left_ref, ASTRef right_ref, int result_temp);
int zc_cmp64_bool(ZeroCCCompiler *c, int x, int y, int cc);
/* 128-bit div/mod on GPR128 temps via the zero_rt software
 * routines (zc_{u,s}div128 / zc_{u,s}mod128). */
int zc_emit_128_divmod(ZeroCCCompiler *c, int l, int r, uint32_t op, bool unsigned_);
int zc_lower_binop128(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                      ZeroCCASTNode *node, ZeroCCASTNode *cl_node,
                      ZeroCCASTNode *cr_node, const TypeInfo *cl_ti,
                      const TypeInfo *cr_ti);
bool zc_node_is_int128(ZeroCCCompiler *c, const ZeroCCASTNode *node);
/* Sprint 170 (rv32 i64): 64-bit integer node / binop lowering (see
 * lowering/binop.c). */
bool zc_node_is_int64(ZeroCCCompiler *c, const ZeroCCASTNode *node);
int zc_lower_binop64(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int zc_operand_to64(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef oref);

/* zero_san v1 signed-overflow traps (Sprint 116 / Sprint 161 extension):
 * emit OP_OVF_TRAP immediately after a signed +,-,* — for a binary op OR a
 * compound assignment (node->left = lvalue, node->right = RHS), or for the
 * ++/-- form (node = NODE_UNOP, node->left = lvalue; the op is `lvalue ± 1`).
 * All ISAs (Sprint 163): x86-64 lowers the check from the CPU OF flag /
 * sign-extension round-trip (no operands needed); aarch64/riscv lower a
 * compare-based check that reads the two operands (carried in the trap's
 * temp_src1/temp_src2) and the operation (OP_OVF_TRAP.imm = ZC_OVF_OP_*).
 * riscv32 emits the check only for width 4 (width 8 = follow-up). No-op
 * otherwise. The width rule (UAC, 4/8 only, no pointers/unsigned) is shared;
 * see zc_ovf_uac_width in lowering/binop.c. */
void zc_maybe_emit_ovf_trap(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                            ZeroCCASTNode *node, uint32_t result_temp,
                            int a_temp, int b_temp, int op);
void zc_maybe_emit_ovf_trap_incdec(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                   ZeroCCASTNode *node, uint32_t result_temp,
                                   int a_temp, int b_temp);
/* zero_san follow-on (Sprint 166): div-by-zero / rem-by-zero / shift-count
 * checks. Emits OP_OVF_TRAP with op = ZC_OVF_OP_DIV_ZERO / REM_ZERO /
 * SHIFT_COUNT, placed BEFORE the guarded DIV/MOD/SHL/SHR/SAR; temp_dest
 * carries the divisor/count temp (src1 is TEMP_NONE) and the emitter tests
 * it. No-op when width is not 4/8 or sanitize_overflow is off. */
void zc_maybe_emit_div_zero_trap(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCASTNode *node, uint32_t divisor_temp);
void zc_maybe_emit_rem_zero_trap(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCASTNode *node, uint32_t divisor_temp);
void zc_maybe_emit_shift_count_trap(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                    ZeroCCASTNode *node, uint32_t count_temp);

/* Wide __int128 bitfield RMW (Sprint 114: moved to lowering/bitfield.c). */
int assign_emit_128_divmod(ZeroCCCompiler *c, int a, int b,
                           bool is_div, bool is_unsigned);
int assign_emit_128_var_shift(ZeroCCCompiler *c, int a, int cnt,
                              bool is_shl, bool is_unsigned);
int zc_bf_load_bytes(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                     int bit_width, bool wide);
void zc_bf_store_bytes(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                       int bit_width, int masked_val, bool wide);
int assign_member_bitfield(ZeroCCCompiler *c,
                           ZeroCCASTNode *assign_node, ZeroCCASTNode *left_node,
                           int addr_temp, int right_temp, bool right_is_128,
                           bool right_is_64, bool right_unsigned);

/* Builtin emit helpers (Sprint 114: moved to lowering/builtins/helpers.c). */
int zc_bitop_width(ZeroCCCompiler *c, const char *name);
bool zc_is_bitop_builtin_name(const char *name);
int zc_eval_bitop_const(const char *name, uint64_t uval, int nbits);
int zc_emit_ctz_nbits(ZeroCCCompiler *c, int t_in, int nbits);
int zc_emit_clz_nbits(ZeroCCCompiler *c, int t_in, int nbits);
int zc_emit_clrsb_nbits(ZeroCCCompiler *c, int t_in, int nbits);
int zc_emit_popcount32(ZeroCCCompiler *c, int t_in);
int zc_emit_popcount_nbits(ZeroCCCompiler *c, int t_in, int nbits);
int zc_ovf_cmp_set(ZeroCCCompiler *c, int a, int b, int cc);
int zc_ovf_cmp_set_imm(ZeroCCCompiler *c, int a, int64_t imm, int cc);
int zc_ovf_or(ZeroCCCompiler *c, int a, int b);
int zc_ovf_and(ZeroCCCompiler *c, int a, int b);
int zc_ovf_not1(ZeroCCCompiler *c, int a);
int zc_atomic_access_width(ZeroCCCompiler *c, const ZeroCCASTNode *arg0_node);
void zc_atomic_extend_value(ZeroCCCompiler *c, int temp,
                            const ZeroCCASTNode *node, const TypeInfo *ti);
/* C11/GCC atomic-builtin dispatch kinds (Sprint 114: moved here from
 * lowering/builtins/helpers.c so the shared table type is complete). */
typedef enum ZCAtomicKind {
    ZC_AT_FETCH_ADD, ZC_AT_ADD_FETCH,
    ZC_AT_FETCH_SUB, ZC_AT_SUB_FETCH,
    ZC_AT_FETCH_OR,  ZC_AT_OR_FETCH,
    ZC_AT_FETCH_AND, ZC_AT_AND_FETCH,
    ZC_AT_FETCH_XOR, ZC_AT_XOR_FETCH,
    ZC_AT_CAS_OLD,   ZC_AT_CAS_BOOL,   ZC_AT_CAS_BOOL_SYNC,
    ZC_AT_EXCHANGE,  ZC_AT_STORE,
    ZC_AT_LOAD,      ZC_AT_STORE_0,
    ZC_AT_FENCE,     ZC_AT_TEST_AND_SET,
    ZC_AT_CLEAR,     ZC_AT_IS_LOCK_FREE
} ZCAtomicKind;

struct ZCAtomicBuiltinEntry {
    const char   *name;
    ZCAtomicKind  kind;
};
extern const struct ZCAtomicBuiltinEntry zc_atomic_builtin_table[37];  /* defined in lowering/builtins/helpers.c; count must match */
typedef struct {
    int64_t cont_start;    /* enclosing-object start (outer-object frame)  */
    int64_t cont_size;     /* enclosing-object size                        */
    int64_t off;           /* pointer offset in the same frame             */
    int64_t ptr_esz;       /* pointee size for further ptr-arith/index     */
    const ZeroCCType *elem;      /* current array element type (NULL)      */
    const ZeroCCType *cont_struct; /* enclosing struct/union type for a
                                    * further member lookup (NULL)         */
} ZcObjInfo;

bool zc_node_is_const_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
bool zc_objsize_walk(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                     ZeroCCASTNode *n, ZcObjInfo *o);
int64_t zc_objsize_value(const ZcObjInfo *o);
bool zc_objsize_fold(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *call, int64_t *out);
int zc_cx_builtin_kind(const char *name);
void zc_cx_elem_info(ZeroCCCompiler *c, const ZeroCCASTNode *operand, const ZeroCCASTNode *call,
                     const char *name, size_t *out_esz, size_t *out_result_esz,
                     bool *out_fp, bool *out_u, bool *out_known);
bool zc_fp_special_suffix(const char *sfx);

void emit_mc_call(ZeroCCCompiler *c, size_t i, const Instr *instr,
                  int32_t spill_base_offset);

void lower_stmt_if(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_while(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_do_while(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_for(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_switch(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_break(ZeroCCCompiler *c, ZeroCCASTArena *arena);
void lower_stmt_continue(ZeroCCCompiler *c, ZeroCCASTArena *arena);
void lower_stmt_label(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
void lower_stmt_goto(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);

uint16_t get_or_create_user_ir_label(ZeroCCCompiler *c, const char *name);
void zc_mc_record_or_patch_label(ZeroCCCompiler *c, size_t patch_pos, uint16_t label_idx);

/* GNU `__attribute__((scalar_storage_order("big-endian")))`: the
 * bit-field allocation unit's BYTES are stored in big-endian order.
 * Byte-swap the low `unit` bytes (unit = 2, 4 or 8) of the 64-bit value
 * in `val_temp`; the high bytes pass through unchanged.  The result is
 * a new temp. */
static inline int zc_emit_unit_bswap(ZeroCCCompiler *c, int val_temp, int unit) {
    if (unit < 2) unit = 2;
    if (unit > 8) unit = 8;
    int eight = c->ir.next_temp_id++;
    ir_emit_mov_imm(c, eight, 8);
    /* Extract the unit's bytes into temps b[i] = (W >> 8*i) & 0xFF. */
    int b[8];
    int sh = val_temp;
    for (int i = 0; i < unit; i++) {
        if (i > 0) {
            int s = c->ir.next_temp_id++;
            ir_emit_shr(c, s, sh, eight);
            sh = s;
        }
        int m = c->ir.next_temp_id++;
        ir_emit_mov_imm(c, m, 0xFF);
        int t = c->ir.next_temp_id++;
        ir_emit_and(c, t, sh, m);
        b[i] = t;
    }
    /* Reassemble: byte i of the value word goes to position unit-1-i,
     * i.e. V = b[0] << 8*(unit-1) | b[1] << 8*(unit-2) | ... | b[unit-1]. */
    int acc = b[0];
    for (int i = 1; i < unit; i++) {
        int s = c->ir.next_temp_id++;
        ir_emit_shl(c, s, acc, eight);
        int o = c->ir.next_temp_id++;
        ir_emit_or(c, o, s, b[i]);
        acc = o;
    }
    if (unit == 8) {
        return acc;
    }
    /* Keep the bytes above the unit untouched. */
    uint64_t keep_mask = 0;
    for (int i = unit; i < 8; i++) keep_mask |= 0xFFULL << (8 * i);
    int km = c->ir.next_temp_id++;
    ir_emit_mov_imm(c, km, (int64_t)keep_mask);
    int kept = c->ir.next_temp_id++;
    ir_emit_and(c, kept, val_temp, km);
    int r = c->ir.next_temp_id++;
    ir_emit_or(c, r, kept, acc);
    return r;
}

/* 16-byte SSO unit (Sprint 113): byte-swap the whole 128-bit value of a
 * GPR128 (lo,hi) temp - bswap64(hi) becomes the low half, bswap64(lo)
 * the high half. Result is a new GPR128 temp. */
static inline int zc_emit_unit_bswap128(ZeroCCCompiler *c, int gpr128_temp) {
    int lo = c->ir.next_temp_id++;
    ir_emit_lo128(c, lo, gpr128_temp);
    int hi = c->ir.next_temp_id++;
    ir_emit_hi128(c, hi, gpr128_temp);
    int lo_r = zc_emit_unit_bswap(c, hi, 8);
    int hi_r = zc_emit_unit_bswap(c, lo, 8);
    int r = c->ir.next_temp_id++;
    ir_emit_mk128(c, r, lo_r, hi_r);
    return r;
}

int zc_lower_short_circuit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);
int zc_lower_complex_truth(ZeroCCCompiler *c, const TypeInfo *cond_ti, int cond_temp);
/* Convert an address-form complex value to a scalar destination
 * (C99 6.3.1.7): _Bool takes either-part-nonzero, every other scalar
 * takes the real part converted to the destination form. Sets
 * expr.is_float for a floating destination. */
int zc_complex_to_scalar(ZeroCCCompiler *c, int addr, const TypeInfo *src_ti,
                         bool dst_is_fp, bool dst_is_bool,
                         size_t dst_size, bool dst_unsigned);
#include "zero_cc/ir/lowering/x87_ld_convert.h"
#endif /* ZERO_CC_PARSER_AST_LOWERING_INTERNAL_H */
