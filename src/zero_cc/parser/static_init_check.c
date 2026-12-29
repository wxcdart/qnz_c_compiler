/* Constant-ness check for initializers of static-storage objects. */
#include <string.h>

#include "zero_cc/jit/const_ptr_eval.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/decl_constexpr.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/semantic/diagnostics.h"

/* C99 6.7.8p4: an object with static storage takes constant initializers. The
 * folders read a variable as zero, so reject the reads that are certainly not
 * constant: an automatic or block-scope object, or a scalar non-const global,
 * other than under `&`. Conditional and logical operators can discard a read, so such
 * initializers are left alone. */
void zc_check_static_init(ZeroCCCompiler *c, bool in_block) {
    size_t saved = c->lex.token_pos, end = saved;
    const ZeroCCToken *toks = c->lex.tokens;
    for (int depth = 0; end < c->lex.token_count; end++) {
        ZeroCCTokType t = toks[end].type;
        if (depth == 0 && (t == TK_SEMI || t == TK_COMMA)) break;
        if (t == TK_LPAREN || t == TK_LBRACE || t == TK_LBRACKET) depth++;
        if (t == TK_RPAREN || t == TK_RBRACE || t == TK_RBRACKET) depth--;
        if (t == TK_QUESTION || t == TK_LOGAND || t == TK_LOGOR ||
            (t == TK_IDENT && strcmp(toks[end].str_val, "__builtin_choose_expr") == 0))
            return;
    }
    for (size_t i = saved; i < end; i++) {
        if (zc_constexpr_skips_group(&toks[i])) {
            if (i + 1 < end && toks[i + 1].type == TK_LPAREN) {
                int group = 0;
                for (i++; i < end; i++) {
                    if (toks[i].type == TK_LPAREN) group++;
                    if (toks[i].type == TK_RPAREN && --group == 0) break;
                }
            } else {
                i++; /* `sizeof x` */
            }
            continue;
        }
        if (toks[i].type != TK_IDENT || toks[i - 1].type == TK_DOT || toks[i - 1].type == TK_ARROW)
            continue;
        size_t j = i - 1;
        while (j > saved && toks[j].type == TK_LPAREN) j--;
        if (toks[j].type == TK_AMP && !in_block) continue;
        const ZeroCCSym *sym = in_block ? zero_cc_find_local(c, toks[i].str_val) : NULL;
        const ZeroCCGlobalVar *gv = sym ? NULL : find_global_var(c, toks[i].str_val);
        const ZeroCCType *ty = sym ? &sym->type : gv ? &gv->type : NULL;
        /* A global const or constexpr object folds. A block-scope one does
         * not yet, so it is refused below instead of reading as zero. */
        if (!ty || (!sym && ty->is_const)) continue;
        bool automatic = sym && !sym->is_static_local && !sym->is_extern;
        if (toks[j].type == TK_AMP && !automatic) continue;
        if (!automatic && (ty->tag == TYPE_ARRAY || ty->tag == TYPE_STRUCT ||
                           ty->tag == TYPE_UNION || ty->tag == TYPE_VOID || ty->is_func_ptr))
            continue;
        c->lex.token_pos = i;
        if (sym && (sym->is_constexpr_obj || ty->is_const))
            diag_report_error_at_token(c, "reading block-scope constant '%s' in a static initializer is not supported yet",
                                       toks[i].str_val);
        else
            diag_report_error_at_token(c, "initializer element is not constant: reads '%s'",
                                       toks[i].str_val);
        break;
    }
    c->lex.token_pos = saved;
}

/* Elided braces (C99 6.7.9p20): a single value whose positional target is
 * still an aggregate belongs to the leaf at its cursor. Brace groups,
 * whole-record values and strings filling a char array keep the aggregate. */
void zc_init_descend_elided(ZeroCCCompiler *c, ZcInitTarget *out) {
    size_t pos = c->lex.token_pos;
    if (pos >= c->lex.token_count) return;
    const ZeroCCToken *tok = &c->lex.tokens[pos];
    if (tok->type == TK_LBRACE || (tok->type == TK_STRING && out->arr_ctx_size)) return;
    if (tok->type == TK_LPAREN && zc_probe_clit_init(c, pos, NULL, NULL)) return;
    while (!out->is_scalar && !out->val_type.is_complex &&
           (out->val_type.tag == TYPE_STRUCT || out->val_type.tag == TYPE_UNION ||
            out->val_type.tag == TYPE_ARRAY)) {
        ZeroCCType outer = out->val_type;
        size_t leaf = out->local_leaf;
        ZcInitTarget inner = {0};
        if (!zc_init_resolve_positional(&outer, &leaf, out->abs_off, 0, &inner, c->lex.tokens, pos,
                                        c->lex.token_count))
            return;
        /* One value initializes a union's first member and uses the union up. */
        if (outer.tag == TYPE_UNION) inner.advance = out->advance;
        inner.leaf_idx = out->leaf_idx;
        inner.in_member = true;
        inner.union_count = out->union_count;
        memcpy(inner.unions, out->unions, sizeof(inner.unions));
        *out = inner;
    }
}

/* Relocate the pointer slot at patch to the object or string the constant
 * evaluator returned as a compiler-side address. */
void zc_init_record_const_ptr(ZeroCCCompiler *c, const uint8_t *ptr, size_t patch) {
    if (!ptr || c->out.data_reloc_count >= ZERO_CC_MAX_DATA_RELOCS) return;
    const uint8_t *dbase = (const uint8_t *)c->out.data_section.data;
    const uint8_t *dend = dbase + c->out.data_section.length;
    ZeroCCDataReloc dr = {.data_patch_offset = patch, .target_global_idx = -1};
    if (dbase && ptr >= dbase && ptr < dend) {
        size_t off = (size_t)(ptr - dbase);
        for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
            const ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
            if (off >= gv->data_offset && off <= gv->data_offset + gv->size) {
                dr.target_global_idx = (int)gi;
                break;
            }
        }
        dr.target_kind = 1;
        dr.target_data_offset = off;
    } else {
        dr.target_kind = 0;
        dr.rodata_offset = c->out.rodata_section.length;
        zero_cc_buf_put_bytes(&c->out.rodata_section, ptr, strlen((const char *)ptr) + 1);
    }
    zc_record_static_init_reloc(c, &dr);
}

/* A conditional constant in a pointer slot, e.g. `1 ? "t" : "f"`. The scalar
 * folder below it would store the compiler's own address as an integer. */
bool zc_init_conditional_ptr(ZeroCCCompiler *c, const ZcInitTarget *tgt, const ZeroCCType *obj,
                             size_t patch) {
    bool pointer = tgt->val_type.tag == TYPE_PTR ||
                   (tgt->val_type.tag == TYPE_INT64 && obj->tag == TYPE_ARRAY && obj->base &&
                    obj->base->tag == TYPE_PTR);
    if (!tgt->is_scalar || !pointer) return false;
    size_t save = c->lex.token_pos;
    bool conditional = false;
    int depth = 0;
    for (size_t i = save; i < c->lex.token_count; i++) {
        ZeroCCTokType t = c->lex.tokens[i].type;
        if (depth == 0 && (t == TK_COMMA || t == TK_RBRACE || t == TK_SEMI)) break;
        if (t == TK_LPAREN || t == TK_LBRACE || t == TK_LBRACKET) depth++;
        if (t == TK_RPAREN || t == TK_RBRACE || t == TK_RBRACKET) depth--;
        if (t == TK_QUESTION) conditional = true;
    }
    if (!conditional) return false;
    ZCPAddr addr;
    int64_t diff = 0;
    if (zc_eval_const_ptr_expr(c, &addr, &diff) == 1 &&
        (c->lex.tokens[c->lex.token_pos].type == TK_COMMA ||
         c->lex.tokens[c->lex.token_pos].type == TK_RBRACE ||
         c->lex.tokens[c->lex.token_pos].type == TK_SEMI)) {
        zc_cpe_record_addr(c, &addr, patch);
        return true;
    }
    c->lex.token_pos = save;
    ZCConstVal cv = zero_cc_eval_const_expr_val(c);
    if (cv.kind == ZC_CV_PTR) {
        zc_init_record_const_ptr(c, cv.ptr, patch);
        return true;
    }
    c->lex.token_pos = save;
    return false;
}

/* Sprint 1395: the same for a whole pointer object, whose condition may
 * itself start like an address (`"x" ?: "y"`, `&x ? &x : 0`). The slot at
 * patch is zero-filled when the data section does not reach it yet. */
bool zc_init_scalar_conditional_ptr(ZeroCCCompiler *c, size_t patch) {
    size_t length = c->out.data_section.length;
    while (c->out.data_section.length < patch + 8) zero_cc_emit_u8(&c->out.data_section, 0);
    ZcInitTarget tgt = {0};
    tgt.is_scalar = true;
    tgt.val_type.tag = TYPE_PTR;
    if (zc_init_conditional_ptr(c, &tgt, &tgt.val_type, patch)) return true;
    c->out.data_section.length = length;
    return false;
}

/* A compound literal initializing a non-pointer member or element (struct,
 * vector, scalar via a suffix) copies its object, including the addresses
 * relocated inside it. */
void zc_init_copy_compound(ZeroCCCompiler *c, uint8_t *buf, size_t buf_cap, size_t data_off,
                           const ZcInitTarget *tgt, size_t src, size_t size) {
    size_t copy = size ? size : tgt->val_type.size;
    if (tgt->val_type.size && copy > tgt->val_type.size) copy = tgt->val_type.size;
    if (tgt->abs_off < buf_cap && copy > buf_cap - tgt->abs_off) copy = buf_cap - tgt->abs_off;
    if (src + copy > c->out.data_section.length) return;
    memcpy(buf + tgt->abs_off, (const uint8_t *)c->out.data_section.data + src, copy);
    size_t count = c->out.data_reloc_count;
    for (size_t i = 0; i < count; i++) {
        ZeroCCDataReloc dr = c->out.data_relocs[i];
        if (dr.data_patch_offset < src || dr.data_patch_offset >= src + copy) continue;
        dr.data_patch_offset = data_off + tgt->abs_off + (dr.data_patch_offset - src);
        zc_record_static_init_reloc(c, &dr);
    }
}
