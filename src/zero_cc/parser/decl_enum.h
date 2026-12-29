#ifndef ZERO_CC_PARSER_DECL_ENUM_H
#define ZERO_CC_PARSER_DECL_ENUM_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/const_eval.h"

void skip_c23_attributes_at(ZeroCCCompiler *c, size_t *pos);

/* Typedef Enum Definition */
static inline void zero_cc_stmt_typedef_enum(ZeroCCCompiler *c) {
    c->lex.token_pos++; /* consume TK_TYPEDEF */
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
            c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
            c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
        c->lex.token_pos++;
    }
    if (c->lex.tokens[c->lex.token_pos].type == TK_ENUM) {
        c->lex.token_pos++;
        zero_cc_consume_packed_attr(c);
        char en_name[128] = "";
        if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            snprintf(en_name, sizeof(en_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
        }
        /* C23: `typedef enum e : <type> { ... }` / `typedef enum : <type> {...}` */
        zero_cc_consume_packed_attr(c);
        ZCEnumUnderlying und = zero_cc_parse_enum_underlying(c);
        skip_c23_attributes(c);
        if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            c->lex.token_pos++;
            ZeroCCType *existing = (en_name[0] != '\0') ? zero_cc_find_enum(c, en_name) : NULL;
            if (existing && existing->is_fixed_enum && !existing->is_packed_enum && und.size == 0) {
                diag_report_error_at_token(c, "enum declared with but defined without fixed underlying type");
            } else if (existing && !existing->is_fixed_enum && und.size) {
                diag_report_error_at_token(c, "enum declared without but defined with fixed underlying type");
            } else if (existing && existing->is_fixed_enum && und.size && existing->size != und.size) {
                diag_report_error_at_token(c, "conflicting underlying type for enum");
            }
            ZeroCCType et; memset(&et, 0, sizeof(et));
            et.tag = TYPE_ENUM;
            et.size = 4;
            et.align = 4;
            if (en_name[0] != '\0') {
                snprintf(et.struct_name, sizeof(et.struct_name), "%s", en_name);
            } else {
                snprintf(et.struct_name, sizeof(et.struct_name), "__anon_enum_%zu", c->anon_struct_seq++);
            }
            zc_enum_apply_underlying(&et, &und);
            zero_cc_parse_enum_members(c, &und, et.struct_name, &et);
            if (en_name[0] != '\0') {
                zero_cc_register_enum(c, en_name, et);
            }
            /* GNU mode(X) after the enum body: consume the marker (the width
             * is not applied to enums; before marker emission the attribute
             * was stripped, so skipping preserves the old behavior). */
            zero_cc_skip_mode_attr(c);
            skip_c23_attributes(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                char alias[128];
                snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    int pdepth = 1;
                    c->lex.token_pos++;
                    while (c->lex.token_pos < c->lex.token_count && pdepth > 0) {
                        if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pdepth++;
                        else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pdepth--;
                        c->lex.token_pos++;
                    }
                    et.is_func = true;
                }
                zero_cc_register_typedef(c, alias, et);
            }
            skip_c23_attributes(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            return;
        } else if (en_name[0] != '\0') {
            ZeroCCType *existing = zero_cc_find_enum(c, en_name);
            ZeroCCType et = existing ? *existing : zero_cc_type_enum(en_name);
            /* C23 redeclaration: `typedef enum e : <type> E;` - the
             * underlying type must match the definition (if one exists). */
            if (existing && existing->is_fixed_enum && !existing->is_packed_enum && und.size == 0) {
                diag_report_error_at_token(c, "enum declared with but defined without fixed underlying type");
            } else if (existing && !existing->is_fixed_enum && und.size) {
                diag_report_error_at_token(c, "enum declared without but defined with fixed underlying type");
            } else if (und.size && existing && existing->size != und.size) {
                diag_report_error_at_token(c, "conflicting underlying type for enum");
            }
            zc_enum_apply_underlying(&et, &und);
            zero_cc_register_enum(c, en_name, et);
            zero_cc_skip_mode_attr(c);
            skip_c23_attributes(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                char alias[128];
                snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    int pdepth = 1;
                    c->lex.token_pos++;
                    while (c->lex.token_pos < c->lex.token_count && pdepth > 0) {
                        if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pdepth++;
                        else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pdepth--;
                        c->lex.token_pos++;
                    }
                    et.is_func = true;
                }
                zero_cc_register_typedef(c, alias, et);
            }
            skip_c23_attributes(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            return;
        }
    }
    skip_c23_attributes(c);
    if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
}

/* Standalone Enum Declaration */
static inline void zero_cc_stmt_enum(ZeroCCCompiler *c) {
    c->lex.token_pos++; /* consume TK_ENUM */
    skip_c23_attributes(c);
    zero_cc_consume_packed_attr(c);
    char en_name[128] = "";
    if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        snprintf(en_name, sizeof(en_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
        c->lex.token_pos++;
    }
    skip_c23_attributes(c);
    zero_cc_consume_packed_attr(c);
    /* C23: `enum e : <type> { ... }` / `enum e : <type> x;` */
    ZCEnumUnderlying und = zero_cc_parse_enum_underlying(c);
    skip_c23_attributes(c);
    if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
        c->lex.token_pos++;
        ZeroCCType *existing = (en_name[0] != '\0') ? zero_cc_find_enum(c, en_name) : NULL;
        if (existing && existing->is_fixed_enum && !existing->is_packed_enum && und.size == 0) {
            diag_report_error_at_token(c, "enum declared with but defined without fixed underlying type");
        } else if (existing && !existing->is_fixed_enum && und.size) {
            diag_report_error_at_token(c, "enum declared without but defined with fixed underlying type");
        } else if (existing && existing->is_fixed_enum && und.size && existing->size != und.size) {
            diag_report_error_at_token(c, "conflicting underlying type for enum");
        }
        ZeroCCType et; memset(&et, 0, sizeof(et));
        et.tag = TYPE_ENUM;
        et.size = 4;
        et.align = 4;
        if (en_name[0] != '\0') {
            snprintf(et.struct_name, sizeof(et.struct_name), "%s", en_name);
        } else {
            snprintf(et.struct_name, sizeof(et.struct_name), "__anon_enum_%zu", c->anon_struct_seq++);
        }
        zc_enum_apply_underlying(&et, &und);
        zero_cc_parse_enum_members(c, &und, et.struct_name, &et);
        if (en_name[0] != '\0') {
            zero_cc_register_enum(c, en_name, et);
        }
        /* After enum body, handle variable declarators (not typedef - typedef
         * case is handled by zero_cc_stmt_typedef_enum). */
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            char var_name[128];
            snprintf(var_name, sizeof(var_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
            bool has_init = false;
            int64_t init_val = 0;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                c->lex.token_pos++;
                init_val = zero_cc_eval_const_expr(c);
                has_init = true;
            }
            /* Register as a variable of the enum type */
            size_t var_offset = c->out.data_section.length;
            /* Emit data for the enum variable */
            for (size_t i = 0; i < et.size; i++) {
                zero_cc_emit_u8(&c->out.data_section, (uint8_t)((uint64_t)init_val >> (8 * i)));
            }
            if (add_global_var(c, var_name, et, var_offset, et.size, false, has_init) < 0) {
                diag_report_error_at_token(c, "out of memory registering global variable");
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                c->lex.token_pos++;
            } else {
                break;
            }
        }
        skip_c23_attributes(c);
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return;
    } else if (en_name[0] != '\0') {
        /* C23 redeclaration: `enum e : <type> x;` */
        ZeroCCType *existing = zero_cc_find_enum(c, en_name);
        if (!existing) {
            ZeroCCType et = zero_cc_type_enum(en_name);
            zc_enum_apply_underlying(&et, &und);
            zero_cc_register_enum(c, en_name, et);
        } else {
            if (existing->is_fixed_enum && !existing->is_packed_enum && und.size == 0) {
                diag_report_error_at_token(c, "enum declared with but defined without fixed underlying type");
            } else if (!existing->is_fixed_enum && und.size) {
                diag_report_error_at_token(c, "enum declared without but defined with fixed underlying type");
            } else if (und.size && existing->size != und.size) {
                diag_report_error_at_token(c, "conflicting underlying type for enum");
            }
            zc_enum_apply_underlying(existing, &und);
        }
    }
    skip_c23_attributes(c);
    if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
}



/* Sprint 781 (nginx): block-scope inline enum definition with a
 * declarator (`enum { ... } state;`): parse the body at the current
 * token (TK_LBRACE or C23 TK_COLON underlying), register the enum,
 * and return its type via *out. False when no body follows. */
static inline bool zero_cc_parse_inline_enum_body(ZeroCCCompiler *c,
                                                  size_t type_start_pos,
                                                  ZeroCCType *out) {
    ZCEnumUnderlying und = zero_cc_parse_enum_underlying(c);
    skip_c23_attributes(c);
    if (c->lex.token_pos >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos].type != TK_LBRACE) return false;
    c->lex.token_pos++;
    char tag[128];
    if (c->lex.tokens[type_start_pos].type == TK_IDENT) {
        snprintf(tag, sizeof(tag), "%s", c->lex.tokens[type_start_pos].str_val);
    } else {
        snprintf(tag, sizeof(tag), "__anon_enum_%zu", c->anon_struct_seq++);
    }
    ZeroCCType et;
    memset(&et, 0, sizeof(et));
    et.tag = TYPE_ENUM;
    et.size = 4;
    et.align = 4;
    snprintf(et.struct_name, sizeof(et.struct_name), "%s", tag);
    zc_enum_apply_underlying(&et, &und);
    zero_cc_parse_enum_members(c, &und, tag, &et);
    zero_cc_register_enum(c, tag, et);
    *out = et;
    return true;
}

#endif /* ZERO_CC_PARSER_DECL_ENUM_H */
