/* AST Lowering - wide (__int128) bitfield read-modify-write (Sprint 113/114:
 * extracted from lowering/assign/assign.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"

/* Sprint 113: 128-bit / and % for compound assignment into a wide
 * (16-byte unit) bit-field - the zero_rt software routines (same pattern
 * as zc_lower_binop128's divmod path). a and b are GPR128 temps; the
 * result is a new GPR128 temp. */
int assign_emit_128_divmod(ZeroCCCompiler *c, int a, int b,
                            bool is_div, bool is_unsigned) {
    int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, a);
    int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, a);
    int blo = zc_alloc_temp(c); ir_emit_lo128(c, blo, b);
    int bhi = zc_alloc_temp(c); ir_emit_hi128(c, bhi, b);
    const char *fn = is_div ? (is_unsigned ? "zc_udiv128" : "zc_sdiv128")
                            : (is_unsigned ? "zc_umod128" : "zc_smod128");
    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
        !zero_cc_find_function(c, fn)) {
        ZeroCCFunction *zfn = &c->syms.functions[c->syms.function_count++];
        memset(zfn, 0, sizeof(*zfn));
        snprintf(zfn->name, sizeof(zfn->name), "%s", fn);
        zfn->text_offset = 0;
        zfn->returns_struct = false;
        zfn->ret_struct_sz = 0;
        zfn->is_prototype = true;
        zfn->has_prototype = false;
        zfn->is_external = true;
        zfn->is_variadic = false;
    }
    ir_emit_call(c, fn);

    int at[4] = {alo, ahi, blo, bhi};
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 4;
        li->temp_src1 = (uint32_t)at[0];
        li->temp_src2 = (uint32_t)at[1];
        li->imm = IR_CALL_ARG01_REG;
        li->cond = 0;
        li->width = 0;
        ir_emit_call_arg(c, (uint32_t)at[2], 0, 255);
        ir_emit_call_arg(c, (uint32_t)at[3], 0, 255);
    }
    int rlo = zc_alloc_temp(c); ir_emit_mov_reg(c, rlo, VREG_0);
    int rhi = zc_alloc_temp(c); ir_emit_mov_reg(c, rhi, VREG_2);
    int res = zc_alloc_temp(c); ir_emit_mk128(c, res, rlo, rhi);
    return res;
}

/* Sprint 113: variable-count 128-bit shift for compound assignment into a
 * wide bit-field (`s.t <<= n` / `s.t >>= n`): the zero_rt zc_shl128_v /
 * zc_shr128_v / zc_sar128_v (>>= on a SIGNED field is arithmetic). a is a
 * GPR128 temp, cnt a 64-bit count temp; the result is a new GPR128 temp. */
int assign_emit_128_var_shift(ZeroCCCompiler *c, int a, int cnt,
                             bool is_shl, bool is_unsigned) {
    int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, a);
    int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, a);
    const char *fn = is_shl ? "zc_shl128_v" : (is_unsigned ? "zc_shr128_v" : "zc_sar128_v");
    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
        !zero_cc_find_function(c, fn)) {
        ZeroCCFunction *zfn = &c->syms.functions[c->syms.function_count++];
        memset(zfn, 0, sizeof(*zfn));
        snprintf(zfn->name, sizeof(zfn->name), "%s", fn);
        zfn->text_offset = 0;
        zfn->returns_struct = false;
        zfn->ret_struct_sz = 0;
        zfn->is_prototype = true;
        zfn->has_prototype = false;
        zfn->is_external = true;
        zfn->is_variadic = false;
    }
    ir_emit_call(c, fn);

    int at[3] = {alo, ahi, cnt};
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 3;
        li->temp_src1 = (uint32_t)at[0];
        li->temp_src2 = (uint32_t)at[1];
        li->imm = IR_CALL_ARG01_REG;
        li->cond = 0;
        li->width = 0;
        ir_emit_call_arg(c, (uint32_t)at[2], 0, 255);
    }
    int rlo = zc_alloc_temp(c); ir_emit_mov_reg(c, rlo, VREG_0);
    int rhi = zc_alloc_temp(c); ir_emit_mov_reg(c, rhi, VREG_2);
    int res = zc_alloc_temp(c); ir_emit_mk128(c, res, rlo, rhi);
    return res;
}

/* Sprint 450: a 64-bit container on a 32-bit target lives in a GPR64
 * (lo,hi) pair temp and every RMW step must use the *64 op family;
 * the plain ops touch only the low word there.  On 64-bit targets the
 * plain ops are already 64-bit and OP_LOAD64/OP_STORE64 have no
 * emitter, so the container loads/stores with deref/store_64.  The
 * `wide` flag selects the domain. */
static void bf_mov_imm(ZeroCCCompiler *c, int d, int64_t imm, bool wide) {
    if (wide) ir_emit_mov64_imm(c, d, imm); else ir_emit_mov_imm(c, d, imm);
}
static void bf_and(ZeroCCCompiler *c, int d, int a, int b, bool wide) {
    if (wide) ir_emit_and64(c, d, a, b); else ir_emit_and(c, d, a, b);
}
static void bf_or(ZeroCCCompiler *c, int d, int a, int b, bool wide) {
    if (wide) ir_emit_or64(c, d, a, b); else ir_emit_or(c, d, a, b);
}
static void bf_xor(ZeroCCCompiler *c, int d, int a, int b, bool wide) {
    if (wide) ir_emit_xor64(c, d, a, b); else ir_emit_xor(c, d, a, b);
}
static void bf_sub(ZeroCCCompiler *c, int d, int a, int b, bool wide) {
    if (wide) ir_emit_sub64(c, d, a, b); else ir_emit_sub(c, d, a, b);
}
static void bf_shl(ZeroCCCompiler *c, int d, int a, int b, bool wide) {
    if (wide) ir_emit_shl64(c, d, a, b); else ir_emit_shl(c, d, a, b);
}
static void bf_shr(ZeroCCCompiler *c, int d, int a, int b, bool wide, bool arith) {
    if (wide) { if (arith) ir_emit_sar64(c, d, a, b); else ir_emit_shr64(c, d, a, b); }
    else if (arith) ir_emit_sar(c, d, a, b);
    else ir_emit_shr(c, d, a, b);
}


static int bf_compound_op(ZeroCCCompiler *c, uint32_t op, int curr_val,
                          int right_temp, bool wide, bool is_signed,
                          bool unsigned_word_divrem) {
    int op_res = zc_alloc_temp(c);
    if (wide) {
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_add64(c, op_res, curr_val, right_temp); break;
            case TK_SUB_ASSIGN: ir_emit_sub64(c, op_res, curr_val, right_temp); break;
            case TK_MUL_ASSIGN: ir_emit_mul64(c, op_res, curr_val, right_temp); break;
            case TK_DIV_ASSIGN:
                if (is_signed) ir_emit_div64(c, op_res, curr_val, right_temp);
                else ir_emit_udiv64(c, op_res, curr_val, right_temp);
                break;
            case TK_MOD_ASSIGN:
                if (is_signed) ir_emit_mod64(c, op_res, curr_val, right_temp);
                else ir_emit_umod64(c, op_res, curr_val, right_temp);
                break;
            case TK_AND_ASSIGN: ir_emit_and64(c, op_res, curr_val, right_temp); break;
            case TK_OR_ASSIGN:  ir_emit_or64(c, op_res, curr_val, right_temp); break;
            case TK_XOR_ASSIGN: ir_emit_xor64(c, op_res, curr_val, right_temp); break;
            case TK_SHL_ASSIGN: ir_emit_shl64(c, op_res, curr_val, right_temp); break;
            case TK_SHR_ASSIGN:
                if (is_signed) ir_emit_sar64(c, op_res, curr_val, right_temp);
                else ir_emit_shr64(c, op_res, curr_val, right_temp);
                break;
            default: ir_emit_mov64(c, op_res, right_temp); break;
        }
    } else {
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_add(c, op_res, curr_val, right_temp); break;
            case TK_SUB_ASSIGN: ir_emit_sub(c, op_res, curr_val, right_temp); break;
            case TK_MUL_ASSIGN: ir_emit_mul(c, op_res, curr_val, right_temp); break;
            case TK_DIV_ASSIGN:
                ir_emit_div(c, op_res, curr_val, right_temp);
                if (unsigned_word_divrem) ir_mark_last_unsigned(c, 1);
                break;
            case TK_MOD_ASSIGN:
                ir_emit_mod(c, op_res, curr_val, right_temp);
                if (unsigned_word_divrem) ir_mark_last_unsigned(c, 1);
                break;
            case TK_AND_ASSIGN: ir_emit_and(c, op_res, curr_val, right_temp); break;
            case TK_OR_ASSIGN:  ir_emit_or(c, op_res, curr_val, right_temp); break;
            case TK_XOR_ASSIGN: ir_emit_xor(c, op_res, curr_val, right_temp); break;
            case TK_SHL_ASSIGN: ir_emit_shl(c, op_res, curr_val, right_temp); break;
            case TK_SHR_ASSIGN:
                if (is_signed) ir_emit_sar(c, op_res, curr_val, right_temp);
                else ir_emit_shr(c, op_res, curr_val, right_temp);
                break;
            default: ir_emit_mov_reg(c, op_res, right_temp); break;
        }
    }
    return op_res;
}

/* For wide integer fields, division/remainder use the common promoted
 * precision and signedness, not the signedness of the stored field. A
 * wider signed operand represents the entire narrower unsigned range;
 * at equal precision, unsigned wins. An unsigned common bit-field
 * precision below 64 requires masking the signed operand before division. */
static int bf_compound_field_op(ZeroCCCompiler *c, uint32_t op, int lhs, int rhs,
                                bool pair, unsigned field_bits, bool field_signed,
                                unsigned rhs_bits, bool rhs_unsigned) {
    bool use_common_type = (op == TK_DIV_ASSIGN || op == TK_MOD_ASSIGN) &&
                           field_bits > 32 && rhs_bits >= 32 && rhs_bits <= 64;
    bool signed_op = field_signed;
    if (use_common_type) {
        unsigned bits = field_bits > rhs_bits ? field_bits : rhs_bits;
        signed_op = field_bits > rhs_bits ? field_signed :
                    field_bits < rhs_bits ? !rhs_unsigned : field_signed && !rhs_unsigned;
        if (!signed_op && bits < 64) {
            int mask = zc_alloc_temp(c);
            bf_mov_imm(c, mask, (int64_t)((1ULL << bits) - 1), pair);
            if (field_signed) {
                int t = zc_alloc_temp(c);
                bf_and(c, t, lhs, mask, pair);
                lhs = t;
            }
            if (!rhs_unsigned) {
                int t = zc_alloc_temp(c);
                bf_and(c, t, rhs, mask, pair);
                rhs = t;
            }
        }
    }
    return bf_compound_op(c, op, lhs, rhs, pair, signed_op,
                          use_common_type && !signed_op);
}

/* Sprint 450: byte-window access for a field of at most 64 bits that
 * crosses a 64-bit boundary within its container (packed layout:
 * `struct __attribute__((packed)) { unsigned a:30;
 * unsigned long long c:40; }` puts c at bits 30..69).  The 128-bit
 * RMW path cannot serve this on 32-bit targets (no load128/store128
 * emitter, and the 128-bit shift helpers are not in zero_rt there),
 * and it touches bytes outside the object everywhere.  Touching only
 * the field's own bytes is exact on every target.  `wide` selects
 * the GPR64-pair domain on 32-bit targets. */
static int bf_byte_addr(ZeroCCCompiler *c, int addr_temp, int byte_off) {
    if (byte_off == 0) return addr_temp;
    int off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off, byte_off);
    int a = zc_alloc_temp(c);
    ir_emit_add(c, a, addr_temp, off);
    return a;
}

int zc_bf_load_bytes(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                     int bit_width, bool wide) {
    int first = bit_offset / 8;
    int last = (bit_offset + bit_width - 1) / 8;
    if (wide) {
        /* Accumulate the two 32-bit halves with plain ops and mk64
         * once: a chain of GPR64-pair temps (mul64/or64 per byte)
         * misallocated under register pressure on riscv32. */
        int acc_lo = zc_alloc_temp(c); ir_emit_mov_imm(c, acc_lo, 0);
        int acc_hi = zc_alloc_temp(c); ir_emit_mov_imm(c, acc_hi, 0);
        for (int i = first; i <= last; i++) {
            int byte_t = zc_alloc_temp(c);
            ir_emit_load_byte(c, byte_t, bf_byte_addr(c, addr_temp, i));
            int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, 0xFF);
            int b = zc_alloc_temp(c); ir_emit_and(c, b, byte_t, m);
            int shift = i * 8 - bit_offset;
            if (shift >= 32) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, shift - 32);
                int t = zc_alloc_temp(c); ir_emit_shl(c, t, b, amt);
                int n = zc_alloc_temp(c); ir_emit_or(c, n, acc_hi, t); acc_hi = n;
            } else if (shift > 0) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, shift);
                int t = zc_alloc_temp(c); ir_emit_shl(c, t, b, amt);
                int n = zc_alloc_temp(c); ir_emit_or(c, n, acc_lo, t); acc_lo = n;
                if (shift > 24) {
                    int amt2 = zc_alloc_temp(c); ir_emit_mov_imm(c, amt2, 32 - shift);
                    int t2 = zc_alloc_temp(c); ir_emit_shr(c, t2, b, amt2);
                    int n2 = zc_alloc_temp(c); ir_emit_or(c, n2, acc_hi, t2); acc_hi = n2;
                }
            } else if (shift < 0) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, -shift);
                int t = zc_alloc_temp(c); ir_emit_shr(c, t, b, amt);
                int n = zc_alloc_temp(c); ir_emit_or(c, n, acc_lo, t); acc_lo = n;
            } else {
                int n = zc_alloc_temp(c); ir_emit_or(c, n, acc_lo, b); acc_lo = n;
            }
        }
        uint64_t val_mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
        int ml = zc_alloc_temp(c); ir_emit_mov_imm(c, ml, (int64_t)(uint32_t)val_mask);
        int lo = zc_alloc_temp(c); ir_emit_and(c, lo, acc_lo, ml);
        int mh = zc_alloc_temp(c); ir_emit_mov_imm(c, mh, (int64_t)(uint32_t)(val_mask >> 32));
        int hi = zc_alloc_temp(c); ir_emit_and(c, hi, acc_hi, mh);
        int res = zc_alloc_temp(c); ir_emit_mk64(c, res, lo, hi);
        return res;
    }
    int acc = zc_alloc_temp(c);
    bf_mov_imm(c, acc, 0, wide);
    for (int i = first; i <= last; i++) {
        int byte_t = zc_alloc_temp(c);
        ir_emit_load_byte(c, byte_t, bf_byte_addr(c, addr_temp, i));
        /* load_byte sign-extends on RISC-V (lb); the byte's bits are
         * unsigned here. */
        int m = zc_alloc_temp(c);
        ir_emit_mov_imm(c, m, 0xFF);
        int contrib = zc_alloc_temp(c);
        ir_emit_and(c, contrib, byte_t, m);
        int shift = i * 8 - bit_offset;
        if (shift > 0) {
            /* Multiply rather than shift: the byte temp is narrow,
             * and a plain shift of it is a word shift on RISC-V
             * (sllw), losing bits at shift >= 32. */
            int amt = zc_alloc_temp(c);
            bf_mov_imm(c, amt, (int64_t)(1ULL << shift), wide);
            int shifted = zc_alloc_temp(c);
            ir_emit_mul(c, shifted, contrib, amt);
            contrib = shifted;
        } else if (shift < 0) {
            int amt = zc_alloc_temp(c);
            ir_emit_mov_imm(c, amt, -shift);
            int shifted = zc_alloc_temp(c);
            bf_shr(c, shifted, contrib, amt, wide, false);
            contrib = shifted;
        }
        int next = zc_alloc_temp(c);
        bf_or(c, next, acc, contrib, wide);
        acc = next;
    }
    uint64_t val_mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
    int mask_t = zc_alloc_temp(c);
    bf_mov_imm(c, mask_t, (int64_t)val_mask, wide);
    int masked = zc_alloc_temp(c);
    bf_and(c, masked, acc, mask_t, wide);
    return masked;
}

void zc_bf_store_bytes(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                       int bit_width, int masked_val, bool wide) {
    int first = bit_offset / 8;
    int last = (bit_offset + bit_width - 1) / 8;
    int val_lo = masked_val, val_hi = TEMP_NONE;
    if (wide) {
        val_lo = zc_alloc_temp(c); ir_emit_trunc64_32(c, val_lo, masked_val);
        val_hi = zc_alloc_temp(c); ir_emit_hi64(c, val_hi, masked_val);
    }
    for (int i = first; i <= last; i++) {
        int lo = i * 8 > bit_offset ? i * 8 : bit_offset;
        int hi = (i + 1) * 8 < bit_offset + bit_width ? (i + 1) * 8
                                                      : bit_offset + bit_width;
        unsigned byte_mask = 0;
        for (int b = lo; b < hi; b++) byte_mask |= 1u << (b - i * 8);
        int a = bf_byte_addr(c, addr_temp, i);
        int cur = zc_alloc_temp(c);
        ir_emit_load_byte(c, cur, a);
        int cmask = zc_alloc_temp(c);
        ir_emit_mov_imm(c, cmask, (int32_t)(~byte_mask & 0xFFu));
        int cleared = zc_alloc_temp(c);
        ir_emit_and(c, cleared, cur, cmask);
        int shift = i * 8 - bit_offset;
        int bits;
        if (wide) {
            /* Extract this byte from the lo/hi halves with plain ops. */
            if (shift >= 32) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, shift - 32);
                bits = zc_alloc_temp(c); ir_emit_shr(c, bits, val_hi, amt);
            } else if (shift > 0) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, shift);
                int t = zc_alloc_temp(c); ir_emit_shr(c, t, val_lo, amt);
                if (shift > 24) {
                    int amt2 = zc_alloc_temp(c); ir_emit_mov_imm(c, amt2, 32 - shift);
                    int t2 = zc_alloc_temp(c); ir_emit_shl(c, t2, val_hi, amt2);
                    bits = zc_alloc_temp(c); ir_emit_or(c, bits, t, t2);
                } else bits = t;
            } else if (shift < 0) {
                int amt = zc_alloc_temp(c); ir_emit_mov_imm(c, amt, -shift);
                bits = zc_alloc_temp(c); ir_emit_shl(c, bits, val_lo, amt);
            } else bits = val_lo;
        } else {
            bits = masked_val;
            if (shift != 0) {
                int amt = zc_alloc_temp(c);
                ir_emit_mov_imm(c, amt, shift > 0 ? shift : -shift);
                int shifted = zc_alloc_temp(c);
                if (shift > 0) bf_shr(c, shifted, bits, amt, wide, false);
                else bf_shl(c, shifted, bits, amt, wide);
                bits = shifted;
            }
        }
        int bmask = zc_alloc_temp(c);
        ir_emit_mov_imm(c, bmask, (int32_t)byte_mask);
        int masked_bits = zc_alloc_temp(c);
        ir_emit_and(c, masked_bits, bits, bmask);
        int combined = zc_alloc_temp(c);
        ir_emit_or(c, combined, cleared, masked_bits);
        ir_emit_store_byte(c, combined, a);
    }
}

/* Sprint 1002: declared __int128 bit-field wider than 32 bits on
 * ILP32. The GPR128 RMW path has no 32-bit emitter (temps there are
 * slot addresses), and the 64-bit container path truncates the RHS.
 * Word-domain load/store into an address-form slot. Little-endian
 * units only; callers exclude scalar_storage_order big-endian. */
static int bf_w32_word_addr(ZeroCCCompiler *c, int addr, int word_idx) {
    return bf_byte_addr(c, addr, word_idx * 4);
}
static int bf_w32_imm(ZeroCCCompiler *c, int32_t v) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, v);
    return t;
}
static int bf_w32_shift(ZeroCCCompiler *c, int v, int amt, bool left) {
    if (!amt) return v;
    int a = bf_w32_imm(c, amt);
    int t = zc_alloc_temp(c);
    if (left) ir_emit_shl(c, t, v, a);
    else ir_emit_shr(c, t, v, a);
    return t;
}

int zc_bf_w32_i128_load(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                        int bit_width, bool is_signed) {
    int slot = zc_w32_i128_slot(c);
    int first_w = bit_offset / 32;
    int last_w = (bit_offset + bit_width - 1) / 32;
    int uw[8];
    for (int i = first_w; i <= last_w && i < 8; i++) {
        uw[i] = zc_alloc_temp(c);
        ir_emit_load_32(c, uw[i], bf_w32_word_addr(c, addr_temp, i));
    }
    int vw[4];
    for (int k = 0; k < 4; k++) {
        int pos = bit_offset + k * 32;
        if (k * 32 >= bit_width) { vw[k] = bf_w32_imm(c, 0); continue; }
        int wi = pos / 32, sh = pos % 32;
        int v = bf_w32_shift(c, uw[wi], sh, false);
        if (sh && wi + 1 <= last_w) {
            int hi = bf_w32_shift(c, uw[wi + 1], 32 - sh, true);
            int t = zc_alloc_temp(c);
            ir_emit_or(c, t, v, hi);
            v = t;
        }
        vw[k] = v;
    }
    if (bit_width % 32) {
        int k = bit_width / 32;
        int m = bf_w32_imm(c, (int32_t)((1u << (bit_width % 32)) - 1u));
        int t = zc_alloc_temp(c);
        ir_emit_and(c, t, vw[k], m);
        vw[k] = t;
    }
    if (is_signed && bit_width < 128) {
        int k = (bit_width - 1) / 32, sb = (bit_width - 1) % 32;
        int s1 = bf_w32_shift(c, vw[k], sb, false);
        int one = bf_w32_imm(c, 1);
        int sign = zc_alloc_temp(c);
        ir_emit_and(c, sign, s1, one);
        int neg = zc_alloc_temp(c);
        ir_emit_neg(c, neg, sign); /* 0 or -1 */
        if (bit_width % 32) {
            unsigned keep = (1u << (bit_width % 32)) - 1u;
            int km = bf_w32_imm(c, (int32_t)keep);
            int kept = zc_alloc_temp(c);
            ir_emit_and(c, kept, vw[k], km);
            int fm = bf_w32_imm(c, (int32_t)~keep);
            int fill = zc_alloc_temp(c);
            ir_emit_and(c, fill, neg, fm);
            int t = zc_alloc_temp(c);
            ir_emit_or(c, t, kept, fill);
            vw[k] = t;
        }
        for (int i = k + 1; i < 4; i++) vw[i] = neg;
    }
    for (int k = 0; k < 4; k++)
        ir_emit_store_32(c, vw[k], bf_w32_word_addr(c, slot, k));
    c->expr.is_float = 0;
    c->expr.is_128 = 1;
    c->expr.is_64 = 0;
    return slot;
}

void zc_bf_w32_i128_store(ZeroCCCompiler *c, int addr_temp, int bit_offset,
                          int bit_width, int slot) {
    int first_w = bit_offset / 32;
    int last_w = (bit_offset + bit_width - 1) / 32;
    int vw[4];
    for (int k = 0; k < 4; k++) {
        vw[k] = zc_alloc_temp(c);
        ir_emit_load_32(c, vw[k], bf_w32_word_addr(c, slot, k));
    }
    for (int wi = first_w; wi <= last_w && wi < 8; wi++) {
        int lo = wi * 32 > bit_offset ? wi * 32 : bit_offset;
        int hi = (wi + 1) * 32 < bit_offset + bit_width
                     ? (wi + 1) * 32 : bit_offset + bit_width;
        unsigned keep = 0;
        for (int b = lo; b < hi; b++) keep |= 1u << (b - wi * 32);
        int a = bf_w32_word_addr(c, addr_temp, wi);
        int cur = zc_alloc_temp(c);
        ir_emit_load_32(c, cur, a);
        int cm = bf_w32_imm(c, (int32_t)~keep);
        int cleared = zc_alloc_temp(c);
        ir_emit_and(c, cleared, cur, cm);
        /* Value bits for this unit word: value bit lo-bit_offset. */
        int q = lo - bit_offset;
        int vk = q / 32, sh = q % 32;
        int bits = bf_w32_shift(c, vw[vk], sh, false);
        if (sh && vk + 1 < 4) {
            int hi_bits = bf_w32_shift(c, vw[vk + 1], 32 - sh, true);
            int t = zc_alloc_temp(c);
            ir_emit_or(c, t, bits, hi_bits);
            bits = t;
        }
        bits = bf_w32_shift(c, bits, lo - wi * 32, true);
        int km = bf_w32_imm(c, (int32_t)keep);
        int masked = zc_alloc_temp(c);
        ir_emit_and(c, masked, bits, km);
        int comb = zc_alloc_temp(c);
        ir_emit_or(c, comb, cleared, masked);
        ir_emit_store_32(c, comb, a);
    }
}

/* _Bool bit-field conversion (C99 6.3.1.2 + 6.5.16.1): the value stored
 * is the source converted to _Bool (value != 0), NOT the source masked
 * to the field width - s.f = 2, s.f = 0.5 and s.f += 2 all store 1.
 * These helpers return a plain integer temp holding 0 or 1; callers
 * widen it into their container domain (pair/128) before masking. */
static bool bf_arith_op(uint32_t op) {
    return op == TK_ADD_ASSIGN || op == TK_SUB_ASSIGN ||
           op == TK_MUL_ASSIGN || op == TK_DIV_ASSIGN;
}

static int bf_bool_plain(ZeroCCCompiler *c, int temp, bool wide,
                         bool is_128, bool is_float_rhs) {
    if (is_float_rhs) return lower_bool_from_double(c, temp);
    int v = temp;
    if (is_128) {
        int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, temp);
        int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, temp);
        v = zc_alloc_temp(c); ir_emit_or(c, v, lo, hi);
    } else if (wide) {
        int lo = zc_alloc_temp(c); ir_emit_trunc64_32(c, lo, temp);
        int hi = zc_alloc_temp(c); ir_emit_hi64(c, hi, temp);
        v = zc_alloc_temp(c); ir_emit_or(c, v, lo, hi);
    }
    lower_bool_normalize(c, v);
    return v;
}

/* Compound _Bool bit-field with a real-FP or complex RHS: arithmetic in
 * the RHS type, then convert the result to _Bool.  curr is the plain
 * 0/1 field value.  Returns TEMP_NONE for integer RHS shapes (caller
 * runs the integer compound op and normalizes its result). */
static int bf_bool_compound_result(ZeroCCCompiler *c, uint32_t op, int curr,
                                   int right_temp, bool right_is_float,
                                   const TypeInfo *right_ti) {
    if (!bf_arith_op(op)) return TEMP_NONE;
    if (right_is_float) {
        int curr_f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)curr_f, (uint32_t)curr);
        int res_f = zc_alloc_temp(c);
        switch (op) {
            case TK_ADD_ASSIGN: ir_emit_fadd(c, res_f, curr_f, right_temp); break;
            case TK_SUB_ASSIGN: ir_emit_fsub(c, res_f, curr_f, right_temp); break;
            case TK_MUL_ASSIGN: ir_emit_fmul(c, res_f, curr_f, right_temp); break;
            default:            ir_emit_fdiv(c, res_f, curr_f, right_temp); break;
        }
        return lower_bool_from_double(c, res_f);
    }
    if (!right_ti || right_ti->kind != TYPE_KIND_COMPLEX) return TEMP_NONE;
    const TypeInfo *el = right_ti->details.array.base;
    size_t esz = el ? type_size(el) : 8;
    int half = zc_cx_elem_half_ti(el);
    bool src_fp = zc_cx_elem_fp_ti(el);
    int a2 = zc_alloc_temp(c);
    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int32_t)esz);
    ir_emit_add(c, a2, right_temp, o2);
    int re, im;
    if (src_fp) {
        re = zc_cx_load_fp_part(c, right_temp, esz, half);
        im = zc_cx_load_fp_part(c, a2, esz, half);
    } else {
        int ri = zc_alloc_temp(c), ii = zc_alloc_temp(c);
        if (esz == 1) { ir_emit_load_byte(c, ri, right_temp); ir_emit_load_byte(c, ii, a2); }
        else if (esz == 2) { ir_emit_load_16(c, ri, right_temp); ir_emit_load_16(c, ii, a2); }
        else if (esz == 4) { ir_emit_load_32(c, ri, right_temp); ir_emit_load_32(c, ii, a2); }
        else { ir_emit_deref(c, ri, right_temp); ir_emit_deref(c, ii, a2); }
        if (el) { lower_extend_narrow(c, ri, el); lower_extend_narrow(c, ii, el); }
        re = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)re, (uint32_t)ri);
        im = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)im, (uint32_t)ii);
    }
    int curr_f = zc_alloc_temp(c);
    ir_emit_cvtsi2sd(c, (uint32_t)curr_f, (uint32_t)curr);
    int res_re = zc_alloc_temp(c), res_im = zc_alloc_temp(c);
    switch (op) {
        case TK_ADD_ASSIGN:
            ir_emit_fadd(c, res_re, curr_f, re);
            ir_emit_fmov(c, (uint32_t)res_im, (uint32_t)im);
            break;
        case TK_SUB_ASSIGN: {
            ir_emit_fsub(c, res_re, curr_f, re);
            int zero_f = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)zero_f,
                             (int64_t)zc_rodata_double_offset(c, 0.0));
            ir_emit_fsub(c, res_im, zero_f, im);
            break;
        }
        case TK_MUL_ASSIGN:
            ir_emit_fmul(c, res_re, curr_f, re);
            ir_emit_fmul(c, res_im, curr_f, im);
            break;
        default: { /* curr / (re + i*im) */
            int rr = zc_alloc_temp(c); ir_emit_fmul(c, rr, re, re);
            int ii2 = zc_alloc_temp(c); ir_emit_fmul(c, ii2, im, im);
            int den = zc_alloc_temp(c); ir_emit_fadd(c, den, rr, ii2);
            int num_re = zc_alloc_temp(c); ir_emit_fmul(c, num_re, curr_f, re);
            ir_emit_fdiv(c, res_re, num_re, den);
            int num_im = zc_alloc_temp(c); ir_emit_fmul(c, num_im, curr_f, im);
            int quo_im = zc_alloc_temp(c); ir_emit_fdiv(c, quo_im, num_im, den);
            int zero_f = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)zero_f,
                             (int64_t)zc_rodata_double_offset(c, 0.0));
            ir_emit_fsub(c, res_im, zero_f, quo_im);
            break;
        }
    }
    int zero_f = zc_alloc_temp(c);
    ir_emit_fmov_imm(c, (uint32_t)zero_f, (int64_t)zc_rodata_double_offset(c, 0.0));
    int cr = zc_alloc_temp(c);
    ir_emit_cmp(c, res_re, zero_f);
    ir_emit_cond_set(c, cr, CC_NE);
    int ci = zc_alloc_temp(c);
    ir_emit_cmp(c, res_im, zero_f);
    ir_emit_cond_set(c, ci, CC_NE);
    int res = zc_alloc_temp(c);
    ir_emit_or(c, res, cr, ci);
    c->expr.is_float = 0;
    return res;
}

/* `field op= double` on an integer bit-field: operate in double on the
 * field's value. The caller converts and stores the result. */
static int bf_fp_compound_value(ZeroCCCompiler *c, int addr_temp, uint32_t op,
                                int right_temp, int bit_offset, int bit_width,
                                bool is_signed, const TypeInfo *ti) {
    bool wide = zc_target_is_32bit(c) && bit_width > 32;
    int cur = zc_bf_load_bytes(c, addr_temp, bit_offset, bit_width, wide);
    if (is_signed && bit_width < 64) {
        int s = zc_alloc_temp(c);
        bf_mov_imm(c, s, (int64_t)(1ULL << (bit_width - 1)), wide);
        int x = zc_alloc_temp(c);
        bf_xor(c, x, cur, s, wide);
        int e = zc_alloc_temp(c);
        bf_sub(c, e, x, s, wide);
        cur = e;
    }
    int cur_f;
    if (zc_target_is_32bit(c) && (wide || (!is_signed && bit_width == 32))) {
        c->expr.is_64 = wide;
        cur_f = zc_emit_int_to_fp(c, cur, ti, false);
    } else {
        cur_f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)cur_f, (uint32_t)cur);
    }
    int res = zc_alloc_temp(c);
    if (op == TK_ADD_ASSIGN) ir_emit_fadd(c, res, cur_f, right_temp);
    else if (op == TK_SUB_ASSIGN) ir_emit_fsub(c, res, cur_f, right_temp);
    else if (op == TK_MUL_ASSIGN) ir_emit_fmul(c, res, cur_f, right_temp);
    else ir_emit_fdiv(c, res, cur_f, right_temp);
    return res;
}

static int bf_update_member(ZeroCCCompiler *c, ZeroCCASTNode *left_node,
                            int addr_temp, uint32_t op, int right_temp,
                            bool right_is_128, bool right_is_64,
                            bool right_unsigned, unsigned right_bits,
                            bool right_is_float, const TypeInfo *right_ti,
                            bool post) {
    uint8_t bit_offset = (uint8_t)(left_node->aux.step & 0xFF);
    uint8_t bit_width = (uint8_t)((left_node->aux.step >> 8) & 0xFF);
    bool is_signed = ((left_node->aux.step >> 16) & 1) != 0;
    bool sso_be = ((left_node->aux.step >> 17) & 1) != 0;
    int sso_unit = (int)((left_node->aux.step >> 18) & 0xF);
    if (sso_unit) sso_unit = 1 << sso_unit; /* log2 code -> bytes (2/4/8/16) */
    TypeInfo *bf_ti = ast_node_get_typeinfo(c, left_node);
    bool is_bool = ((left_node->aux.step >> 22) & 1) != 0 ||
                   (bf_ti && bf_ti->kind == TYPE_KIND_BOOL);
    bool op_is_compound = (op != TK_ASSIGN && op != '=');
    if (right_is_float && !is_bool && op_is_compound && !post && !sso_be &&
        bf_arith_op(op) && bit_width <= 64) {
        right_temp = bf_fp_compound_value(c, addr_temp, op, right_temp, bit_offset,
                                          bit_width, is_signed, bf_ti);
        op = TK_ASSIGN;
        op_is_compound = false;
    }
    if (right_is_float && !is_bool && !op_is_compound && bit_width <= 64) {
        size_t size = bit_width > 32 ? 8 : 4;
        right_temp = zc_emit_fp_to_int(c, right_temp, size, !is_signed && bit_width >= 32);
        right_is_float = false;
        right_is_64 = zc_target_is_32bit(c) && size == 8;
        right_ti = NULL;
    }
    /* Sprint 1002: ILP32 declared __int128 field wider than 32 bits:
     * byte-domain RMW on an address-form slot. */
    if (zc_target_is_32bit(c) && !sso_be && bit_width > 32 &&
        (bit_width > 64 || (bf_ti && bf_ti->kind == TYPE_KIND_INT128))) {
        int old_slot = TEMP_NONE;
        int val_slot;
        if (op_is_compound) {
            old_slot = zc_bf_w32_i128_load(c, addr_temp, bit_offset,
                                           bit_width, is_signed);
            int rhs_slot = right_is_128 ? right_temp
                : zc_w32_i128_from_scalar(c, right_temp, right_is_64,
                                          right_unsigned);
            switch (op) {
                case TK_ADD_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_PLUS, old_slot, rhs_slot, !is_signed); break;
                case TK_SUB_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_MINUS, old_slot, rhs_slot, !is_signed); break;
                case TK_MUL_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_STAR, old_slot, rhs_slot, !is_signed); break;
                case TK_AND_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_AMP, old_slot, rhs_slot, !is_signed); break;
                case TK_OR_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_PIPE, old_slot, rhs_slot, !is_signed); break;
                case TK_XOR_ASSIGN:
                    val_slot = zc_w32_i128_binop(c, TK_CARET, old_slot, rhs_slot, !is_signed); break;
                case TK_DIV_ASSIGN:
                    val_slot = zc_w32_i128_divmod(c, TK_SLASH, old_slot, rhs_slot, !is_signed); break;
                case TK_MOD_ASSIGN:
                    val_slot = zc_w32_i128_divmod(c, TK_PERCENT, old_slot, rhs_slot, !is_signed); break;
                case TK_SHL_ASSIGN:
                    val_slot = zc_w32_i128_shift(c, TK_SHL, old_slot, right_temp, !is_signed); break;
                case TK_SHR_ASSIGN:
                    val_slot = zc_w32_i128_shift(c, TK_SHR, old_slot, right_temp, !is_signed); break;
                default: val_slot = rhs_slot; break;
            }
        } else {
            val_slot = right_is_128 ? right_temp
                : zc_w32_i128_from_scalar(c, right_temp, right_is_64,
                                          right_unsigned);
        }
        zc_bf_w32_i128_store(c, addr_temp, bit_offset, bit_width, val_slot);
        if (post) return old_slot;
        /* Assignment value: field value masked/sign-extended. */
        return zc_bf_w32_i128_load(c, addr_temp, bit_offset, bit_width,
                                   is_signed);
    }
    /* FP/complex RHS temp must not be widened as an integer pair/128. */
    bool bool_special_rhs = is_bool &&
        (right_is_float ||
         (op_is_compound && bf_arith_op(op) && right_ti &&
          right_ti->kind == TYPE_KIND_COMPLEX));

    if ((int)bit_offset + (int)bit_width > 64 && bit_width <= 64 && !sso_be) {
        /* Packed straddle across the 64-bit boundary: byte-window RMW
         * (see zc_bf_load_bytes).  The value domain is 64-bit. */
        bool wide = zc_target_is_32bit(c);
        bool is_compound = (op != TK_ASSIGN && op != '=');
        bool compound_shift = is_compound &&
            (op == TK_SHL_ASSIGN || op == TK_SHR_ASSIGN);
        if (wide && compound_shift && right_is_64) {
            int t = zc_alloc_temp(c);
            ir_emit_trunc64_32(c, t, right_temp);
            right_temp = t;
        } else if (wide && !compound_shift && !right_is_64 && !bool_special_rhs) {
            int t = zc_alloc_temp(c);
            if (right_unsigned) ir_emit_zext32_64(c, t, right_temp);
            else ir_emit_sext32_64(c, t, right_temp);
            right_temp = t;
        }
        int old_field = TEMP_NONE;
        if (is_compound) {
            int curr_val = zc_bf_load_bytes(c, addr_temp, bit_offset, bit_width, wide);
            if (is_signed && bit_width < 64) {
                int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
                int s_temp = zc_alloc_temp(c);
                bf_mov_imm(c, s_temp, sign_bit, wide);
                int x_temp = zc_alloc_temp(c);
                bf_xor(c, x_temp, curr_val, s_temp, wide);
                int e_temp = zc_alloc_temp(c);
                bf_sub(c, e_temp, x_temp, s_temp, wide);
                curr_val = e_temp;
            }
            old_field = curr_val;
            int bool_res = TEMP_NONE;
            if (is_bool) {
                int curr_plain = curr_val;
                if (wide) {
                    curr_plain = zc_alloc_temp(c);
                    ir_emit_trunc64_32(c, curr_plain, curr_val);
                }
                bool_res = bf_bool_compound_result(c, op, curr_plain, right_temp,
                                                   right_is_float, right_ti);
            }
            if (bool_res != TEMP_NONE) {
                right_temp = bool_res;
                if (wide) {
                    int t = zc_alloc_temp(c);
                    ir_emit_zext32_64(c, t, right_temp);
                    right_temp = t;
                }
            } else {
                right_temp = bf_compound_field_op(c, op, curr_val, right_temp,
                                                   wide, bit_width, is_signed,
                                                   right_bits, right_unsigned);
                if (is_bool) {
                    right_temp = bf_bool_plain(c, right_temp, wide, false, false);
                    if (wide) {
                        int t = zc_alloc_temp(c);
                        ir_emit_zext32_64(c, t, right_temp);
                        right_temp = t;
                    }
                }
            }
        } else if (is_bool) {
            right_temp = bf_bool_plain(c, right_temp, wide && !bool_special_rhs,
                                       right_is_128, right_is_float);
            if (wide) {
                int t = zc_alloc_temp(c);
                ir_emit_zext32_64(c, t, right_temp);
                right_temp = t;
            }
        }
        uint64_t val_mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
        int val_mask_temp = zc_alloc_temp(c);
        bf_mov_imm(c, val_mask_temp, (int64_t)val_mask, wide);
        int masked_val = zc_alloc_temp(c);
        bf_and(c, masked_val, right_temp, val_mask_temp, wide);
        int field_val = masked_val;
        if (is_signed && bit_width > 0 && bit_width < 64) {
            int64_t sb = (int64_t)(1ULL << (bit_width - 1));
            int sft = zc_alloc_temp(c);
            bf_mov_imm(c, sft, sb, wide);
            int xft = zc_alloc_temp(c);
            bf_xor(c, xft, field_val, sft, wide);
            int eft = zc_alloc_temp(c);
            bf_sub(c, eft, xft, sft, wide);
            field_val = eft;
        }
        zc_bf_store_bytes(c, addr_temp, bit_offset, bit_width, masked_val, wide);
        c->expr.is_float = 0;
        c->expr.is_128 = 0;
        if (post) field_val = old_field;
        {
            TypeInfo *pti = ast_node_get_typeinfo(c, left_node);
            if (pti && pti->kind == TYPE_KIND_INT128)
                return zc_bf_value_to_i128(c, field_val, is_signed,
                                           wide || !zc_target_is_32bit(c));
        }
        if (wide && bit_width <= 32) {
            int t = zc_alloc_temp(c);
            ir_emit_trunc64_32(c, t, field_val);
            field_val = t;
            c->expr.is_64 = 0;
        } else {
            c->expr.is_64 = wide ? 1 : 0;
        }
        return field_val;
    }

    if ((int)bit_offset + (int)bit_width > 64) {
        /* Sprint 113: 16-byte allocation unit - the field value does not
         * fit in one 64-bit word; the whole RMW runs on a GPR128 (lo,hi).
         * Covers both >64-bit fields and narrow fields in the upper word
         * (bit_offset >= 64). */
        bool is_compound = (op != TK_ASSIGN && op != '=');
        int unit = zc_alloc_temp(c);
        ir_emit_load128(c, unit, addr_temp);
        if (sso_be) unit = zc_emit_unit_bswap128(c, unit);

        /* Extract the current field value (128-bit) for the compound op. */
        int cur = unit;
        if (bit_offset > 0) {
            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, cur);
            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, cur);
            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
            zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, bit_offset, TK_SHR, false);
            cur = zc_alloc_temp(c); ir_emit_mk128(c, cur, dlo, dhi);
        }
        /* bw < 64 keeps the value entirely in the low word (hi mask 0);
         * the shift count must never go negative (UB). */
        uint64_t vm_hi = (bit_width >= 128) ? ~0ULL :
                         (bit_width > 64 ? ((1ULL << (bit_width - 64)) - 1) : 0ULL);
        int vm_lo_t = zc_alloc_temp(c); ir_emit_mov_imm(c, vm_lo_t, (int64_t)~0ULL);
        int vm_hi_t = zc_alloc_temp(c); ir_emit_mov_imm(c, vm_hi_t, (int64_t)vm_hi);
        int vm = zc_alloc_temp(c); ir_emit_mk128(c, vm, vm_lo_t, vm_hi_t);
        int curm = zc_alloc_temp(c); ir_emit_and128(c, curm, cur, vm);
        cur = curm;
        if (is_signed && bit_width < 128) {
            int64_t sb = (int64_t)(1ULL << (bit_width - 65));
            int zlo = zc_alloc_temp(c); ir_emit_mov_imm(c, zlo, 0);
            int shi = zc_alloc_temp(c); ir_emit_mov_imm(c, shi, sb);
            int sbt = zc_alloc_temp(c); ir_emit_mk128(c, sbt, zlo, shi);
            int xt = zc_alloc_temp(c); ir_emit_xor128(c, xt, cur, sbt);
            cur = zc_alloc_temp(c); ir_emit_sub128(c, cur, xt, sbt);
        }

        /* _Bool field in the upper word: convert first (plain int
         * 0/1), then widen; FP/complex RHS temps are not 128-bit
         * integers to widen. */
        int bool_newval = TEMP_NONE;
        if (is_bool && !is_compound) {
            bool_newval = bf_bool_plain(c, right_temp, false,
                                        right_is_128, right_is_float);
        } else if (is_bool && is_compound) {
            int curr_plain = zc_alloc_temp(c);
            ir_emit_lo128(c, curr_plain, cur);
            bool_newval = bf_bool_compound_result(c, op, curr_plain, right_temp,
                                                  right_is_float, right_ti);
        }
        if (bool_newval != TEMP_NONE) {
            int r128 = zc_alloc_temp(c);
            ir_emit_zext64_128(c, r128, bool_newval);
            right_temp = r128;
            is_compound = false; /* result already computed */
        } else {
            /* Widen the RHS to 128 bits when it is not already. */
            if (!right_is_128) {
                int r128 = zc_alloc_temp(c);
                if (is_signed) ir_emit_sext64_128(c, r128, right_temp);
                else ir_emit_zext64_128(c, r128, right_temp);
                right_temp = r128;
            }
        }

        int newval = right_temp;
        if (is_compound) {
            newval = zc_alloc_temp(c);
            switch (op) {
                case TK_ADD_ASSIGN: ir_emit_add128(c, newval, cur, right_temp); break;
                case TK_SUB_ASSIGN: ir_emit_sub128(c, newval, cur, right_temp); break;
                case TK_MUL_ASSIGN: ir_emit_mul128(c, newval, cur, right_temp); break;
                case TK_AND_ASSIGN: ir_emit_and128(c, newval, cur, right_temp); break;
                case TK_OR_ASSIGN:  ir_emit_or128(c, newval, cur, right_temp); break;
                case TK_XOR_ASSIGN: ir_emit_xor128(c, newval, cur, right_temp); break;
                case TK_DIV_ASSIGN:
                case TK_MOD_ASSIGN:
                    newval = assign_emit_128_divmod(c, cur, right_temp,
                                                     op == TK_DIV_ASSIGN,
                                                     !is_signed);
                    break;
                case TK_SHL_ASSIGN:
                case TK_SHR_ASSIGN:
                    newval = assign_emit_128_var_shift(c, cur, right_temp,
                                                        op == TK_SHL_ASSIGN,
                                                        !is_signed);
                    break;
                default: ir_emit_mov128(c, newval, right_temp); break;
            }
            if (is_bool) {
                int b = bf_bool_plain(c, newval, false, true, false);
                newval = zc_alloc_temp(c);
                ir_emit_zext64_128(c, newval, b);
            }
        }

        /* Value of the assignment expression: the field value (C11 6.5.16.1)
         * - masked to the field width, sign-extended for signed fields. */
        int field_val = zc_alloc_temp(c);
        ir_emit_and128(c, field_val, newval, vm);
        if (is_signed && bit_width < 128) {
            int64_t sb = (int64_t)(1ULL << (bit_width - 65));
            int zlo = zc_alloc_temp(c); ir_emit_mov_imm(c, zlo, 0);
            int shi = zc_alloc_temp(c); ir_emit_mov_imm(c, shi, sb);
            int sbt = zc_alloc_temp(c); ir_emit_mk128(c, sbt, zlo, shi);
            int xt = zc_alloc_temp(c); ir_emit_xor128(c, xt, field_val, sbt);
            field_val = zc_alloc_temp(c); ir_emit_sub128(c, field_val, xt, sbt);
        }

        /* Store back: clear the field bits, OR in the value shifted into
         * position. fmask = vmask << bit_offset (compile-time 128-bit const). */
        uint64_t f_lo, f_hi;
        if (bit_offset == 0) { f_lo = ~0ULL; f_hi = vm_hi; }
        else if (bit_offset < 64) {
            f_lo = ~0ULL << bit_offset;
            f_hi = (vm_hi << bit_offset) | (~0ULL >> (64 - bit_offset));
        } else { f_lo = 0; f_hi = ~0ULL << (bit_offset - 64); }
        int fmask = zc_alloc_temp(c);
        {
            int fml = zc_alloc_temp(c); ir_emit_mov_imm(c, fml, (int64_t)f_lo);
            int fmh = zc_alloc_temp(c); ir_emit_mov_imm(c, fmh, (int64_t)f_hi);
            ir_emit_mk128(c, fmask, fml, fmh);
        }
        int cmask = zc_alloc_temp(c);
        {
            int cml = zc_alloc_temp(c); ir_emit_mov_imm(c, cml, (int64_t)~f_lo);
            int cmh = zc_alloc_temp(c); ir_emit_mov_imm(c, cmh, (int64_t)~f_hi);
            ir_emit_mk128(c, cmask, cml, cmh);
        }
        int cleared = zc_alloc_temp(c);
        ir_emit_and128(c, cleared, unit, cmask);
        int bits = field_val;
        if (bit_offset > 0) {
            int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, bits);
            int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, bits);
            int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
            zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, bit_offset, TK_SHL, false);
            bits = zc_alloc_temp(c); ir_emit_mk128(c, bits, dlo, dhi);
        } else {
            /* field_val is sign-extended; the stored bits are its masked
             * two's-complement form. */
            bits = zc_alloc_temp(c); ir_emit_and128(c, bits, field_val, vm);
        }
        int combined = zc_alloc_temp(c);
        ir_emit_or128(c, combined, cleared, bits);
        if (sso_be) combined = zc_emit_unit_bswap128(c, combined);
        ir_emit_store128(c, combined, addr_temp);
        c->expr.is_float = 0;
        c->expr.is_128 = 1;
        return field_val;
    }

    uint64_t val_mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
    TypeInfo *ti = ast_node_get_typeinfo(c, left_node);
    size_t m_size = ti ? type_size(ti) : 4;
    /* Access width: the declared type's size, widened when a packed
     * field crosses its declared boundary (boff + bw beyond it). */
    size_t access_sz = m_size;
    size_t need_sz = ((size_t)bit_offset + bit_width + 7) / 8;
    while (access_sz < need_sz && access_sz < 8) access_sz *= 2;
    if (access_sz > 4) access_sz = 8;
    else if (access_sz > 2) access_sz = 4;
    else if (access_sz > 1) access_sz = 2;
    else access_sz = 1;
    bool is_64 = access_sz > 4;
    bool wide = is_64 && zc_target_is_32bit(c);
    bool is_compound = (op != TK_ASSIGN && op != '=');
    bool compound_shift = is_compound &&
        (op == TK_SHL_ASSIGN || op == TK_SHR_ASSIGN);

    /* Widen the RHS into the container domain on 32-bit targets: a
     * 32-bit RHS sign/zero-extends by its own signedness (converting
     * -1 to a 40-bit unsigned field sets all 40 bits; converting
     * 0xFFFFFFFFu to a signed 40-bit field does not).  A shift count
     * stays 32-bit. */
    if (wide && compound_shift && right_is_64) {
        int t = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, t, right_temp);
        right_temp = t;
    } else if (wide && !compound_shift && !right_is_64 && !bool_special_rhs) {
        int t = zc_alloc_temp(c);
        if (right_unsigned) ir_emit_zext32_64(c, t, right_temp);
        else ir_emit_sext32_64(c, t, right_temp);
        right_temp = t;
    }

    /* 1. Load current storage unit. */
    int curr_temp = zc_alloc_temp(c);
    if (wide) ir_emit_load64(c, curr_temp, addr_temp, 0);
    else if (access_sz == 1) ir_emit_load_byte(c, curr_temp, addr_temp);
    else if (access_sz == 2) ir_emit_load_16(c, curr_temp, addr_temp);
    else if (access_sz == 4) ir_emit_load_32(c, curr_temp, addr_temp);
    else ir_emit_deref(c, curr_temp, addr_temp);

    /* scalar_storage_order("big-endian"): convert the stored unit bytes
     * into the value domain before any bit manipulation. */
    if (sso_be) {
        curr_temp = zc_emit_unit_bswap(c, curr_temp, sso_unit);
    }

    int old_field = TEMP_NONE;
    if (is_compound) {
        int curr_val = curr_temp;
        if (bit_offset > 0) {
            int shift_amt = zc_alloc_temp(c);
            ir_emit_mov_imm(c, shift_amt, (int32_t)bit_offset);
            int shifted = zc_alloc_temp(c);
            bf_shr(c, shifted, curr_val, shift_amt, wide, false);
            curr_val = shifted;
        }
        int mask_t = zc_alloc_temp(c);
        bf_mov_imm(c, mask_t, (int64_t)val_mask, wide);
        int masked = zc_alloc_temp(c);
        bf_and(c, masked, curr_val, mask_t, wide);
        curr_val = masked;
        if (is_signed && bit_width < 64) {
            int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
            int s_temp = zc_alloc_temp(c);
            bf_mov_imm(c, s_temp, sign_bit, wide);
            int x_temp = zc_alloc_temp(c);
            bf_xor(c, x_temp, curr_val, s_temp, wide);
            int e_temp = zc_alloc_temp(c);
            bf_sub(c, e_temp, x_temp, s_temp, wide);
            curr_val = e_temp;
        }
        old_field = curr_val;
        int bool_res = TEMP_NONE;
        if (is_bool) {
            int curr_plain = curr_val;
            if (wide) {
                curr_plain = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, curr_plain, curr_val);
            }
            bool_res = bf_bool_compound_result(c, op, curr_plain, right_temp,
                                               right_is_float, right_ti);
        }
        if (bool_res != TEMP_NONE) {
            right_temp = bool_res;
            if (wide) {
                int t = zc_alloc_temp(c);
                ir_emit_zext32_64(c, t, right_temp);
                right_temp = t;
            }
        } else {
            right_temp = bf_compound_field_op(c, op, curr_val, right_temp,
                                               wide, bit_width, is_signed,
                                               right_bits, right_unsigned);
            if (is_bool) {
                right_temp = bf_bool_plain(c, right_temp, wide, false, false);
                if (wide) {
                    int t = zc_alloc_temp(c);
                    ir_emit_zext32_64(c, t, right_temp);
                    right_temp = t;
                }
            }
        }
    } else if (is_bool) {
        right_temp = bf_bool_plain(c, right_temp, wide && !bool_special_rhs,
                                   right_is_128, right_is_float);
        if (wide) {
            int t = zc_alloc_temp(c);
            ir_emit_zext32_64(c, t, right_temp);
            right_temp = t;
        }
    }

    /* 2. Clear target bits */
    uint64_t field_mask = (bit_width >= 64) ? ~0ULL : (val_mask << bit_offset);
    uint64_t clear_mask = ~field_mask;
    int clear_mask_temp = zc_alloc_temp(c);
    bf_mov_imm(c, clear_mask_temp, (int64_t)clear_mask, wide);
    int cleared_temp = zc_alloc_temp(c);
    bf_and(c, cleared_temp, curr_temp, clear_mask_temp, wide);

    /* 3. Mask incoming value to bit_width */
    int val_mask_temp = zc_alloc_temp(c);
    bf_mov_imm(c, val_mask_temp, (int64_t)val_mask, wide);
    int masked_val = zc_alloc_temp(c);
    bf_and(c, masked_val, right_temp, val_mask_temp, wide);

    /* Value of the assignment expression: the RHS converted to the
     * bit-field type (C99 6.5.16.1) - masked to the field width and
     * sign-extended for signed fields (c-torture execute/921016-1:
     * `(l.m = 1081)` on a signed 11-bit field is -967, not 1081). */
    int field_val = masked_val;
    if (is_signed && bit_width > 0 && bit_width < 64) {
        int64_t sb = (int64_t)(1ULL << (bit_width - 1));
        int sft = zc_alloc_temp(c);
        bf_mov_imm(c, sft, sb, wide);
        int xft = zc_alloc_temp(c);
        bf_xor(c, xft, field_val, sft, wide);
        int eft = zc_alloc_temp(c);
        bf_sub(c, eft, xft, sft, wide);
        field_val = eft;
    }

    /* 4. Shift into position */
    if (bit_offset > 0) {
        int shl_amt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, shl_amt, (int32_t)bit_offset);
        int shifted_val = zc_alloc_temp(c);
        bf_shl(c, shifted_val, masked_val, shl_amt, wide);
        masked_val = shifted_val;
    }

    /* 5. Combine and store (back to the storage domain for SSO-BE
     * units before the write). */
    int combined_temp = zc_alloc_temp(c);
    bf_or(c, combined_temp, cleared_temp, masked_val, wide);
    if (sso_be) {
        combined_temp = zc_emit_unit_bswap(c, combined_temp, sso_unit);
    }
    if (wide) ir_emit_store64(c, combined_temp, addr_temp, 0);
    else if (access_sz == 1) ir_emit_store_byte(c, combined_temp, addr_temp);
    else if (access_sz == 2) ir_emit_store_16(c, combined_temp, addr_temp);
    else if (access_sz == 4) ir_emit_store_32(c, combined_temp, addr_temp);
    else ir_emit_store_64(c, combined_temp, addr_temp);

    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    if (post) field_val = old_field;
    if (ti && ti->kind == TYPE_KIND_INT128)
        return zc_bf_value_to_i128(c, field_val, is_signed,
                                   wide || !zc_target_is_32bit(c));
    if (wide && bit_width <= 32) {
        /* Narrow field in a wide container: the value promotes to
         * int, so hand back a plain 32-bit temp. */
        int t = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, t, field_val);
        field_val = t;
        c->expr.is_64 = 0;
    } else {
        c->expr.is_64 = wide ? 1 : 0;
    }
    return field_val;
}

int assign_member_bitfield(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                           ZeroCCASTNode *assign_node, ZeroCCASTNode *left_node,
                           int addr_temp, int right_temp, bool right_is_128,
                           bool right_is_64, bool right_unsigned,
                           bool right_is_float, const TypeInfo *right_ti) {
    unsigned right_bits = 0;
    if (assign_node->aux.op == TK_DIV_ASSIGN || assign_node->aux.op == TK_MOD_ASSIGN) {
        int rhs_unsigned = 0;
        right_bits = (unsigned)zero_cc_expr_int_info(c, arena, assign_node->right, &rhs_unsigned) * 8;
        ZeroCCASTNode *rhs = zero_cc_ast_get(arena, assign_node->right);
        TypeInfo *rhs_type = rhs ? ast_node_get_typeinfo(c, rhs) : NULL;
        if (rhs_type && !type_is_integer(rhs_type)) right_bits = 0;
        if (rhs && rhs->tag == NODE_MEMBER && (rhs->flags & NODE_MEMBER_IS_BITFIELD)) {
            unsigned bits = (rhs->aux.step >> 8) & 0xFF;
            if (bits > 32) right_bits = bits;
        }
    }
    return bf_update_member(c, left_node, addr_temp, assign_node->aux.op,
                            right_temp, right_is_128, right_is_64,
                            right_unsigned, right_bits, right_is_float,
                            right_ti, false);
}

/* The address was evaluated once by unary lowering. The compound RMW
 * already knows how to extract and store an ILP32 pair or packed window. */
int zc_bf_incdec_wide32(ZeroCCCompiler *c, ZeroCCASTNode *member, int addr,
                        bool increment, bool post) {
    int one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, one, 1);
    return bf_update_member(c, member, addr,
                            increment ? TK_ADD_ASSIGN : TK_SUB_ASSIGN,
                            one, false, false, false, 0, false, NULL, post);
}
