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
    assert(0 && "the scratch registers cannot exhaust the low bank");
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

/* MLA Rd, Rm, Rs, Ra without S: no flag changes. */
static bool lower_mla(Armv6mSequence *s, uint32_t w) {
    unsigned rd = (w >> 16) & 15u, ra = (w >> 12) & 15u, rs = (w >> 8) & 15u, rm = w & 15u;
    if (rd == SP || rd == PC || ra == SP || ra == PC || rs == SP || rs == PC ||
        rm == SP || rm == PC) return false;
    unsigned used = (1u << rd) | (1u << ra) | (1u << rs) | (1u << rm), mask = used;
    unsigned x = take_low(&mask), y = take_low(&mask), flags = take_low(&mask);
    mask &= ~used;
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    move(s, x, rm);
    move(s, y, rs);
    emit(s, 0x4340u | (y << 3) | x); /* muls */
    move(s, y, ra);
    emit(s, 0x4400u | (y << 3) | x); /* add, flags untouched */
    write_flags(s, flags);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

/* MOV{S} Rd, Rm, <shift> Rs. Thumb shifts by a register the same way A32
 * does (bottom byte of Rs, carry kept for a zero amount). */
static bool lower_shift_reg(Armv6mSequence *s, uint32_t w) {
    static const uint16_t shift[4] = {0x4080, 0x40C0, 0x4100, 0x41C0};
    unsigned rd = (w >> 12) & 15u, rs = (w >> 8) & 15u, rm = w & 15u;
    bool set = (w >> 20) & 1u;
    if (rd == SP || rd == PC || rs == SP || rs == PC || rm == SP || rm == PC) return false;
    unsigned used = (1u << rd) | (1u << rs) | (1u << rm), mask = used;
    unsigned x = take_low(&mask), y = take_low(&mask), flags = take_low(&mask);
    mask &= ~used;
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    move(s, x, rm);
    move(s, y, rs);
    if (set) write_flags(s, flags); /* V and a zero-shift C pass through */
    emit(s, shift[(w >> 5) & 3u] | (y << 3) | x);
    if (!set) write_flags(s, flags);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

/* SXTH, SXTB, UXTH, UXTB without rotation. None of them touches flags. */
static bool lower_extend(Armv6mSequence *s, uint32_t w) {
    unsigned rd = (w >> 12) & 15u, rm = w & 15u;
    unsigned kind = (w >> 20) & 15u; /* A SXTB, B SXTH, E UXTB, F UXTH */
    unsigned op = kind == 0xAu ? 0xB240u : kind == 0xBu ? 0xB200u
                : kind == 0xEu ? 0xB2C0u : 0xB280u;
    if (rd == SP || rd == PC || rm == SP || rm == PC) return false;
    if (rd < 8 && rm < 8) {
        emit(s, op | (rm << 3) | rd);
        return true;
    }
    unsigned used = (1u << rd) | (1u << rm), mask = used;
    unsigned x = take_low(&mask);
    mask &= ~used;
    emit(s, 0xB400u | mask);
    move(s, x, rm);
    emit(s, op | (x << 3) | x);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
}

/* ADD Rd, SP, #v without S, for any Rd but SP and PC. */
static bool lower_sp_address(Armv6mSequence *s, unsigned rd, uint32_t v) {
    if (rd < 8 && v <= 1020 && !(v & 3u)) {
        emit(s, 0xA800u | (rd << 8) | (v >> 2));
        return true;
    }
    unsigned mask = 1u << rd;
    unsigned x = take_low(&mask);
    if (v <= 1016 && !(v & 3u)) { /* +4 undoes the scratch push */
        emit(s, 0xB400u | (1u << x));
        emit(s, 0xA800u | (x << 8) | ((v + 4u) >> 2));
        move(s, rd, x);
        emit(s, 0xBC00u | (1u << x));
        return true;
    }
    unsigned flags = take_low(&mask);
    mask = (1u << x) | (1u << flags);
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    constant(s, x, v + 8u);
    emit(s, 0x4400u | (SP << 3) | x); /* add x,sp */
    write_flags(s, flags);
    move(s, rd, x);
    emit(s, 0xBC00u | mask);
    return true;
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
    if (!imm && (w & 0x10u)) /* register-specified shift: MOV only */
        return op == MOV && !(w & 0x80u) && lower_shift_reg(s, w);

    if (!set && op == MOV && !imm && !sh && !kind && rd != PC && rm != PC) {
        move(s, rd, rm);
        return true;
    }
    /* mov sp, rn and mov rd, sp arrive as ADD #0. */
    if (!set && imm && !v && op == ADD && (rn == SP || rd == SP) && rd != PC && rn != PC) {
        move(s, rd, rn);
        return true;
    }
    if (!set && imm && (op == ADD || op == SUB) && rn == SP && rd == SP) {
        if (v > 4096 || (v & 3u)) return false;
        do { /* ADD/SUB SP reaches 508 per instruction */
            uint32_t step = v > 508 ? 508 : v;
            emit(s, 0xB000u | (op == SUB ? 0x80u : 0) | (step >> 2));
            v -= step;
        } while (v);
        return true;
    }
    if (!set && imm && op == ADD && rn == SP && rd != SP && rd != PC)
        return lower_sp_address(s, rd, v);
    if ((!cmp && (rd == SP || rd == PC)) ||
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
    if (op == ADC || op == SBC || op == RSC) {
        if (!set) write_flags(s, flags); /* incoming carry is an input */
    }
    if (op == RSC) { /* SBC with the operands exchanged */
        unsigned left = y;
        y = x;
        x = left;
        op = SBC;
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

static unsigned count_bits(unsigned m) {
    unsigned n = 0;
    for (; m; m &= m - 1) ++n;
    return n;
}

/* LDR(H/SH) and STR(H) that also work on a misaligned address, as a packed
 * member needs. An aligned one still makes the single access, so volatile
 * registers keep their width. `t` is a spare low register. */
static void access_any(Armv6mSequence *s, unsigned op, unsigned a, unsigned v,
                       unsigned t) {
    bool load = op == 0x6800u || op == 0x8800u || op == 0x5E00u;
    unsigned bytes = (op == 0x6800u || op == 0x6000u) ? 4 : 2;
    uint32_t direct = op == 0x5E00u ? 0x5E00u | (t << 6) : op;
    /* lsls t,a,#30 or #31: Z is set when the address is aligned. */
    emit(s, ((bytes == 4 ? 30u : 31u) << 6) | (a << 3) | t);
    size_t to_bytes = s->count;
    emit(s, 0); /* bne bytes */
    if (op == 0x5E00u) emit(s, 0x2000u | (t << 8)); /* LDRSH: register form */
    emit(s, direct | (a << 3) | v);
    size_t to_end = s->count;
    emit(s, 0); /* b done */
    s->hw[to_bytes] = (uint16_t)(0xD100u | (s->count - to_bytes - 2));
    if (load) {
        emit(s, 0x7800u | ((bytes - 1) << 6) | (a << 3) | v);
        if (op == 0x5E00u) emit(s, 0xB240u | (v << 3) | v); /* sxtb */
        for (unsigned i = bytes - 1; i-- > 0;) {
            emit(s, (8u << 6) | (v << 3) | v);          /* lsls v,#8 */
            emit(s, 0x7800u | (i << 6) | (a << 3) | t); /* ldrb */
            emit(s, 0x4300u | (t << 3) | v);            /* orrs */
        }
    } else {
        emit(s, 0x7000u | (a << 3) | v);
        for (unsigned i = 1; i < bytes; ++i) {
            emit(s, 0x0800u | ((8u * i) << 6) | (v << 3) | t); /* lsrs */
            emit(s, 0x7000u | (i << 6) | (a << 3) | t);        /* strb */
        }
    }
    s->hw[to_end] = (uint16_t)(0xE000u | (s->count - to_end - 2));
}

/* Single transfers. The address is built in a low scratch register and the
 * access uses [addr]; flags are saved because building it sets them. */
static bool lower_mem(Armv6mSequence *s, uint32_t w, bool any_address) {
    bool misc = (w & 0x0C000000u) == 0;
    bool pre = (w >> 24) & 1u, up = (w >> 23) & 1u, wb = (w >> 21) & 1u;
    bool load = (w >> 20) & 1u;
    unsigned rn = (w >> 16) & 15u, rt = (w >> 12) & 15u, rm = w & 15u;
    unsigned op, shift = 0;
    uint32_t offset = 0;
    bool reg, sign = false;
    if (misc) {
        unsigned sh = (w >> 5) & 3u;
        if (!sh || (!load && sh != 1)) return false; /* LDRD/STRD */
        reg = !((w >> 22) & 1u);
        if (reg && (w & 0xF00u)) return false;
        if (!reg) offset = ((w >> 4) & 0xF0u) | (w & 15u);
        sign = sh != 1;
        op = sh == 2 ? 0x5600u : sh == 3 ? 0x5E00u : load ? 0x8800u : 0x8000u;
    } else {
        reg = (w >> 25) & 1u;
        if (reg) {
            if (w & 0x70u) return false; /* only LSL #imm */
            shift = (w >> 7) & 31u;
        } else offset = w & 0xFFFu;
        op = (w >> 22) & 1u ? 0x7000u : 0x6000u;
        if (load) op |= 0x0800u;
    }
    bool writeback = !pre || wb;
    if (!pre && wb) return false; /* unprivileged forms */
    if (rt == SP || rt == PC || rn == PC || (reg && (rm == SP || rm == PC))) return false;
    if (writeback && (rn == SP || rn == rt || (reg && rn == rm))) return false;

    unsigned used = (1u << rt) | (1u << rn) | (reg ? 1u << rm : 0), mask = used;
    unsigned a = take_low(&mask), v = take_low(&mask);
    unsigned o = take_low(&mask), flags = take_low(&mask);
    bool split = any_address && op != 0x7000u && op != 0x7800u && op != 0x5600u;
    unsigned t = split ? take_low(&mask) : 0;
    mask &= ~used;
    emit(s, 0xB400u | mask);
    read_flags(s, flags);
    move(s, a, rn);
    if (rn == SP) { /* undo the scratch push above */
        emit(s, 0x2000u | (o << 8) | (4u * count_bits(mask)));
        emit(s, 0x4400u | (o << 3) | a);
    }
    if (reg) {
        move(s, o, rm);
        if (shift) emit(s, (shift << 6) | (o << 3) | o);
    } else constant(s, o, offset);
    unsigned indexed = up ? 0x4400u | (o << 3) | a        /* add a,o */
                          : 0x1A00u | (o << 6) | (a << 3) | a; /* subs */
    if (pre) emit(s, indexed);
    if (!load) move(s, v, rt);
    if (split) {
        access_any(s, op, a, v, t);
    } else if (sign) { /* LDRSB/LDRSH exist only with a register offset */
        unsigned z = pre ? o : flags;
        if (z == flags) emit(s, 0xB400u | (1u << flags));
        emit(s, 0x2000u | (z << 8));
        emit(s, op | (z << 6) | (a << 3) | v);
        if (z == flags) emit(s, 0xBC00u | (1u << flags));
    } else emit(s, op | (a << 3) | v);
    if (!pre) emit(s, indexed);
    write_flags(s, flags);
    if (writeback) move(s, rn, a);
    if (load) move(s, rt, v);
    emit(s, 0xBC00u | mask);
    return true;
}

/* PUSH (STMDB sp!) and POP (LDMIA sp!) for any list without SP or PC.
 * Nothing here sets flags, and nothing is kept below SP. */
static bool lower_stack(Armv6mSequence *s, uint32_t w) {
    bool load = (w >> 20) & 1u;
    unsigned list = w & 0xFFFFu, n = count_bits(list), low = list & 0xFFu;
    if (!list || (list & ((1u << SP) | (1u << PC)))) return false;
    if (!load && !(list & ~(0xFFu | (1u << 14)))) {
        emit(s, 0xB400u | low | (list & (1u << 14) ? 0x100u : 0));
        return true;
    }
    if (load && list == low) {
        emit(s, 0xBC00u | low);
        return true;
    }
    unsigned x = 0;
    while (x < 7 && !(low & (1u << x))) ++x; /* a listed register, else r7 */
    if (!low) x = 0;
    bool listed = (list >> x) & 1u;
    unsigned own = count_bits(list & ((1u << x) - 1u));
    if (!load) emit(s, 0xB080u | n); /* sub sp,#4n */
    emit(s, 0xB400u | (1u << x));
    /* x is listed: store it before it is used as the carrier. */
    if (!load && listed) emit(s, 0x9000u | (x << 8) | (1u + own));
    unsigned slot = 1;
    for (unsigned r = 0; r < 15; ++r) {
        if (!(list & (1u << r))) continue;
        if (r != x) {
            if (load) {
                emit(s, 0x9800u | (x << 8) | slot);
                move(s, r, x);
            } else {
                move(s, x, r);
                emit(s, 0x9000u | (x << 8) | slot);
            }
        }
        ++slot;
    }
    if (load && listed) {
        emit(s, 0x9800u | (x << 8) | (1u + own));
        emit(s, 0xB000u | (n + 1u)); /* drop the saved x and the list */
    } else {
        emit(s, 0xBC00u | (1u << x));
        if (load) emit(s, 0xB000u | n);
    }
    return true;
}

bool zc_armv6m_lower(uint32_t w, bool any_address, Armv6mSequence *result) {
    Armv6mSequence s = {0};
    unsigned cond = w >> 28;
    result->count = 0;
    if (w == 0xF57FF05Fu) { /* DMB SY */
        emit(&s, 0xF3BFu);
        emit(&s, 0x8F5Fu);
        *result = s;
        return true;
    }
    if (cond == 15u) return false;
    if (cond < 14u) emit(&s, 0); /* inverse condition, patched after lowering */
    bool ok = false;
    unsigned flag_reg = (w >> 12) & 15u;
    if ((w & 0x0FFF0FFFu) == 0x010F0000u && flag_reg != SP && flag_reg != PC) {
        read_flags(&s, flag_reg); /* MRS Rd, CPSR: only APSR exists here */
        ok = true;
    } else if ((w & 0x0FFFFFF0u) == 0x0128F000u && (w & 15u) != SP && (w & 15u) != PC) {
        write_flags(&s, w & 15u); /* MSR CPSR_f, Rm */
        ok = true;
    } else if ((w & 0x0FB00000u) == 0x03000000u) ok = lower_move16(&s, w);
    else if ((w & 0x0FE0F0F0u) == 0x00000090u) ok = lower_mul(&s, w);
    else if ((w & 0x0FF000F0u) == 0x00200090u) ok = lower_mla(&s, w);
    else if ((w & 0x0F8F03F0u) == 0x068F0070u && ((w >> 20) & 15u) >= 0xAu &&
             (((w >> 20) & 15u) & 2u) && !(w & 0x00000C00u))
        ok = lower_extend(&s, w);
    else if ((w & 0x0FFF0FFFu) == 0x052D0004u || (w & 0x0FFF0FFFu) == 0x049D0004u)
        /* STR rt,[sp,#-4]! and LDR rt,[sp],#4 are one-register push/pop. */
        ok = lower_stack(&s, ((w & 0x00100000u) ? 0x08BD0000u : 0x092D0000u) |
                             (1u << ((w >> 12) & 15u)));
    else if ((w & 0x0FFF0000u) == 0x092D0000u || (w & 0x0FFF0000u) == 0x08BD0000u)
        ok = lower_stack(&s, w);
    else if ((w & 0x0C000000u) == 0x04000000u ||
             (w & 0x0E000090u) == 0x00000090u)
        ok = lower_mem(&s, w, any_address);
    else if ((w & 0x0C000000u) == 0 && (w & 0x01900000u) != 0x01000000u)
        ok = lower_dp(&s, w);
    else if ((w & 0x0FFFFFD0u) == 0x012FFF10u && (w & 15u) != PC) {
        /* BX, BLX register. BLX LR is fine: LR is read before it is set. */
        emit(&s, ((w & 0x20u) ? 0x4780u : 0x4700u) | ((w & 15u) << 3));
        ok = (w & 15u) != SP;
    }
    if (!ok) return false;
    if (cond < 14u) s.hw[0] = (uint16_t)(0xD000u | ((cond ^ 1u) << 8) | (s.count - 2u));
    *result = s;
    return true;
}

bool zc_armv6m_branch_slot(unsigned cond, int32_t offset, Armv6mSequence *result) {
    result->count = 0;
    if (cond > 14u || (offset & 1)) return false;
    /* BL sits after the inverse B<cc>; its PC is its own address + 4. */
    int64_t rel = (int64_t)offset - (cond < 14u ? 2 : 0) - 4;
    if (rel < -(INT64_C(1) << 24) || rel > (INT64_C(1) << 24) - 2) return false;
    uint32_t u = (uint32_t)rel;
    uint32_t sg = (u >> 24) & 1u, i1 = (u >> 23) & 1u, i2 = (u >> 22) & 1u;
    Armv6mSequence s = {0};
    if (cond < 14u) emit(&s, 0xD000u | ((cond ^ 1u) << 8) | 1u);
    emit(&s, 0xF000u | (sg << 10) | ((u >> 12) & 0x3FFu));
    emit(&s, 0xD000u | (((i1 ^ sg) ^ 1u) << 13) | (((i2 ^ sg) ^ 1u) << 11) |
             ((u >> 1) & 0x7FFu));
    *result = s;
    return true;
}
