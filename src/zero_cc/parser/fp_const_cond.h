#ifndef ZERO_CC_FP_CONST_COND_H
#define ZERO_CC_FP_CONST_COND_H

/* Included after the typed additive parser in init_common.c. */
static int zc_qv_compare_prec(ZeroCCTokType t) {
    switch (t) {
    case TK_LOGOR: return 1;
    case TK_LOGAND: return 2;
    case TK_EQ: case TK_NE: return 3;
    case TK_LT: case TK_LE: case TK_GT: case TK_GE: return 4;
    default: return 0;
    }
}

static int zc_eval_const_qv_comparison(ZeroCCCompiler *c, zc_qval *out, int min) {
    if (!zc_eval_const_quad_additive(c, out)) return 0;
    while (c->lex.token_pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        int prec = zc_qv_compare_prec(op);
        if (prec < min) break;
        c->lex.token_pos++;
        zc_qval rhs;
        if (!zc_eval_const_qv_comparison(c, &rhs, prec + 1)) return 0;
        bool result;
        if (op == TK_LOGOR || op == TK_LOGAND) {
            bool x = zc_qv_nonzero(out), y = zc_qv_nonzero(&rhs);
            result = op == TK_LOGOR ? (x || y) : (x && y);
        } else {
            int cmp = zc_qv_compare(out, &rhs);
            switch (op) {
            case TK_EQ: result = cmp == 0; break;
            case TK_NE: result = cmp != 0; break;
            case TK_LT: result = cmp < 0; break;
            case TK_LE: result = cmp <= 0; break;
            case TK_GT: result = cmp == 1; break;
            default: result = cmp == 0 || cmp == 1; break;
            }
        }
        *out = (zc_qval){.kind = ZC_QV_INT, .i = result};
    }
    return 1;
}

static int zc_eval_const_qv_conditional(ZeroCCCompiler *c, zc_qval *out) {
    if (!zc_eval_const_qv_comparison(c, out, 1)) return 0;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_QUESTION) return 1;
    c->lex.token_pos++;
    bool chosen_yes = zc_qv_nonzero(out);
    zc_qval yes = *out, no;
    if ((c->lex.tokens[c->lex.token_pos].type != TK_COLON && !zc_eval_const_qv_conditional(c, &yes)) ||
        c->lex.token_pos >= c->lex.token_count ||
        c->lex.tokens[c->lex.token_pos++].type != TK_COLON || !zc_eval_const_qv_conditional(c, &no)) return 0;
    *out = zc_qv_convert_kind(chosen_yes ? &yes : &no, zc_qv_common_kind(&yes, &no));
    return 1;
}

#endif
