#include "zero_cc/isa/aarch32/armv6m_lower.h"

#include <assert.h>

enum { SP = 13, PC = 15 };

enum {
    AND, EOR, SUB, RSB, ADD, ADC, SBC, RSC,
    TST, TEQ, CMP, CMN, ORR, MOV, BIC, MVN
};

static void emit(Armv6mSequence *s, unsigned hw) {
    assert(s->count < sizeof(s->hw) / sizeof(s->hw[0]));
    s->hw[s->count++] = (uint16_t)hw;
}

/* Even the low-low form of this MOV does not change APSR. */
static void move(Armv6mSequence *s, unsigned d, unsigned m) {
    emit(s, 0x4600u | ((d & 8u) << 4) | (m << 3) | (d & 7u));
}

static void read_flags(Armv6mSequence *s, unsigned r) {
    emit(s, 0xF3EFu);
    emit(s, 0x8000u | (r << 8));
}

static void write_flags(Armv6mSequence *s, unsigned r) {
    emit(s, 0xF380u | r);
    emit(s, 0x8800u);
}

static void constant(Armv6mSequence *s, unsigned r, uint32_t v) {
    unsigned shift = 24;
    while (shift && !(v >> shift)) shift -= 8;
    emit(s, 0x2000u | (r << 8) | (v >> shift));
    while (shift) {
        shift -= 8;
        emit(s, (8u << 6) | (r << 3) | r); /* lsls r,r,#8 */
        unsigned byte = (v >> shift) & 255u;
        if (byte) emit(s, 0x3000u | (r << 8) | byte); /* adds r,#byte */
    }
}

static unsigned take_low(unsigned *reserved) {
    for (unsigned r = 0; r < 8; ++r) {
        if (*reserved & (1u << r)) continue;
        *reserved |= 1u << r;
        return r;
    }
    assert(0 && "three scratch registers cannot exhaust the low bank");
    return 0;
}

static void data_op(Armv6mSequence *s, unsigned op, unsigned x, unsigned y) {
    /* x = left and result; y = right. TST/TEQ may clobber x (a scratch). */
    static const uint16_t alu[16] = {
        [AND] = 0x4000, [EOR] = 0x4040, [ADC] = 0x4140, [SBC] = 0x4180,
        [TST] = 0x4200, [TEQ] = 0x4040, [CMP] = 0x4280, [CMN] = 0x42C0,
        [ORR] = 0x4300, [BIC] = 0x4380, [MVN] = 0x43C0
    };
    switch (op) {
    case ADD: emit(s, 0x1800u | (y << 6) | (x << 3) | x); break;
    case SUB: emit(s, 0x1A00u | (y << 6) | (x << 3) | x); break;
    case RSB: emit(s, 0x1A00u | (x << 6) | (y << 3) | x); break;
    case MOV: emit(s, (y << 3) | x); break; /* lsls x,y,#0: set N/Z only */
    default: emit(s, alu[op] | (y << 3) | x); break;
    }
}

/* Registers used as scratch are stacked without changing flags. In the
 * generic path SP/PC operands are deliberately declined: their value is
 * address-dependent or would observe our scratch frame. */
static bool lower_dp(Armv6mSequence *s, uint32_t w) {
    unsigned op = (w >> 21) & 15u, rn = (w >> 16) & 15u, rd = (w >> 12) & 15u;
    unsigned rm = w & 15u, sh = (w >> 7) & 31u, kind = (w >> 5) & 3u;
    bool set = (w >> 20) & 1u, imm = (w >> 25) & 1u;
    bool unary = op == MOV || op == MVN, cmp = op >= TST && op <= CMN;
    bool logical = op == AND || op == EOR || op == TST || op == TEQ || op >= ORR;
    unsigned rot = ((w >> 8) & 15u) * 2u;
    uint32_t v = w & 255u;
    if (imm && rot) v = (v >> rot) | (v << (32u - rot));
    if (unary && rn) return false;
    if (cmp && (!set || rd)) return false;
    if (!imm && (w & 0x10u)) return false; /* register-specified shift */

    if (!set && op == MOV && !imm && !sh && !kind && rd != PC && rm != PC) {
        move(s, rd, rm);
        return true;
    }
    if (!set && imm && (op == ADD || op == SUB) && rn == SP && rd == SP) {
        if (v > 508 || (v & 3u)) return false;
        emit(s, 0xB000u | (op == SUB ? 0x80u : 0) | (v >> 2));
        return true;
    }
    if (!set && imm && op == ADD && rn == SP && rd < 8 && v <= 1020 && !(v & 3u)) {
        emit(s, 0xA800u | (rd << 8) | (v >> 2));
        return true;
    }
    if (op == RSC || (!cmp && (rd == SP || rd == PC)) ||
        (!unary && (rn == SP || rn == PC)) || (!imm && (rm == SP || rm == PC))) return false;
    if (set && logical && imm && rot) return false; /* shifter carry */
    if (!imm && kind == 3) return false;           /* ROR and RRX */

    if (!set && op == ADD && !imm && !sh && !kind && (rd == rn || rd == rm)) {
        unsigned other = rd == rn ? rm : rn;
        emit(s, 0x4400u | ((rd & 8u) << 4) | (other << 3) | (rd & 7u));
        return true;
    }
    if (op == CMP && ((!imm && !sh && !kind) || (imm && v < 256u && rn < 8))) {
        if (imm) emit(s, 0x2800u | (rn << 8) | v);
        else if (rn < 8 && rm < 8) emit(s, 0x4280u | (rm << 3) | rn);
        else emit(s, 0x4500u | ((rn & 8u) << 4) | (rm << 3) | (rn & 7u));
        return true;
    }

    unsigned used = (cmp ? 0 : 1u << rd) | (unary ? 0 : 1u << rn) | (imm ? 0 : 1u << rm);
    unsigned mask = used;
    unsigned x = take_low(&mask), y = take_low(&mask), flags = take_low(&mask);
    mask &= ~used;
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    if (!unary) move(s, x, rn);
    if (imm) constant(s, y, v);
    else if (!sh && !kind) move(s, y, rm);
    else {
        move(s, y, rm);
        emit(s, (kind << 11) | (sh << 6) | (y << 3) | y);
    }
    /* Arithmetic ignores shifter carry. For logical flag-setting ops, a
     * shifted register contributes C and only the ALU op contributes N/Z. */
    if (set && (!logical || imm || (!sh && !kind))) write_flags(s, flags);
    if (op == ADC || op == SBC) {
        if (!set) write_flags(s, flags); /* incoming carry is an input */
    }
    data_op(s, op, x, y);
    if (!set) write_flags(s, flags);
    if (!cmp) move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

/* ARMv6-M does have a low-register 32-bit multiply. In contrast to
 * ARMv7's plain MUL it sets N/Z, so preserve incoming flags if needed. */
static bool lower_mul(Armv6mSequence *s, uint32_t w) {
    unsigned rd = (w >> 16) & 15u, rs = (w >> 8) & 15u, rm = w & 15u;
    bool set = (w >> 20) & 1u;
    if (rd == PC || rs == PC || rm == PC || rd == SP || rs == SP || rm == SP) return false;
    if (set && rd < 8 && rs < 8 && rm < 8 && (rd == rm || rd == rs)) {
        unsigned other = rd == rm ? rs : rm;
        emit(s, 0x4340u | (other << 3) | rd);
        return true;
    }
    unsigned used = (1u << rd) | (1u << rs) | (1u << rm), mask = used;
    unsigned x = take_low(&mask), y = take_low(&mask);
    unsigned flags = set ? 0 : take_low(&mask);
    mask &= ~used;
    emit(s, 0xB400u | mask);
    if (!set) read_flags(s, flags);
    move(s, x, rm);
    move(s, y, rs);
    emit(s, 0x4340u | (y << 3) | x);
    if (!set) write_flags(s, flags);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

static bool lower_move16(Armv6mSequence *s, uint32_t w) {
    unsigned rd = (w >> 12) & 15u;
    if (rd == SP || rd == PC) return false;
    unsigned used = 1u << rd, mask = used;
    unsigned x = take_low(&mask), flags = take_low(&mask);
    mask &= ~used;
    uint32_t value = ((w >> 4) & 0xF000u) | (w & 0xFFFu);
    bool top = (w & 0x00400000u) != 0;
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    if (top) {
        /* Keep the low half of Rd; add each top byte into zero bits. */
        move(s, x, rd);
        emit(s, 0xB280u | (x << 3) | x); /* uxth */
        emit(s, 0xB400u | (1u << flags));
        constant(s, flags, value << 16);
        emit(s, 0x4300u | (flags << 3) | x); /* orrs */
        emit(s, 0xBC00u | (1u << flags));
    } else constant(s, x, value);
    write_flags(s, flags);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

bool zc_armv6m_lower_alu(uint32_t w, Armv6mSequence *result) {
    Armv6mSequence s = {0};
    unsigned cond = w >> 28;
    result->count = 0;
    if (cond == 15u) return false;
    if (cond < 14u) emit(&s, 0); /* inverse condition, patched after lowering */
    bool ok = false;
    if ((w & 0x0FB00000u) == 0x03000000u) ok = lower_move16(&s, w);
    else if ((w & 0x0FE0F0F0u) == 0x00000090u) ok = lower_mul(&s, w);
    else if ((w & 0x0C000000u) == 0 && (w & 0x01900000u) != 0x01000000u)
        ok = lower_dp(&s, w);
    if (!ok) return false;
    if (cond < 14u) s.hw[0] = (uint16_t)(0xD000u | ((cond ^ 1u) << 8) | (s.count - 2u));
    *result = s;
    return true;
}
