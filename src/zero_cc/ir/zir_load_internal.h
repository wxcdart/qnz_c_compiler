/* Shared loader internals: zir_load.c parses, zir_load_validate.c
 * checks symbol references, call signatures, and runs the hosted
 * verifier.  Not a public header. */
#ifndef ZERO_CC_IR_ZIR_LOAD_INTERNAL_H
#define ZERO_CC_IR_ZIR_LOAD_INTERNAL_H

#include "zero_cc/ir/zir_load.h"

#define ZIR_MAX_INSTRS 1000000u
#define ZIR_MAX_TEMP_ID (1u << 20)

typedef struct {
    ZcZirDecl v;
    ZcZirParam *params;
    size_t params_cap;
    Instr *body;
    size_t body_cap;
    uint32_t *body_lines;
    uint8_t *bytes;
    uint8_t *temp_classes; /* by temp id, ZC_* (0 = unknown) */
    size_t temp_classes_cap;
    uint32_t max_temp_id;
} ZirDeclImpl;

typedef struct {
    ZirDeclImpl *decls;
    size_t decl_count, decl_cap;
    ZcZirDecl *views;
    char **strings;
    size_t string_count, string_cap;
    char *module_name;
    char *target;
    char *source_file;
    size_t drop_count;
    size_t total_instrs;
    size_t func_count;
} ZirImpl;

typedef struct {
    const char *cur;
    const char *end;
    const char *filename;
    uint32_t line, col;
    char *err;
    size_t err_cap;
    bool failed;
    ZirImpl *impl;
} ZirParser;

bool zir_fail_at(ZirParser *p, uint32_t line, uint32_t col,
                 const char *fmt, ...);
bool zir_oom(ZirParser *p);
bool zir_validate_refs(ZirParser *p);
bool zir_verify_funcs(ZirParser *p);

#endif
