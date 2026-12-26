/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

int zc_lower_expr_ident(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        const char *name = node->s.str;

        /* Special case: __func__ / __PRETTY_FUNCTION__ / __FUNCTION__
         * return a pointer to the function name string. */
        if (strcmp(name, "__func__") == 0 ||
            strcmp(name, "__PRETTY_FUNCTION__") == 0 ||
            strcmp(name, "__FUNCTION__") == 0) {
            const char *fn_name = "";
            ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
            if (cur_fn) {
                fn_name = cur_fn->name;
            }
            size_t len = strlen(fn_name);
            size_t rodata_offset = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section, fn_name, len);
            zero_cc_buf_put_bytes(&c->out.rodata_section, "\0", 1);
            int temp = zc_alloc_temp(c);
            ir_emit_lea_rip(c, temp, rodata_offset);
            c->expr.is_float = 0;
            return temp;
        }

        /* Inlined function parameter substitution */
        if (c->lowering.inlining.active_depth > 0) {
            for (int p = 0; p < c->lowering.inlining.param_count; p++) {
                if (c->lowering.inlining.param_names[p] &&
                    strcmp(name, c->lowering.inlining.param_names[p]) == 0) {
                    int p_temp = c->lowering.inlining.param_temps[p];
                    c->expr.is_float = c->lowering.inlining.param_is_float[p] ? 1 : 0;
                    /* Sprint 110: a 128-bit param's temp is a GPR128
                     * pair - without this, consumers (binop lowering,
                     * shifts, casts) classify it as a plain 64-bit
                     * value and silently drop the high half (O2
                     * inlining of `hi128(v)` became `hi128(zext64(v))`). */
                    c->expr.is_128 = c->lowering.inlining.param_is_128[p] ? 1 : 0;
                    c->expr.is_64 = (zc_target_is_32bit(c) && c->lowering.inlining.param_is_64[p]) ? 1 : 0;
                    return p_temp;
                }
            }
        }

        ZeroCCSym *sym = zero_cc_find_local(c, name);
        if (sym && !sym->is_extern) {
            if ((c->lto_mode || c->opts.opt_level >= OPT_LEVEL_O2) && c->lowering.inlining.active_depth == 0 &&
                sym->is_param && sym->param_reg_idx >= 0 && sym->param_reg_idx < 16) {
                ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
                if (cur_fn && cur_fn->lto_param_is_const[sym->param_reg_idx] &&
                    zc_lto_is_scalar_int_type(c, &sym->type)) {
                    int temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, temp, cur_fn->lto_param_const_val[sym->param_reg_idx]);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 0;
                    c->expr.is_64 = 0;
                    return temp;
                }
            }
            if (sym->is_promoted) {
                c->expr.is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE) ? 1 : 0;
                return sym->promoted_vreg;
            }
            if (zero_cc_type_is_complex(&sym->type)) {
                /* C99 _Complex: address-form value (16-byte object,
                 * real half first) - like a vector, consumers load
                 * the parts from this address. Sprint 579: an
                 * _Atomic _Complex read snapshots the whole object
                 * atomically first, or the part loads can tear
                 * against a compound writer. */
                int temp = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                if (sym->type.is_atomic && sym->type.base &&
                    zc_atomic_cx_wide(c, sym->type.base->size))
                    temp = zc_atomic_cx_snapshot(c, temp, sym->type.base->size);
                c->expr.is_float = 0;
                return temp;
            }
            if (zc_zt_is_quad(c, &sym->type)) {
                /* __float128 (quad model): address-form value (the
                 * 16-byte object in its frame slot) - consumers read
                 * the halves from this address. */
                int temp = zc_sym_addr(c, sym, 0);
                c->expr.is_float = 0;
                return temp;
            }
            if (sym->type.is_decimal && sym->type.size == 16 && zc_dec_active(c)) {
                /* _Decimal128: address-form value, like __float128. */
                int temp = zc_sym_addr(c, sym, 0);
                c->expr.is_float = 0;
                return temp;
            }
            if (sym->type.is_decimal && sym->type.size == 4 && zc_dec_active(c)) {
                /* _Decimal32 local: the value is the raw BID
                 * pattern in an integer temp - a plain 4-byte load
                 * (the vloadss below would widen the pattern as if
                 * it were a binary float). */
                int addr = zc_sym_addr(c, sym, 0);
                int temp = zc_alloc_temp(c);
                ir_emit_load_32(c, (uint32_t)temp, (uint32_t)addr);
                c->expr.is_float = 0;
                return temp;
            }
            if (sym->type.tag == TYPE_FLOAT) {
                int addr = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                int temp = zc_alloc_temp(c);
                ir_emit_vloadss(c, (uint32_t)temp, (uint32_t)addr);
                c->expr.is_float = 1;
                return temp;
            } else if (sym->type.tag == TYPE_DOUBLE) {
                /* Float load via IR for proper register allocation.
                 * Sprint 72: address-based (data section for address-
                 * taken statics, frame slot otherwise). */
                int a = zc_sym_addr(c, sym, 0);
                int temp = zc_alloc_temp(c);
                ir_emit_vloadsd(c, (uint32_t)temp, (uint32_t)a);
                c->expr.is_float = 1;
                return temp;
            } else if (sym->type.tag == TYPE_ARRAY && !sym->is_vla) {
                /* Fixed-size array decays to pointer (Sprint 72: data
                 * section for address-taken statics). */
                int temp = zc_sym_addr(c, sym, 0);
                c->expr.is_float = 0;
                return temp;
            } else if (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) {
                /* GNU vector: decays to its address, like an array.
                 * Sprint 72: data section for address-taken statics. */
                int temp = zc_sym_addr(c, sym, 0);
                c->expr.is_float = 0;
                return temp;
            } else if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                /* By-value struct rvalue.  <=16B follows the ABI
                 * secondary-register convention used by struct returns
                 * and by-value argument marshaling: <=8B value in a
                 * temp; 9-16B value in a temp + second chunk in VREG_2
                 * (the 9-16B dereference-assignment store reads the
                 * second half from VREG_2).  >16B: first 8 bytes as a
                 * value - the by-value argument marshaling path takes
                 * the first chunk from this value and the remaining
                 * chunks directly from the local's stack slot, so the
                 * value must NOT be an address here (va-arg-4.c). */
                if (sym->type.size <= 8) {
                    int temp = zc_alloc_temp(c);
                    zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                    c->expr.is_float = 0;
                    return temp;
                } else if (sym->type.size <= 16) {
                    int temp = zc_alloc_temp(c);
                    zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                    zc_sym_load(c, sym, 8, VREG_2);  /* Sprint 72 */
                    c->expr.is_float = 0;
                    return temp;
                } else {
                    int temp = zc_alloc_temp(c);
                    zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                    c->expr.is_float = 0;
                    return temp;
                }
            } else if (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
                /* GNU __int128 (Sprint 109): load the full 16 bytes into a
                 * GPR128 (lo,hi) temp. */
                int addr = zc_sym_addr(c, sym, 0);
                if (zc_target_is_32bit(c)) {
                    c->expr.is_float = 0;
                    c->expr.is_128 = 1;
                    return addr;
                }
                int temp = zc_alloc_temp(c);
                ir_emit_load128(c, temp, addr);
                c->expr.is_float = 0;
                c->expr.is_128 = 1;
                return temp;
            } else if (zc_target_is_32bit(c) &&
                       (sym->type.tag == TYPE_INT64 || sym->type.tag == TYPE_UINT64)) {
                /* Sprint 170 (rv32 i64) / AArch32: load the full 8 bytes into a
                 * GPR64 (lo,hi) temp. */
                int temp = zc_alloc_temp(c);
                zc_sym_load64(c, sym, 0, temp);
                c->expr.is_float = 0;
                c->expr.is_64 = 1;
                return temp;
            } else {
                int temp = zc_alloc_temp(c);
                if (sym->type.tag == TYPE_BOOL) zc_sym_load_bool(c, sym, temp);
                else zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                /* 32-bit int semantics: extend narrow int locals to full
                 * 64-bit width (sign/zero per type) so overflowed values
                 * compare and store correctly. No-op for ptr/8-byte. */
                if (c->opts.sanitize_bool && sym->type.tag == TYPE_BOOL) {
                    ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)temp,
                        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                        .imm = ZC_OVF_OP_BOOL_ENUM, .label_idx = 0, .width = 4});
                }
                zero_cc_emit_int_extend(c, temp, &sym->type);
                if (sym->is_restrict && sym->type.tag == TYPE_PTR && temp < 256) {
                    /* Each restrict pointer gets its own alias group (locals index + 1) */
                    c->lowering.temp_alias_group[temp] = (uint8_t)((sym - c->loc.syms) + 1);
                }
                c->expr.is_float = 0;
                return temp;
            }
        } else {
            /* TLS statics are registered globals (is_tls) - the address
             * op below selects OP_TLS_LEA (AOT) automatically. */

            ZeroCCGlobalVar *gv = find_global_var(c, name);
            if ((!gv || (!gv->is_static && !gv->has_initializer)) && c->lto_mode && c->lto_ctx) {
                ZeroCCGlobalVar *lgv = zero_cc_lto_find_global(c->lto_ctx, name);
                if (lgv) gv = lgv;
            }
            if (gv) {
                if (c->lto_mode && gv->lto_is_const_val) {
                    int temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, temp, gv->lto_const_val);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 0;
                    c->expr.is_64 = 0;
                    return temp;
                }

                int addr_temp = zc_alloc_temp(c);
                ir_emit_global_addr(c, addr_temp, gv);
                if (zc_zt_is_quad(c, &gv->type)) {
                    /* __float128 global (quad model): address-form
                     * value - consumers read the halves from the
                     * object's address. */
                    c->expr.is_float = 0;
                    return addr_temp;
                }
                if (gv->type.is_decimal && gv->type.size == 16 && zc_dec_active(c)) {
                    /* _Decimal128 global: address-form value. */
                    c->expr.is_float = 0;
                    return addr_temp;
                }
                /* Arrays, structs and vectors decay/return address, scalars load value */
                if (gv->type.tag == TYPE_ARRAY || gv->type.tag == TYPE_STRUCT || gv->type.tag == TYPE_UNION ||
                    (gv->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&gv->type)) ||
                    zero_cc_type_is_complex(&gv->type)) {
                    /* _Complex global: address-form value (16-byte
                     * object, real half first) - consumers load the
                     * two parts from this address. Sprint 579:
                     * _Atomic _Complex snapshots atomically. */
                    if (zero_cc_type_is_complex(&gv->type) && gv->type.is_atomic &&
                        gv->type.base && zc_atomic_cx_wide(c, gv->type.base->size))
                        addr_temp = zc_atomic_cx_snapshot(c, addr_temp, gv->type.base->size);
                    c->expr.is_float = 0;
                    return addr_temp;
                }
                int val_temp = zc_alloc_temp(c);
                if (gv->type.is_decimal && gv->type.size == 4 && zc_dec_active(c)) {
                    /* _Decimal32 global: raw BID pattern load. */
                    ir_emit_load_32(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 0;
                    return val_temp;
                }
                if (gv->type.tag == TYPE_FLOAT) {
                    ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                }
                if (gv->type.tag == TYPE_DOUBLE) {
                    ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                }
                if (gv->type.tag == TYPE_INT128 || gv->type.tag == TYPE_UINT128) {
                    /* GNU __int128 (Sprint 109): load the full 16 bytes
                     * into a GPR128 (lo,hi) temp. */
                    if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp);
                    else ir_emit_load128(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 1;
                    return val_temp;
                }
                if (zc_target_is_32bit(c) &&
                    (gv->type.tag == TYPE_INT64 || gv->type.tag == TYPE_UINT64)) {
                    /* Sprint 170 (rv32 i64) / AArch32: load the full 8 bytes into a
                     * GPR64 (lo,hi) temp. */
                    ir_emit_load64(c, val_temp, addr_temp, 0);
                    c->expr.is_float = 0;
                    c->expr.is_64 = 1;
                    return val_temp;
                }
                size_t gv_sz = gv->size > 0 ? gv->size : 4;
                if (gv_sz == 1) ir_emit_load_byte(c, val_temp, addr_temp);
                else if (gv_sz == 2) ir_emit_load_16(c, val_temp, addr_temp);
                else if (gv_sz == 4) ir_emit_load_32(c, val_temp, addr_temp);
                else ir_emit_deref(c, val_temp, addr_temp);
                /* Width-aware loads zero-extend; complete sign extension
                 * for signed narrow ints (e.g. `int g=-1`). */
                if (c->opts.sanitize_bool && gv->type.tag == TYPE_BOOL) {
                    ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)val_temp,
                        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                        .imm = ZC_OVF_OP_BOOL_ENUM, .label_idx = 0, .width = 4});
                }
                zero_cc_emit_int_extend(c, val_temp, &gv->type);
                c->expr.is_float = 0;
                return val_temp;
            }
            ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, name);
            if (ec) {
                int temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, temp, ec->value);
                c->expr.is_float = 0;
                return temp;
            }
            /* a nested function of this activation or an enclosing one, else
             * the file-scope name */
            ZeroCCFunction *fn = zero_cc_resolve_callee(c, name);
            if (!fn || !fn->is_nested) fn = zero_cc_find_function(c, name);
            if (fn) {
                fn->is_addr_taken = true;
                int temp = zc_lower_fn_value(c, fn);
                if (temp < 0) return -1;
                if (fn->is_external) {
                    /* Extern object: load its value through the patched
                     * address. FP types must stay in the FP pipeline -
                     * an integer deref would load the IEEE-754 bits
                     * (cross-TU `double g;` regression). */
                    if (fn->return_type.tag == TYPE_FLOAT) {
                        int ftemp = zc_alloc_temp(c);
                        ir_emit_vloadss(c, (uint32_t)ftemp, (uint32_t)temp);
                        c->expr.is_float = 1;
                        return ftemp;
                    }
                    if (fn->return_type.tag == TYPE_DOUBLE) {
                        int ftemp = zc_alloc_temp(c);
                        ir_emit_vloadsd(c, (uint32_t)ftemp, (uint32_t)temp);
                        c->expr.is_float = 1;
                        return ftemp;
                    }
                    if (fn->return_type.tag == TYPE_ARRAY ||
                        fn->return_type.tag == TYPE_STRUCT ||
                        fn->return_type.tag == TYPE_UNION ||
                        zero_cc_type_is_vector(&fn->return_type)) {
                        /* Extern vector, array or struct (`extern S s;`, `extern unsigned long aa[];`):
                         * the identifier decays to the object's address - no
                         * value load (multi-chunk copies and member accesses
                         * index from this address). */
                        c->expr.is_float = 0;
                        return temp;
                    }
                    int val_temp = zc_alloc_temp(c);
                    size_t ext_sz = fn->return_type.size > 0 ? fn->return_type.size : 8;
                    if (ext_sz == 1) ir_emit_load_byte(c, val_temp, temp);
                    else if (ext_sz == 2) ir_emit_load_16(c, val_temp, temp);
                    else if (ext_sz == 4) ir_emit_load_32(c, val_temp, temp);
                    else ir_emit_deref(c, val_temp, temp);
                    c->expr.is_float = 0;
                    return val_temp;
                }
                c->expr.is_float = 0;
                return temp;
            }
            return TEMP_NONE;
        }
}
