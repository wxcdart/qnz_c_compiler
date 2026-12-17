/* vec_ops.c: scalar-to-vector opcode tables and splat-constant helpers for the auto-vectorizer, split out of opt_vectorize.c */
#include "zero_cc/simd/vectorize/opt_vectorize_internal.h"

int get_rvv_op(int scalar_op) {
    switch (scalar_op) {
        case OP_ADD:  case OP_FADD: return OP_RVV_VADD;
        case OP_SUB:  case OP_FSUB: return OP_RVV_VSUB;
        case OP_MUL:  case OP_FMUL: return OP_RVV_VMUL;
        case OP_DIV:  case OP_FDIV: return OP_RVV_VDIV;
        case OP_MOD:  return OP_RVV_VREM;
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
 * vectorizable arithmetic op, a store value (Sprint 616 store-constant
 * loops), or a diamond compare operand, and must be splatted into a
 * vector. Fills defs[] with IR indices. Returns the count, or -1 when a
 * constant cannot be splatted for this loop's element type (the loop is
 * then left scalar). */
int collect_splat_defs(ZeroCCCompiler *c, const VectorizationInfo *vinfo,
                              int start, int end, int *defs) {
    int n = 0;
    VecChainCtx vc = { .allow_const_splat = true, .allow_divmod = true };
    int result = 0;
    int span = end - start + 1;
    if (span <= 0) return 0;
    uint8_t *sk = (uint8_t *)calloc((size_t)span, 1);
    if (!sk) return -1;
    mark_snan_fixup_ranges(c, start, end, sk);
    for (int i = start; i <= end && result == 0; i++) {
        if (sk[i - start]) continue;
        Instr *ar = ir_get(c, i);
        if (!ar || ar->op == OP_NOP || ar->op == OP_DEAD) continue;
        bool is_store = (ar->op == OP_STORE_BYTE || ar->op == OP_STORE_16 ||
                         ar->op == OP_STORE_32 || ar->op == OP_FSTORE ||
                         ar->op == OP_VSTORESS || ar->op == OP_VSTORESD);
        if (!is_vec_arith(ar) && !is_store && ar->op != OP_CMP) continue;
        int nsrc = is_store ? 1 : 2;
        uint32_t srcs[2];
        if (is_store) {
            bool int_st = (ar->op == OP_STORE_BYTE || ar->op == OP_STORE_16 ||
                           ar->op == OP_STORE_32);
            srcs[0] = int_st ? ar->temp_src1 : ar->temp_src2;
            srcs[1] = TEMP_NONE;
        } else {
            srcs[0] = ar->temp_src1;
            srcs[1] = ar->temp_src2;
        }
        bool is_const[2] = {false, false};
        int cdef[2] = {-1, -1};
        for (int q = 0; q < nsrc; q++) {
            /* Trace the operand through copies/extends to its constant
             * definition, if any (the transform forwards the splat map
             * through the same copies). */
            uint32_t t = srcs[q];
            int pos = i;
            for (int depth = 0; depth < 8 && t != TEMP_NONE; depth++) {
                int def = -1;
                /* Sprint 646: the constant definition may sit before
                 * the loop (LICM-hoisted); search the preheader too,
                 * bounded like resolve_const_at. */
                int limit = start > 512 ? start - 512 : 0;
                for (int k = pos - 1; k >= limit; k--) {
                    if (k >= start && sk[k - start]) continue;
                    const Instr *d = ir_get(c, k);
                    if (!d || d->op == OP_NOP || d->op == OP_DEAD) continue;
                    if (instr_writes_temp(d, t)) { def = k; break; }
                }
                if (def < 0) break;
                const Instr *d = ir_get(c, def);
                if (d->op == OP_MOV_IMM || d->op == OP_FMOV_IMM) {
                    is_const[q] = true; cdef[q] = def;
                    break;
                }
                if (d->op == OP_MOV_REG || d->op == OP_FMOV ||
                    d->op == OP_CVTSS2SD || d->op == OP_CVTSD2SS ||
                    d->op == OP_SEXT8 || d->op == OP_SEXT16 || d->op == OP_SEXT32 ||
                    d->op == OP_ZEXT8 || d->op == OP_ZEXT16 || d->op == OP_ZEXT32) {
                    t = d->temp_src1;
                    pos = def;
                    continue;
                }
                break;
            }
        }
        if (!is_const[0] && !is_const[1]) continue;
        /* Only consumers whose operands are all vector-chain values count
         * (this excludes address math on the induction variable and the
         * loop test compare, whose counter operand is not a chain).
         * Sprint 671: an arithmetic/compare consumer must also be
         * load-fed. A constant-by-constant operation is invariant
         * scalar math -- the row term `3 * 256` of a constant-cloned
         * `a[i][j]` reduction -- and splatting both operands let the
         * transform vectorize it, so the scalar row offset feeding
         * the address was never written. A store consumer may still
         * be a pure constant fill (Sprint 616). */
        vc.saw_load = false;
        bool chains = value_is_vec_chain(c, start, i, sk, srcs[0], 0, &vc);
        if (chains && nsrc == 2)
            chains = value_is_vec_chain(c, start, i, sk, srcs[1], 0, &vc);
        if (!chains) continue;
        if (!is_store && !vc.saw_load) continue;
        for (int q = 0; q < 2; q++) {
            if (!is_const[q]) continue;
            const Instr *d = ir_get(c, cdef[q]);
            if (d->op == OP_FMOV_IMM) {
                size_t off = (size_t)d->imm64;
                if (vinfo->is_int32 || vinfo->is_int16 || vinfo->is_int8 || off + 8 > c->out.rodata_section.length) { result = -1; break; }
                double v; memcpy(&v, c->out.rodata_section.data + off, sizeof v);
                if (!vinfo->is_double && (double)(float)v != v) { result = -1; break; }
            } else {
                /* Sprint 616: narrow integer splats repeat the low
                 * 1/2 bytes, exact for the truncating store and for
                 * lane arithmetic modulo 2^8 / 2^16. */
                int64_t v = d->imm64 ? d->imm64 : d->imm;
                if ((!vinfo->is_int32 && !vinfo->is_int16 && !vinfo->is_int8) ||
                    v < INT32_MIN || v > (int64_t)UINT32_MAX) { result = -1; break; } /* Sprint 657: lane bits exact up to UINT32_MAX */
            }
            bool dup = false;
            for (int z = 0; z < n; z++) if (defs[z] == cdef[q]) dup = true;
            if (dup) continue;
            if (n >= VEC_MAX_SPLATS) { result = -1; break; }
            defs[n++] = cdef[q];
        }
    }
    free(sk);
    return result < 0 ? -1 : n;
}

/* Append a splat constant of `bytes` (16, 32 or 64) to rodata; returns its offset. */
size_t splat_rodata(ZeroCCCompiler *c, const VectorizationInfo *vinfo, const Instr *d, int bytes) {
    uint8_t b[64];
    uint8_t e[8];
    int esz;
    if (d->op == OP_FMOV_IMM) {
        double v; memcpy(&v, c->out.rodata_section.data + (size_t)d->imm64, sizeof v);
        if (vinfo->is_double) { memcpy(e, &v, 8); esz = 8; }
        else { float f = (float)v; memcpy(e, &f, 4); esz = 4; }
    } else {
        int32_t v = (int32_t)(d->imm64 ? d->imm64 : d->imm);
        esz = vinfo->is_int8 ? 1 : vinfo->is_int16 ? 2 : 4;
        memcpy(e, &v, (size_t)esz);
    }
    for (int k = 0; k + esz <= bytes; k += esz) memcpy(b + k, e, (size_t)esz);
    size_t pad = (16 - (c->out.rodata_section.length % 16)) % 16;
    if (pad) { uint8_t z[16] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z, pad); }
    size_t off = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, b, (size_t)bytes);
    return off;
}

/* Sprint 657: Granlund-Montgomery unsigned magic division parameters
 * for a non-power-of-two divisor ad > 1: q = mulhu(n, magic) >> shift,
 * or with add set, q = (((n - mulhu(n, magic)) >> 1) + mulhu) >>
 * (shift - 1). Verified against scalar division over boundary and
 * random dividends/divisors. */
static void vec_magic_params(uint32_t ad, uint32_t *magic, int *shift, int *add) {
    int l = 32 - __builtin_clz(ad - 1); /* ceil(log2(ad)) */
    unsigned __int128 num = (unsigned __int128)1 << (32 + l);
    uint64_t m = (uint64_t)((num + ad - 1) / ad);
    *add = 0;
    if (m > 0xFFFFFFFFull) { m -= 0x100000000ull; *add = 1; }
    *magic = (uint32_t)m;
    *shift = l;
}

/* Sprint 657: materialize synthetic div/mod splats before the loop
 * (mask / magic / divisor), keyed by divisor scalar temp + width. */
void vec_collect_divmod_splats(ZeroCCCompiler *c, VectorizationInfo *vinfo,
                               int *start_idx, int *end_idx, int *splat_def, int splat_n,
                               bool is_256, bool is_512,
                               int *mask_temp, uint32_t *mask_val, int *mask_vec, int *mask_n,
                               int *magic_temp, int *magic_width, uint32_t *magic_val,
                               int *magic_vec, int *magic_n,
                               int *divs_temp, int *divs_width, uint32_t *divs_val,
                               int *divs_vec, int *divs_n, bool *need_zero_vec) {
    if (vinfo->is_scalable) return;
    for (int i = (*start_idx); i <= (*end_idx); i++) {
        const Instr *dptr = ir_get(c, i);
        if (!dptr || (dptr->op != OP_DIV && dptr->op != OP_MOD)) continue;
        Instr dcopy = *dptr; /* inserts below may realloc the IR array */
        const Instr *d = &dcopy;
        int64_t cv = 0;
        if (!resolve_const(c, i, d->temp_src2, &cv)) continue;
        uint32_t d32 = (uint32_t)cv;
        if (d->op == OP_MOD && d32 == 1) *need_zero_vec = true;
        /* want[k]: 0 = mask, 1 = magic, 2 = divisor; value = splat bits */
        int want_kind[2];
        uint32_t want_val[2];
        int want_n = 0;
        if (d->op == OP_MOD && d->width == 12 && d32 >= 2 && (d32 & (d32 - 1)) == 0) {
            want_kind[want_n] = 0; want_val[want_n++] = d32 - 1;
        } else if (d32 > 1 && (d->width == 4 || d->width == 12)) {
            bool uns = (d->width == 12);
            uint32_t ad = uns ? d32 : (d32 & 0x80000000u) ? (uint32_t)(0u - d32) : d32;
            if (!uns) *need_zero_vec = true;
            if (ad > 1 && (ad & (ad - 1)) != 0) {
                uint32_t magic; int shift, add;
                vec_magic_params(ad, &magic, &shift, &add);
                want_kind[want_n] = 1; want_val[want_n++] = magic;
            }
            if (d->op == OP_MOD) {
                want_kind[want_n] = 2; want_val[want_n++] = d32;
            }
        }
        int inserted = 0;
        for (int w = 0; w < want_n; w++) {
            int *temps = want_kind[w] == 0 ? mask_temp : want_kind[w] == 1 ? magic_temp : divs_temp;
            int *widths = want_kind[w] == 0 ? NULL : want_kind[w] == 1 ? magic_width : divs_width;
            uint32_t *vals = want_kind[w] == 0 ? mask_val : want_kind[w] == 1 ? magic_val : divs_val;
            int *vecs = want_kind[w] == 0 ? mask_vec : want_kind[w] == 1 ? magic_vec : divs_vec;
            int *np = want_kind[w] == 0 ? mask_n : want_kind[w] == 1 ? magic_n : divs_n;
            bool dup = false;
            for (int z = 0; z < *np; z++)
                if (temps[z] == (int)d->temp_src2 && vals[z] == d32 &&
                    (!widths || widths[z] == d->width)) dup = true;
            if (dup || *np >= VEC_MAX_SPLATS) continue;
            Instr fake = *d;
            fake.op = OP_MOV_IMM;
            fake.imm = (int16_t)(int32_t)want_val[w];
            fake.imm64 = (int64_t)(int32_t)want_val[w];
            size_t off = splat_rodata(c, vinfo, &fake, is_512 ? 64 : (is_256 ? 32 : 16));
            int addr_t = zc_alloc_temp(c);
            int vec_t = zc_alloc_temp(c);
            temps[*np] = (int)d->temp_src2;
            vals[*np] = d32;
            if (widths) widths[*np] = d->width;
            vecs[*np] = vec_t;
            (*np)++;
            Instr lea = {.op = OP_LEA_RIP, .temp_dest = (uint32_t)addr_t, .temp_src1 = TEMP_NONE,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = (int64_t)off, .label_idx = 0};
            Instr vld = {.op = is_512 ? OP_V512_LOAD : (is_256 ? OP_V256_LOAD : OP_VLOAD), .temp_dest = (uint32_t)vec_t, .temp_src1 = (uint32_t)addr_t,
                         .temp_src2 = TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                         .imm = 0, .imm64 = 0, .label_idx = 0};
            ir_insert_at(c, (size_t)(*start_idx), vld);
            ir_insert_at(c, (size_t)(*start_idx), lea);
            (*start_idx) += 2;
            (*end_idx) += 2;
            inserted += 2;
            for (int z2 = 0; z2 < splat_n; z2++) if (splat_def[z2] >= (*start_idx) - 2) splat_def[z2] += 2;
            if (vinfo->inc_instr_idx >= (*start_idx) - 2) vinfo->inc_instr_idx += 2;
            if (vinfo->test_instr_idx >= (*start_idx) - 2) vinfo->test_instr_idx += 2;
            if (vinfo->cmp_instr_idx >= (*start_idx) - 2) vinfo->cmp_instr_idx += 2;
            if (vinfo->red_load_idx >= (*start_idx) - 2) vinfo->red_load_idx += 2;
            if (vinfo->red_store_idx >= (*start_idx) - 2) vinfo->red_store_idx += 2;
            if (vinfo->red_arith_idx >= (*start_idx) - 2) vinfo->red_arith_idx += 2;
        }
        i += inserted;
    }
}

/* Sprint 657: build the magic-division instruction sequence for one
 * div/mod by constant (signed via absolute value, mod via quotient
 * r = n - q*d) into seq[]; returns the result vector temp. */
int vec_build_magic_divmod(ZeroCCCompiler *c, int vec_src1, uint32_t d32, bool uns,
                           bool is_mod, int magic_v, int divisor_v, int v_zero,
                           Instr *seq, int *out_sn) {
    uint32_t ad = uns ? d32 : (d32 & 0x80000000u) ? (uint32_t)(0u - d32) : d32;
    int sn = 0;
    int vadd = get_vec_op(OP_ADD, false, true, false, false, false, false);
    int vsub = get_vec_op(OP_SUB, false, true, false, false, false, false);
    int vmul = get_vec_op(OP_MUL, false, true, false, false, false, false);
    int vxor = get_vec_op(OP_XOR, false, true, false, false, false, false);
    #define VEC657_EMIT(op_, d_, s1_, s2_, imm_) \
    seq[sn++] = (Instr){.op = (uint16_t)(op_), .temp_dest = (uint32_t)(d_), \
        .temp_src1 = (uint32_t)(s1_), .temp_src2 = (uint32_t)(s2_), \
        .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, \
        .imm = (int16_t)(imm_), .imm64 = 0, .label_idx = 0, .width = 0}
    int cur = vec_src1;
    int sign_v = -1;
    if (!uns) {
        sign_v = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_SHR_IMM, sign_v, cur, TEMP_NONE, 31 | (1 << 8));
        int t = zc_alloc_temp(c);
        VEC657_EMIT(vxor, t, cur, sign_v, 0);
        cur = zc_alloc_temp(c);
        VEC657_EMIT(vsub, cur, t, sign_v, 0);
    }
    int qu;
    if (ad == 1) {
        qu = cur;
    } else if ((ad & (ad - 1)) == 0) {
        int sh = __builtin_ctz(ad);
        qu = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_SHR_IMM, qu, cur, TEMP_NONE, sh);
    } else {
        uint32_t magic; int shift, add;
        vec_magic_params(ad, &magic, &shift, &add);
        int t = zc_alloc_temp(c);
        VEC657_EMIT(OP_V128_MULHI, t, cur, magic_v, 1);
        if (add) {
            int t2 = zc_alloc_temp(c);
            VEC657_EMIT(vsub, t2, cur, t, 0);
            int t3 = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, t3, t2, TEMP_NONE, 1);
            int t4 = zc_alloc_temp(c);
            VEC657_EMIT(vadd, t4, t3, t, 0);
            qu = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, qu, t4, TEMP_NONE, shift - 1);
        } else {
            qu = zc_alloc_temp(c);
            VEC657_EMIT(OP_V128_SHR_IMM, qu, t, TEMP_NONE, shift);
        }
    }
    int q = qu;
    if (!uns) {
        int t = zc_alloc_temp(c);
        VEC657_EMIT(vxor, t, qu, sign_v, 0);
        q = zc_alloc_temp(c);
        VEC657_EMIT(vsub, q, t, sign_v, 0);
        if (d32 & 0x80000000u) {
            int nq = zc_alloc_temp(c);
            VEC657_EMIT(vsub, nq, v_zero, q, 0);
            q = nq;
        }
    }
    int result = q;
    if (is_mod) {
        int prod = zc_alloc_temp(c);
        VEC657_EMIT(vmul, prod, q, divisor_v, 0);
        result = zc_alloc_temp(c);
        VEC657_EMIT(vsub, result, vec_src1, prod, 0);
    }
    #undef VEC657_EMIT
    *out_sn = sn;
    return result;
}
