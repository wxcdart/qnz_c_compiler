/* Constant-ness check for initializers of static-storage objects. */
#include <string.h>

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
