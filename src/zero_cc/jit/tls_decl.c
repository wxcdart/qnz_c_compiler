/* _Thread_local declaration parsing (split out of compile.c, Sprint 981
 * SIZ001): storage-class/type/declarator parse, constant and brace
 * initializers, registration with the TLS backend. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "zero_cc/core/core.h"
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/cleanup.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/semantic/scope.h"
#include "zero_cc/semantic/semantic.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/semantic/visitor.h"
#include "zero_cc/parser/zero_cc_declarator_stack.h"
#include "zero_cc/parser/definitions.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/opt/opt_pgo.h"
#include "zero_cc/jit/compile.h"
#include "zero_cc/jit/inline_candidate.h"


/* Sprint 981: brace initializer for a _Thread_local object of at most
 * 8 bytes (scalar `{5}`, struct/union `{1, -2}` positional or
 * designated). Packs member constants at their offsets into init_val;
 * the brace group was previously left unconsumed and cascaded as
 * "unexpected token at file scope" errors. Returns false (after a
 * diagnostic, tokens skipped to ';') on an unsupported shape. */
static bool zc_tls_brace_init(ZeroCCCompiler *c, const ZeroCCType *vtype,
                              int64_t *out) {
    uint8_t buf[8] = {0};
    c->lex.token_pos++; /* consume '{' */
    if (!zero_cc_type_is_struct_or_union(vtype)) {
        /* Scalar brace init: one constant, then '}'. */
        int64_t v;
        if (vtype->tag == TYPE_FLOAT || vtype->tag == TYPE_DOUBLE) {
            double dv = zero_cc_eval_const_expr_float(c);
            if (vtype->tag == TYPE_FLOAT) {
                float fv = (float)dv;
                uint32_t bits;
                memcpy(&bits, &fv, sizeof(bits));
                v = bits;
            } else {
                memcpy(&v, &dv, sizeof(v));
            }
        } else if (vtype->is_half || vtype->is_bf16) {
            double dv = zero_cc_eval_const_expr_float(c);
            v = vtype->is_half ? zero_cc_double_to_half_bits(dv)
                               : zero_cc_double_to_bf16_bits(dv);
        } else if (vtype->is_complex) {
            if (!zc_encode_complex_init(c, vtype, buf, sizeof(buf))) goto unsupported;
            memcpy(out, buf, sizeof(*out));
            goto close;
        } else {
            v = zero_cc_eval_const_expr(c);
        }
        memcpy(buf, &v, vtype->size <= 8 ? vtype->size : 8);
        memcpy(out, buf, sizeof(*out));
        goto close;
    }
    {
        size_t next_member = 0;
        while (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            const ZeroCCStructMember *m = NULL;
            if (c->lex.tokens[c->lex.token_pos].type == TK_DOT &&
                c->lex.token_pos + 2 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
                c->lex.tokens[c->lex.token_pos + 2].type == TK_ASSIGN) {
                const char *mname = c->lex.tokens[c->lex.token_pos + 1].str_val;
                m = zero_cc_type_find_member_info(vtype, mname);
                if (!m) goto unsupported;
                c->lex.token_pos += 3;
                for (size_t i = 0; i < vtype->member_count; i++)
                    if (&vtype->members[i] == m) next_member = i + 1;
            } else {
                if (next_member >= vtype->member_count) goto unsupported;
                m = &vtype->members[next_member++];
            }
            if (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION ||
                m->tag == TYPE_ARRAY || m->offset + m->size > 8)
                goto unsupported;
            uint64_t bits = 0;
            if (m->is_complex) {
                ZeroCCType mt;
                memset(&mt, 0, sizeof(mt));
                mt.tag = m->tag; mt.size = m->size; mt.align = m->align;
                mt.base = m->base; mt.is_complex = true;
                if (!zc_encode_complex_init(c, &mt, buf + m->offset,
                                            8 - m->offset))
                    goto unsupported;
            } else if (m->tag == TYPE_FLOAT || m->tag == TYPE_DOUBLE) {
                double dv = zero_cc_eval_const_expr_float(c);
                if (m->tag == TYPE_FLOAT) {
                    float fv = (float)dv;
                    uint32_t fb;
                    memcpy(&fb, &fv, sizeof(fb));
                    bits = fb;
                } else {
                    memcpy(&bits, &dv, sizeof(bits));
                }
                memcpy(buf + m->offset, &bits, m->size);
            } else if (m->is_half || m->is_bf16) {
                double dv = zero_cc_eval_const_expr_float(c);
                bits = m->is_half ? zero_cc_double_to_half_bits(dv)
                                  : zero_cc_double_to_bf16_bits(dv);
                memcpy(buf + m->offset, &bits, m->size);
            } else {
                bits = (uint64_t)zero_cc_eval_const_expr(c);
                if (m->is_bitfield) {
                    uint64_t word;
                    memcpy(&word, buf, sizeof(word));
                    unsigned shift = (unsigned)(m->offset * 8 + m->bit_offset);
                    uint64_t mask = m->bit_width >= 64 ? ~0ULL
                        : (((1ULL << m->bit_width) - 1) << shift);
                    word = (word & ~mask) | ((bits << shift) & mask);
                    memcpy(buf, &word, sizeof(word));
                } else {
                    memcpy(buf + m->offset, &bits, m->size);
                }
            }
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_COMMA)
                c->lex.token_pos++;
            else
                break;
        }
        memcpy(out, buf, sizeof(*out));
    }
close:
    if (c->lex.token_pos < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_RBRACE)
        c->lex.token_pos++;
    return true;
unsupported:
    diag_report_error_at_token(c,
        "unsupported _Thread_local brace initializer");
    while (c->lex.token_pos < c->lex.token_count &&
           c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
           c->lex.tokens[c->lex.token_pos].type != TK_EOF)
        c->lex.token_pos++;
    if (c->lex.token_pos < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_SEMI)
        c->lex.token_pos++;
    return false;
}

void zero_cc_decl_thread_local(ZeroCCCompiler *c, SemContext *shared_ctx, Arena *perm, bool is_static_in) {
    bool is_static = is_static_in;
    bool is_extern = false;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
            c->lex.tokens[c->lex.token_pos].type == TK_EXTERN ||
            c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC) is_static = true;
        if (c->lex.tokens[c->lex.token_pos].type == TK_EXTERN) is_extern = true;
        c->lex.token_pos++;
    }
    ZeroCCType base_vtype = zero_cc_parse_type_name(c);
    /* Sprint 981: comma declarators (`_Thread_local int a=1, b=2;`)
     * were left unconsumed and cascaded as file-scope errors. */
    for (;;) {
    ZeroCCType vtype = base_vtype;
    int ptr_depth = 0;
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
        c->lex.token_pos++;
        ptr_depth++;
        while (c->lex.token_pos < c->lex.token_count &&
               (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
            c->lex.token_pos++;
        }
    }
    for (int pd = 0; pd < ptr_depth; pd++) {
        vtype = zero_cc_type_ptr(&vtype);
    }
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
        diag_report_error_at_token(c, "expected identifier in _Thread_local declaration");
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
               c->lex.tokens[c->lex.token_pos].type != TK_EOF) c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return;
    }
    char var_name[128];
    snprintf(var_name, sizeof(var_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
    c->lex.token_pos++;
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
        diag_report_error_at_token(c, "arrays of _Thread_local are not supported");
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
               c->lex.tokens[c->lex.token_pos].type != TK_EOF) c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return;
    }
    int64_t init_val = 0;
    bool has_init = false;
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            if (!zc_tls_brace_init(c, &vtype, &init_val)) return;
            has_init = true;
        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_AMP) {
            diag_report_error_at_token(c,
                "_Thread_local initializers must be constants (address expressions are not supported)");
            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
                   c->lex.tokens[c->lex.token_pos].type != TK_EOF) c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            return;
        } else if (vtype.is_complex) {
            /* Sprint 976: shared complex constant encoder writes both
             * parts at element width (float/int complex <= 8 bytes);
             * the scalar float path summed re+im into the real slot. */
            uint8_t buf[8] = {0};
            if (!zc_encode_complex_init(c, &vtype, buf, sizeof(buf))) {
                diag_report_error_at_token(c,
                    "unsupported _Thread_local _Complex initializer");
                while (c->lex.token_pos < c->lex.token_count &&
                       c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
                       c->lex.tokens[c->lex.token_pos].type != TK_EOF) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                return;
            }
            memcpy(&init_val, buf, sizeof(init_val));
        } else if (vtype.is_half || vtype.is_bf16) {
            /* Sprint 976: 2-byte FP object holds binary16/bfloat16
             * bits, not the low bytes of a float/double pattern. */
            double dv = zero_cc_eval_const_expr_float(c);
            init_val = vtype.is_half ? zero_cc_double_to_half_bits(dv)
                                     : zero_cc_double_to_bf16_bits(dv);
        } else if (vtype.tag == TYPE_FLOAT || vtype.tag == TYPE_DOUBLE) {
            double dv = zero_cc_eval_const_expr_float(c);
            if (vtype.tag == TYPE_FLOAT) {
                /* The TLS backend writes the low bytes of init_val. */
                float fv = (float)dv;
                uint32_t bits;
                memcpy(&bits, &fv, sizeof(bits));
                init_val = bits;
            } else {
                memcpy(&init_val, &dv, sizeof(init_val));
            }
        } else {
            init_val = zero_cc_eval_const_expr(c);
        }
        has_init = true;
    }
    bool more_declarators = false;
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
        c->lex.token_pos++;
        more_declarators = true;
    } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
        c->lex.token_pos++;
    } else if (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type != TK_EOF) {
        diag_report_error_at_token(c, "unsupported _Thread_local initializer");
        while (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
               c->lex.tokens[c->lex.token_pos].type != TK_EOF)
            c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type == TK_SEMI)
            c->lex.token_pos++;
        return;
    }

    size_t vsz = vtype.size;
    if (is_extern && !has_init) {
        /* Sprint 975: declaration only; storage lives in another TU. */
        zero_cc_register_extern_tls(c, var_name, vtype);
        TypeInfo *ti = zero_cc_type_to_typeinfo(perm, vtype);
        if (ti && shared_ctx->current_scope) {
            Symbol *sym = scope_put_symbol(shared_ctx->current_scope, var_name, SYMBOL_VAR, ti);
            if (sym) sym->flags |= (1 << 0);
        }
        if (more_declarators) continue;
        return;
    }
    if (vsz == 0 || vsz > 8) {
        diag_report_error_at_token(c,
            "unsupported _Thread_local type (integral or pointer scalars up to 8 bytes only)");
        return;
    }
    ZeroCCGlobalVar *prior = find_global_var(c, var_name);
    if (!has_init && prior && prior->is_tls && prior->has_initializer &&
        prior->owner_tu == c->tu_index) {   /* tentative after the definition */
        if (more_declarators) continue;
        return;
    }
    int off = c->tgt.tls_backend ? c->tgt.tls_backend->declare(c, var_name, &vtype, init_val, has_init) : -1;
    if (off < 0) {
        c->diag.had_error = 1;
        return;
    }
    if (add_global_var(c, var_name, vtype, (size_t)off, vsz, is_static, has_init) < 0) {
        diag_report_error_at_token(c, "out of memory registering global variable");
        return;
    }
    ZeroCCGlobalVar *gv = find_global_var(c, var_name);
    if (gv) gv->is_tls = true;
    TypeInfo *ti = zero_cc_type_to_typeinfo(perm, vtype);
    if (ti && shared_ctx->current_scope) {
        Symbol *sym = scope_put_symbol(shared_ctx->current_scope, var_name, SYMBOL_VAR, ti);
        if (sym) {
            sym->flags |= (1 << 0);
        }
    }
    if (!more_declarators) break;
    }
}


