#ifndef ZERO_CC_IR_SOFT_FLOAT_CHECK_H
#define ZERO_CC_IR_SOFT_FLOAT_CHECK_H

#include "zero_cc/ir/ir_opcode_sig.h"
#include "zero_cc/isa/riscv/riscv32_softfp.h"
#include "zero_cc/isa/aarch32/aarch32_soft_float.h"

/* Joint 15 slice 15b: with no FPU requested, a function that needs one is an
 * error unless RV32 soft float (15d-1) can expand it. */

static bool zc_type_needs_fpu(const ZeroCCType *t, int depth) {
    if (!t || depth > 16) return false;
    if (zero_cc_type_is_floating(t) || t->is_long_double || t->is_float128) return true;
    if (t->tag == TYPE_PTR) return false;
    if (t->is_complex) return zc_type_needs_fpu(t->base, depth + 1);
    if (t->tag == TYPE_ARRAY) return zc_type_needs_fpu(t->base, depth + 1);
    if (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) return false;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->tag == TYPE_FLOAT || m->tag == TYPE_DOUBLE) return true;
        if (m->tag != TYPE_PTR && zc_type_needs_fpu(m->base, depth + 1)) return true;
    }
    return false;
}

/* AArch32 VFP passes _Float16 and __bf16 in s registers too, also as members. */
static bool zc_a32_value_needs_fpu(const ZeroCCType *t, int depth) {
    if (!t || depth > 16 || t->tag == TYPE_PTR) return false;
    if (t->is_half || t->is_bf16 || zc_type_needs_fpu(t, 0)) return true;
    /* Float vectors, also as record members, need VFP lanes. */
    if (zero_cc_type_is_vector(t)) return zc_a32_value_needs_fpu(t->base, depth + 1);
    if (t->tag == TYPE_ARRAY) return zc_a32_value_needs_fpu(t->base, depth + 1);
    if (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) return false;
    for (size_t i = 0; i < t->member_count; i++) {
        const ZeroCCStructMember *m = &t->members[i];
        if (m->tag != TYPE_PTR && m->base && zc_a32_value_needs_fpu(m->base, depth + 1))
            return true;
    }
    return false;
}

/* Call-boundary shapes AArch32 soft float does not pass yet. */
static bool zc_a32_value_refused(const ZeroCCType *t, bool nested) {
    if (!t || t->tag == TYPE_PTR) return false;
    if (zero_cc_type_is_vector(t)) return true; /* any element type */
    if (!zc_a32_value_needs_fpu(t, 0)) return false;
    return nested || t->is_complex || t->is_half || t->is_bf16;
}

static __attribute__((unused)) void zc_check_soft_float(ZeroCCCompiler *c, const ZeroCCFunction *fn) {
    if (!c->tgt.no_fpu || !fn) return;
    bool fp = zc_type_needs_fpu(&fn->return_type, 0);
    for (size_t i = 0; !fp && i < fn->param_count; i++)
        fp = zc_type_needs_fpu(&fn->param_types[i], 0);
    size_t count = ir_get_count(c);
    const Instr *buf = ir_get_buffer(c);
    if (zc_rv32_softfp(c)) {   /* expanded in riscv32_softfp.c */
        /* Helper calls that take an FP value through a spill slot get no
         * argument at all with no FP argument registers: refuse them. */
        /* The nested-function trampoline still moves FP argument registers. */
        if (fp && fn->tramp_ctx_name[0]) {
            diag_report_error_at_token(c, "function '%s': soft float cannot build a nested "
                "function with a floating signature yet", fn->name);
            return;
        }
        for (size_t i = 0; i < count; i++)
            if (buf[i].op == OP_CALL_FPSLOT) {
                diag_report_error_at_token(c, "function '%s' needs a floating-point helper that "
                    "soft float cannot pass arguments to yet (_Float16 conversion or complex "
                    "divide)", fn->name);
                return;
            }
        return;
    }
    if (zc_a32_softfp(c)) {   /* expanded in aarch32_soft_float.c */
        bool nested = fn->tramp_ctx_name[0] || fn->is_nested;
        bool sig = zc_a32_value_refused(&fn->return_type, nested);
        for (size_t i = 0; !sig && i < fn->param_count; i++)
            sig = zc_a32_value_refused(&fn->param_types[i], nested);
        if (sig) {
            diag_report_error_at_token(c, "function '%s': soft float cannot pass complex or "
                "vector floating values, or floating values to a nested function, yet ('%s')",
                fn->name, c->tgt.no_fpu);
            return;
        }
        for (size_t i = 0; i < count; i++)
            if (buf[i].op == OP_CALL_FPSLOT) {
                diag_report_error_at_token(c, "function '%s': soft float cannot pass floating "
                    "values to a call yet", fn->name);
                return;
            }
        return;
    }
    for (size_t i = 0; !fp && i < count; i++)
        fp = ir_opcode_sig((Opcode)buf[i].op).dest_class == ZC_SIGC_FP || buf[i].op == OP_FSTORE;
    if (fp && strcmp(c->tgt.no_fpu, "-mfloat-abi=softfp") == 0)
        diag_report_error_at_token(c, "function '%s' uses floating point, and "
            "'-mfloat-abi=softfp' asks for a calling convention ZeroCC does not generate "
            "(use -mfloat-abi=hard)", fn->name);
    else if (fp)
        diag_report_error_at_token(c, "function '%s' needs floating-point registers, and "
            "'%s' rules out an FPU (soft float works for RV32 -c and -S, and for linking with ZC_RV32_MUSL "
            "naming an ilp32 musl)", fn->name, c->tgt.no_fpu);
}

#endif
