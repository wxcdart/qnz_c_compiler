/* vec_ops.c: scalar-to-vector opcode tables and splat-constant helpers for the auto-vectorizer, split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"

int get_rvv_op(int scalar_op) {
    switch (scalar_op) {
        case OP_ADD:  case OP_FADD: return OP_RVV_VADD;
        case OP_SUB:  case OP_FSUB: return OP_RVV_VSUB;
        case OP_MUL:  case OP_FMUL: return OP_RVV_VMUL;
        case OP_DIV:  case OP_FDIV: return OP_RVV_VDIV;
        case OP_AND:  return OP_RVV_VAND;
        case OP_OR:   return OP_RVV_VOR;
        case OP_XOR:  return OP_RVV_VXOR;
        default:      return scalar_op;
    }
}

int get_sve_op(int scalar_op) {
    switch (scalar_op) {
        case OP_ADD:  case OP_FADD: return OP_SVE_ADD;
        case OP_SUB:  case OP_FSUB: return OP_SVE_SUB;
        case OP_MUL:  case OP_FMUL: return OP_SVE_MUL;
        case OP_DIV:  case OP_FDIV: return OP_SVE_DIV;
        case OP_AND:  return OP_SVE_AND;
        case OP_OR:   return OP_SVE_ORR;
        case OP_XOR:  return OP_SVE_EOR;
        default:      return scalar_op;
    }
}

/**
 * Get vector operation for scalar operation
 */
int get_vec_op(int scalar_op, bool is_double, bool is_int32, bool is_int16, bool is_int8, bool is_256, bool is_512) {
    if (is_512) {
        if (is_double) {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V512_ADDPD;
                case OP_SUB:
                case OP_FSUB: return OP_V512_SUBPD;
                case OP_MUL:
                case OP_FMUL: return OP_V512_MULPD;
                case OP_DIV:
                case OP_FDIV: return OP_V512_DIVPD;
                case OP_AND:  return OP_V512_ANDPS;
                case OP_OR:   return OP_V512_VORPS;
                case OP_XOR:  return OP_V512_VXORPS;
                default:      return scalar_op;
            }
        } else if (is_int32) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V512_PADDD;
                case OP_SUB:  return OP_V512_PSUBD;
                case OP_MUL:  return OP_V512_PMULLD;
                case OP_AND:  return OP_V512_PANDD;
                case OP_OR:   return OP_V512_PORD;
                case OP_XOR:  return OP_V512_PXORD;
                default:      return scalar_op;
            }
        } else {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V512_ADDPS;
                case OP_SUB:
                case OP_FSUB: return OP_V512_SUBPS;
                case OP_MUL:
                case OP_FMUL: return OP_V512_MULPS;
                case OP_DIV:
                case OP_FDIV: return OP_V512_DIVPS;
                case OP_AND:  return OP_V512_ANDPS;
                case OP_OR:   return OP_V512_VORPS;
                case OP_XOR:  return OP_V512_VXORPS;
                default:      return scalar_op;
            }
        }
    }
    if (is_256) {
        if (is_double) {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V256_ADDPD;
                case OP_SUB:
                case OP_FSUB: return OP_V256_SUBPD;
                case OP_MUL:
                case OP_FMUL: return OP_V256_MULPD;
                case OP_DIV:
                case OP_FDIV: return OP_V256_DIVPD;
                case OP_AND:  return OP_V256_ANDPS;
                case OP_OR:   return OP_VORPS;
                case OP_XOR:  return OP_VXORPS;
                default:      return scalar_op;
            }
        } else if (is_int32) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDD;
                case OP_SUB:  return OP_V256_PSUBD;
                case OP_MUL:  return OP_V256_PMULLD;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else if (is_int16) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDW;
                case OP_SUB:  return OP_V256_PSUBW;
                case OP_MUL:  return OP_V256_PMULLW;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else if (is_int8) {
            switch (scalar_op) {
                case OP_ADD:  return OP_V256_PADDB;
                case OP_SUB:  return OP_V256_PSUBB;
                case OP_AND:  return OP_V256_PAND;
                case OP_OR:   return OP_V256_POR;
                case OP_XOR:  return OP_V256_PXOR;
                default:      return scalar_op;
            }
        } else {
            switch (scalar_op) {
                case OP_ADD:
                case OP_FADD: return OP_V256_ADDPS;
                case OP_SUB:
                case OP_FSUB: return OP_V256_SUBPS;
                case OP_MUL:
                case OP_FMUL: return OP_V256_MULPS;
                case OP_DIV:
                case OP_FDIV: return OP_V256_DIVPS;
                case OP_AND:  return OP_V256_ANDPS;
                case OP_OR:   return OP_VORPS;
                case OP_XOR:  return OP_VXORPS;
                default:      return scalar_op;
            }
        }
    }
    if (is_double) {
        switch (scalar_op) {
            case OP_ADD:
            case OP_FADD: return OP_VADDPD;
            case OP_SUB:
            case OP_FSUB: return OP_VSUBPD;
            case OP_MUL:
            case OP_FMUL: return OP_VMULPD;
            case OP_DIV:
            case OP_FDIV: return OP_VDIVPD;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int8) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDB;
            case OP_SUB:  return OP_VPSUBB;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int16) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDW;
            case OP_SUB:  return OP_VPSUBW;
            case OP_MUL:  return OP_VPMULLW;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else if (is_int32) {
        switch (scalar_op) {
            case OP_ADD:  return OP_VPADDD;
            case OP_SUB:  return OP_VPSUBD;
            case OP_MUL:  return OP_VPMULLD;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    } else {
        switch (scalar_op) {
            case OP_ADD:
            case OP_FADD: return OP_VADDPS;
            case OP_SUB:
            case OP_FSUB: return OP_VSUBPS;
            case OP_MUL:
            case OP_FMUL: return OP_VMULPS;
            case OP_DIV:
            case OP_FDIV: return OP_VDIVPS;
            case OP_AND:  return OP_VANDPS;
            case OP_OR:   return OP_VORPS;
            case OP_XOR:  return OP_VXORPS;
            default:      return scalar_op;
        }
    }
}


/* Find the in-body constant definitions (MOV_IMM / FMOV_IMM) that feed a
 * vectorizable arithmetic op and must be splatted into a vector. Fills defs[]
 * with IR indices. Returns the count, or -1 when a constant cannot be splatted
 * for this loop's element type (the loop is then left scalar). */
int collect_splat_defs(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                              int start, int end, int *defs) {
    int n = 0;
    bool saved = g_allow_const_splat;
    g_allow_const_splat = true;
    int result = 0;
    int span = end - start + 1;
    if (span <= 0) { g_allow_const_splat = saved; return 0; }
    uint8_t *sk = (uint8_t *)calloc((size_t)span, 1);
    if (!sk) { g_allow_const_splat = saved; return -1; }
    mark_snan_fixup_ranges(c, start, end, sk);
    for (int i = start; i <= end && result == 0; i++) {
        if (sk[i - start]) continue;
        Instr *ar = ir_get(c, i);
        if (!ar || ar->op == OP_NOP || ar->op == OP_DEAD || !is_vec_arith(ar)) continue;
        uint32_t srcs[2] = {ar->temp_src1, ar->temp_src2};
        bool is_const[2] = {false, false};
        int cdef[2] = {-1, -1};
        for (int q = 0; q < 2; q++) {
            if (srcs[q] == TEMP_NONE) { result = 0; break; }
            for (int k = i - 1; k >= start; k--) {
                if (sk[k - start]) continue;
                const Instr *d = ir_get(c, k);
                if (!d || d->op == OP_NOP || d->op == OP_DEAD) continue;
                if (instr_writes_temp(d, srcs[q])) {
                    if (d->op == OP_MOV_IMM || d->op == OP_FMOV_IMM) { is_const[q] = true; cdef[q] = k; }
                    break;
                }
            }
        }
        if (!is_const[0] && !is_const[1]) continue;
        /* Only arithmetic whose operands are all vector-chain values counts (this
         * excludes address math on the induction variable). */
        if (!value_is_vec_chain(c, start, i, sk, srcs[0], 0) ||
            !value_is_vec_chain(c, start, i, sk, srcs[1], 0)) continue;
        for (int q = 0; q < 2; q++) {
            if (!is_const[q]) continue;
            const Instr *d = ir_get(c, cdef[q]);
            if (d->op == OP_FMOV_IMM) {
                size_t off = (size_t)d->imm64;
                if (vinfo->is_int32 || vinfo->is_int16 || vinfo->is_int8 || off + 8 > c->rodata_section.length) { result = -1; break; }
                double v; memcpy(&v, c->rodata_section.data + off, sizeof v);
                if (!vinfo->is_double && (double)(float)v != v) { result = -1; break; }
            } else {
                int64_t v = d->imm64 ? d->imm64 : d->imm;
                if (!vinfo->is_int32 || vinfo->is_int16 || vinfo->is_int8 || v < INT32_MIN || v > INT32_MAX) { result = -1; break; }
            }
            bool dup = false;
            for (int z = 0; z < n; z++) if (defs[z] == cdef[q]) dup = true;
            if (dup) continue;
            if (n >= VEC_MAX_SPLATS) { result = -1; break; }
            defs[n++] = cdef[q];
        }
    }
    free(sk);
    g_allow_const_splat = saved;
    return result < 0 ? -1 : n;
}

/* Append a splat constant of `bytes` (16, 32 or 64) to rodata; returns its offset. */
size_t splat_rodata(ZeroCCCompiler *c, const VectorizationInfo *vinfo, const Instr *d, int bytes) {
    uint8_t b[64];
    uint8_t e[8];
    int esz;
    if (d->op == OP_FMOV_IMM) {
        double v; memcpy(&v, c->rodata_section.data + (size_t)d->imm64, sizeof v);
        if (vinfo->is_double) { memcpy(e, &v, 8); esz = 8; }
        else { float f = (float)v; memcpy(e, &f, 4); esz = 4; }
    } else {
        int32_t v = (int32_t)(d->imm64 ? d->imm64 : d->imm);
        memcpy(e, &v, 4); esz = 4;
    }
    for (int k = 0; k + esz <= bytes; k += esz) memcpy(b + k, e, (size_t)esz);
    size_t pad = (16 - (c->rodata_section.length % 16)) % 16;
    if (pad) { uint8_t z[16] = {0}; zero_cc_buf_put_bytes(&c->rodata_section, z, pad); }
    size_t off = c->rodata_section.length;
    zero_cc_buf_put_bytes(&c->rodata_section, b, (size_t)bytes);
    return off;
}
