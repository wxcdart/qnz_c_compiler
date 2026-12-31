#ifndef ZERO_CC_IR_ZIR_PRINT_H
#define ZERO_CC_IR_ZIR_PRINT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "zero_cc/ir/ir.h"

/* Canonical printer for the textual IR format (zir 1.0), M1 slice 2
 * (Sprint 631).  Normative spec: docs/ir_text_format.md; operand shapes:
 * tools/verify/hosted_ir_registry.tsv.
 *
 * The input is the hosted module model below -- the same model the M1
 * loader (slice 3) will build from producer text and the backend entry
 * (slice 4) will consume.  Function bodies are Instr streams restricted
 * to the 59 producer ops of the registry, with these field conventions
 * (which differ from C lowering where the registry says so):
 *
 *   - temp_dest is the result temp, or TEMP_NONE for void/no dest.
 *     OP_CALL included: temp_dest is the call result, imm is the
 *     argument count, temp_src1/temp_src2 carry arguments 0/1
 *     (TEMP_NONE when absent), and arguments 2+ follow as the usual
 *     OP_CALL_ARG stream (consumed by the printer, never printed --
 *     CALL_ARG is loader-internal in the text format).
 *   - OP_RET carries the return value in temp_src1 (TEMP_NONE = void).
 *   - OP_LEA_RIP / OP_MOV_GLOBAL / OP_CALL carry the symbol name as a
 *     NUL-terminated string pointer in imm64.
 *   - OP_FMOV_IMM carries the exact binary64 bit pattern in imm64 and
 *     prints in the canonical f64:0x... form.
 *   - OP_LABEL and the branch ops carry label_idx; canonical label
 *     names are L<idx>.  Temps print as %t<id>, except parameter temps,
 *     which print under their declared parameter name.
 *   - width is the internal mark (0 = w64/omitted, 1/2/4 = w8/w16/w32,
 *     9/10/12 = wu8/wu16/wu32); cond is CC_LT..CC_NE (0..5);
 *     alias_group != 0 prints as !noalias(group); a nonzero line with
 *     a module source_file prints as !loc("file", line, col).
 *
 * The printer refuses (returns false, writes nothing canonical) any
 * stream the loader would reject on shape grounds: loader-internal or
 * non-hosted opcodes, missing required temps, out-of-range width/cond,
 * ADD_IMM/SUB_IMM not in in-place form, CMP not immediately followed
 * by COND_SET, call argument-count mismatch, or an invalid symbol /
 * parameter identifier.  Semantic checks (definite assignment, call
 * classes against signatures) stay with the verifier and loader.
 */

typedef enum {
    ZC_ZIR_VOID = 0,
    ZC_ZIR_I8,
    ZC_ZIR_I16,
    ZC_ZIR_I32,
    ZC_ZIR_I64,
    ZC_ZIR_F32,
    ZC_ZIR_F64,
    ZC_ZIR_PTR
} ZcZirType;

typedef struct {
    const char *name;      /* parameter name (identifier, no % sigil) */
    ZcZirType type;
    uint32_t temp;         /* temp id bound to this parameter */
    uint8_t noalias_group; /* 0 = unconstrained (not printed) */
} ZcZirParam;

typedef enum {
    ZC_ZIR_DECL_GLOBAL = 0,
    ZC_ZIR_DECL_RODATA,
    ZC_ZIR_DECL_EXTERN,
    ZC_ZIR_DECL_FUNC
} ZcZirDeclKind;

typedef enum {
    ZC_ZIR_BIND_DEFAULT = 0, /* STB_GLOBAL */
    ZC_ZIR_BIND_PRIVATE = 1, /* STB_LOCAL */
    ZC_ZIR_BIND_WEAK    = 2  /* STB_WEAK */
} ZcZirBinding;

typedef enum {
    ZC_ZIR_VIS_DEFAULT   = 0, /* STV_DEFAULT */
    ZC_ZIR_VIS_HIDDEN    = 1, /* STV_HIDDEN */
    ZC_ZIR_VIS_PROTECTED = 2  /* STV_PROTECTED */
} ZcZirVisibility;

typedef struct {
    ZcZirDeclKind kind;
    const char *name;      /* symbol name (identifier, no @ sigil) */
    bool is_private;       /* legacy alias for ZC_ZIR_BIND_PRIVATE */
    ZcZirBinding binding;  /* DEFAULT / PRIVATE / WEAK (Joint 6.1) */
    ZcZirVisibility visibility; /* DEFAULT / HIDDEN / PROTECTED (Joint 6.1) */
    /* global */
    ZcZirType type;        /* global type / extern+func return type */
    bool has_init;
    int64_t init_i64;      /* integer/ptr initializer */
    uint64_t init_f64_bits;/* f32/f64 initializer (exact bits) */
    uint32_t align;        /* 0 = default (not printed) */
    /* rodata */
    const uint8_t *bytes;
    size_t byte_count;
    /* extern / func */
    const ZcZirParam *params;
    size_t param_count;
    /* func */
    const Instr *body;
    size_t body_count;
} ZcZirDecl;

static inline ZcZirBinding zc_zir_decl_binding(const ZcZirDecl *d) {
    if (!d) return ZC_ZIR_BIND_DEFAULT;
    if (d->binding != ZC_ZIR_BIND_DEFAULT) return d->binding;
    return d->is_private ? ZC_ZIR_BIND_PRIVATE : ZC_ZIR_BIND_DEFAULT;
}

typedef struct {
    const char *name;        /* module name, or NULL */
    const char *target;      /* target constraint ident, or NULL */
    const char *source_file; /* for !loc metadata, or NULL */
    const ZcZirDecl *decls;
    size_t decl_count;
} ZcZirModule;

/* Print module in canonical zir 1.0 form to `out`.  Returns true on
 * success.  On refusal returns false and, when err/err_cap are given,
 * writes a one-line diagnostic naming the declaration and instruction
 * index; partial output may already have been written, so callers that
 * need all-or-nothing should print to a memory stream first. */
bool zc_zir_print_module(const ZcZirModule *module, FILE *out,
                         char *err, size_t err_cap);

#endif /* ZERO_CC_IR_ZIR_PRINT_H */
