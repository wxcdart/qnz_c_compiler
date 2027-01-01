#ifndef ZERO_CC_ISA_AARCH32_SOFT_FLOAT_OPS_H
#define ZERO_CC_ISA_AARCH32_SOFT_FLOAT_OPS_H

#include <stdint.h>

/* Decode the A32 VFP words used by ZeroCC before Thumb translation. Wide
 * operands are in s-word units: dN starts at word 2*N. */
enum A32SoftKind {
    A32SF_NOT_FP, A32SF_UNSUPPORTED, A32SF_LOAD, A32SF_STORE,
    A32SF_SAVE_D15, A32SF_RESTORE_D15, A32SF_FROM_CORE, A32SF_TO_CORE,
    A32SF_COPY, A32SF_NEG, A32SF_ABS, A32SF_ADD, A32SF_SUB, A32SF_MUL, A32SF_DIV,
    A32SF_CMP, A32SF_SET_NZCV, A32SF_F2D, A32SF_D2F,
    A32SF_I2D, A32SF_I2F, A32SF_D2I, A32SF_F2I
};

typedef struct {
    enum A32SoftKind kind;
    unsigned dst, lhs, rhs, core, words;
    int offset;
    unsigned uns;   /* unsigned integer side of a conversion */
} A32SoftOp;

/* A64 does not use these word formats. In A32 the D/M/N bit is bit 0
 * of an s register, but bit 4 of a d register. */
static inline unsigned a32sf_word(unsigned field, unsigned extra, unsigned words) {
    return words == 2 ? (field + 16 * extra) * 2 : field * 2 + extra;
}

static inline A32SoftOp a32sf_decode(uint32_t w) {
    A32SoftOp op = {0};
    unsigned group = (w >> 24) & 15u;
    if (group < 0xCu || group > 0xEu || ((w >> 9) & 7u) != 5u) return op;
    op.kind = A32SF_UNSUPPORTED;
    if ((w >> 28) != 14u) return op;
    unsigned d = (w >> 12) & 15u, n = (w >> 16) & 15u, m = w & 15u;
    unsigned d_hi = (w >> 22) & 1u, n_hi = (w >> 7) & 1u, m_hi = (w >> 5) & 1u;
    op.words = 1u + ((w >> 8) & 1u);
    op.dst = a32sf_word(d, d_hi, op.words);
    op.lhs = a32sf_word(n, n_hi, op.words);
    op.rhs = a32sf_word(m, m_hi, op.words);
    if (w == 0xED2DFB02u) op.kind = A32SF_SAVE_D15;
    else if (w == 0xECBDFB02u) op.kind = A32SF_RESTORE_D15;
    else if ((w & 0x0F200E00u) == 0x0D000A00u) {
        op.kind = w & (1u << 20) ? A32SF_LOAD : A32SF_STORE;
        op.core = n;
        op.offset = (w & (1u << 23) ? 4 : -4) * (int)(w & 255u);
    } else if (w == 0xEEF1FA10u) op.kind = A32SF_SET_NZCV;
    else if ((w & 0x0FE00F7Fu) == 0x0E000A10u) {
        op.kind = w & (1u << 20) ? A32SF_TO_CORE : A32SF_FROM_CORE;
        op.dst = a32sf_word(n, n_hi, 1);
        op.core = d;
    } else {
        switch (w & 0x0FB00E50u) {
        case 0x0E300A00u: op.kind = A32SF_ADD; break;
        case 0x0E300A40u: op.kind = A32SF_SUB; break;
        case 0x0E200A00u: op.kind = A32SF_MUL; break;
        case 0x0E800A00u: op.kind = A32SF_DIV; break;
        default: break;
        }
        switch (w & 0x0FBF0FD0u) {
        case 0x0EB00A40u: case 0x0EB00B40u: op.kind = A32SF_COPY; break;
        case 0x0EB10A40u: case 0x0EB10B40u: op.kind = A32SF_NEG; break;
        case 0x0EB00AC0u: case 0x0EB00BC0u: op.kind = A32SF_ABS; break;
        case 0x0EB40A40u: case 0x0EB40B40u: op.kind = A32SF_CMP; break;
        case 0x0EB70AC0u: op.kind = A32SF_F2D; op.dst = a32sf_word(d, d_hi, 2); break;
        case 0x0EB70BC0u: op.kind = A32SF_D2F; op.dst = a32sf_word(d, d_hi, 1); break;
        case 0x0EB80AC0u: case 0x0EB80A40u: op.kind = A32SF_I2F; op.uns = !(w & 0x80u); break;
        case 0x0EB80BC0u: case 0x0EB80B40u: op.kind = A32SF_I2D; op.uns = !(w & 0x80u);
            op.rhs = a32sf_word(m, m_hi, 1); break;
        case 0x0EBD0AC0u: case 0x0EBC0AC0u: op.kind = A32SF_F2I; op.uns = !(w & 0x10000u);
            op.dst = a32sf_word(d, d_hi, 1); break;
        case 0x0EBD0BC0u: case 0x0EBC0BC0u: op.kind = A32SF_D2I; op.uns = !(w & 0x10000u);
            op.dst = a32sf_word(d, d_hi, 1); break;
        default: break;
        }
    }
    return op;
}

#endif
