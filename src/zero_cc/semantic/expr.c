#include "zero_cc/semantic/expr.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "zero_cc/semantic/stmt.h"
#include "zero_cc/types/token.h"
#include "zero_cc/types/type_info.h"

/* Token type constants for binary operators */
#define TOK_SHL         TK_SHL
#define TOK_SHR         TK_SHR

/* Helper to report an error at an AST node location */
static void expr_error(SemContext *ctx, const ZeroCCASTNode *node, const char *fmt, ...) {
    if (!ctx || !ctx->diags) return;
    uint32_t line = node ? node->line : 0;
    uint32_t col = node ? node->col : 0;

    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    diag_report(ctx->diags, line, col, "%s", buf);
}

static ZeroCCASTNode *expr_get_node(SemContext *ctx, ASTRef ref) {
    if (!ctx || !ctx->ast_arena || ref == AST_NULL) return NULL;
    return zero_cc_ast_get(ctx->ast_arena, ref);
}

bool sem_is_generic_atomic_builtin(const char *name) {
    return name && (strcmp(name, "__atomic_load") == 0 ||
                    strcmp(name, "__atomic_store") == 0 ||
                    strcmp(name, "__atomic_exchange") == 0 ||
                    strcmp(name, "__atomic_compare_exchange") == 0);
}

TypeInfo *expr_node_type(SemContext *ctx, const ZeroCCASTNode *node) {
    if (!ctx || !node || node->aux.extra == 0) return NULL;
    size_t offset = (size_t)(node->aux.extra - 1);
    return (TypeInfo *)arena_index_to_ptr(ctx->perm_arena, offset);
}

void expr_node_set_type(SemContext *ctx, ZeroCCASTNode *node, TypeInfo *type) {
    if (!ctx || !node || !type) return;
    size_t offset = arena_index_of(ctx->perm_arena, type);
    if (offset == (size_t)-1) return;
    node->aux.extra = (uint32_t)(offset + 1);
}

/* Helper to check if an expression is an lvalue */
static bool expr_is_lvalue(SemContext *ctx, const ZeroCCASTNode *node) {
    if (!node) return false;
    switch (node->tag) {
        case NODE_IDENT:
            return true;
        case NODE_MEMBER:
            return true;
        case NODE_INDEX:
            return true;
        case NODE_COMPOUND_LIT:
            return true;
        case NODE_UNOP:
            /* Dereference *p is an lvalue */
            if (node->aux.op == '*' || node->aux.op == EXPR_TK_STAR) {
                return true;
            }
            return false;
        case NODE_CALL: {
            /* GNU part-extractor lvalues: `__real(e)` / `__imag(e)` where e is an lvalue */
            const ZeroCCASTNode *callee = expr_get_node(ctx, node->left);
            if (callee && callee->tag == NODE_IDENT && callee->s.str &&
                (strcmp(callee->s.str, "__real") == 0 || strcmp(callee->s.str, "__real__") == 0 ||
                 strcmp(callee->s.str, "__imag") == 0 || strcmp(callee->s.str, "__imag__") == 0)) {
                const ZeroCCASTNode *arg = expr_get_node(ctx, node->right);
                return expr_is_lvalue(ctx, arg);
            }
            return false;
        }
        default:
            (void)ctx;
            return false;
    }
}

/* A tied empty GNU asm register operand copies bits, not a C pointer
 * assignment.  Only an immediate pointee CV difference is accepted here. */
bool expr_empty_asm_pointer_tie(SemContext *ctx, const ZeroCCASTNode *node,
                               const TypeInfo *dst, const TypeInfo *src) {
    if (!(node->flags & NODE_ASSIGN_EMPTY_ASM_TIE) ||
        !type_is_pointer(dst) || !type_is_pointer(src) || type_size(dst) != type_size(src) ||
        (dst->modifiers & (TYPE_MOD_CONST | TYPE_MOD_ATOMIC)) ||
        !expr_is_lvalue(ctx, expr_get_node(ctx, node->left))) return false;
    const TypeInfo *d = dst->details.pointer.base;
    const TypeInfo *s = src->details.pointer.base;
    const uint32_t cv = TYPE_MOD_CONST | TYPE_MOD_VOLATILE;
    if (!d || !s || d->kind != s->kind ||
        ((d->modifiers ^ s->modifiers) & ~cv) != 0 ||
        d->is_long_double != s->is_long_double || d->is_float128 != s->is_float128 ||
        d->is_half != s->is_half || d->is_bf16 != s->is_bf16 || d->is_float32 != s->is_float32 ||
        d->is_decimal != s->is_decimal || d->dec_width != s->dec_width) return false;
    switch (d->kind) {
        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION:
        case TYPE_KIND_ENUM:
            if (!d->details.record.tag || !s->details.record.tag) return false;
            return type_equal(d, s);
        case TYPE_KIND_VOID:
        case TYPE_KIND_BOOL:
        case TYPE_KIND_CHAR:
        case TYPE_KIND_SHORT:
        case TYPE_KIND_INT:
        case TYPE_KIND_LONG:
        case TYPE_KIND_INT128:
        case TYPE_KIND_FLOAT:
        case TYPE_KIND_DOUBLE:
            return true;
        default:
            return false;
    }
}

TypeInfo *expr_handle_literal(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;
    TypeInfo *res = NULL;

    switch (node->tag) {
        case NODE_INT: {
            /* Suffix/value-driven literal type (C99 6.4.4.1); enum constants (bit 5) are int when in range */
            TypeInfo *el;
            if (node->flags & 32u) {
                if (node->int_val >= INT32_MIN && node->int_val <= INT32_MAX) {
                    el = type_int(ctx->perm_arena);
                } else if (node->int_val > INT32_MAX && node->int_val <= INT64_C(0xFFFFFFFF)) {
                    el = type_uint(ctx->perm_arena);
                } else {
                    el = type_long(ctx->perm_arena);
                }
            } else if (node->flags & (64u | 128u)) { /* u8'x', u'x' */
                el = (node->flags & 64u) ? type_uchar(ctx->perm_arena) : type_ushort(ctx->perm_arena);
            } else {
                el = type_int_literal(ctx->perm_arena,
                                      (uint8_t)(node->flags & 7u), node->int_val);
            }
            if (node->flags & 8u) {
                res = type_new(ctx->perm_arena);
                if (res) {
                    res->kind = TYPE_KIND_COMPLEX;
                    res->details.array.base = el;
                    res->details.array.count = 2;
                }
            } else {
                res = el;
            }
            break;
        }
        case NODE_FLOAT: {
            /* C99 6.2.5: a float literal with the imaginary suffix bit
             * (lexer int_suffix bit3, carried in node->flags) is a complex
             * value: element float for f/F, double otherwise (l/L long
             * double is modeled as double).  The value is the imaginary
             * part (0 + v*i). */
            uint8_t fsuf = (uint8_t)(node->flags & 0xFF);
            uint8_t dwc = (uint8_t)((node->flags >> 8) & 3);
            if (dwc) {
                /* C23 decimal literal (df/dd/dl): BID pattern in
                 * node->dec_idx; type is the decimal width's object. */
                res = dwc == 1 ? type_float(ctx->perm_arena) : type_double(ctx->perm_arena);
                if (res) {
                    res->is_decimal = true;
                    res->dec_width = dwc == 1 ? 32 : dwc == 2 ? 64 : 128;
                }
            } else if (fsuf & 8) {
                /* Sprint 1430: Qi / f128i is _Complex _Float128. */
                bool quad_el = (fsuf & 128) || ((fsuf & 32) && !(fsuf & 1));
                TypeInfo *el = (fsuf & 1) && !quad_el ? type_float(ctx->perm_arena) :
                                            type_double(ctx->perm_arena);
                if (el && quad_el) el->is_float128 = true;
                else if (el && (fsuf & 2) && !zc_long_double_is_double(ctx->compiler))
                    el->is_long_double = true; /* 734: 1.0iL is _Complex long double */
                res = type_new(ctx->perm_arena);
                if (res) {
                    res->kind = TYPE_KIND_COMPLEX;
                    res->details.array.base = el;
                    res->details.array.count = 2;
                }
            } else if (fsuf & 32 && !(fsuf & 1)) {
                /* __float128 literal via Q/q suffix (GCC extension): the
                 * 16-byte __float128 object model (value in the low 8 bytes).
                 * Bit 5 (0x20) is set by the lexer for `6.0Q`/`6.0q`;
                 * bit 0 (0x01) would indicate _Float32 (`1.0f32`), which is
                 * handled by the fsuf & 1 branch below. */
                res = type_double(ctx->perm_arena);
                if (res) res->is_float128 = true;
            } else if (fsuf & 128) {
                /* C23 _Float128/_Float64x (Sprint 160): the 16-byte
                 * __float128 object model (value in the low 8 bytes). */
                res = type_double(ctx->perm_arena);
                if (res) res->is_float128 = true;
            } else if (fsuf & 64) {
                /* C23 _Float64/_Float32x (Sprint 160): double.  Must be
                 * checked before the plain-f bit - `42.0f64`/`42.0f32x`
                 * carry bit1 (f) together with the width bit. */
                res = type_double(ctx->perm_arena);
            } else if (fsuf & 4) {
                /* GNU __bf16 literal (`1.5bf16` / `1.5f16b`): 2-byte
                 * bfloat16 (bit 2 of the float suffix). */
                res = type_ushort(ctx->perm_arena);
                if (res) res->is_bf16 = true;
            } else if (fsuf & 16) {
                /* C23 _Float16 literal (`1.5f16` / `1.5F16`): 2-byte binary16.
                 * Must be checked before plain-f (f16 carries bit0 + bit4). */
                res = type_ushort(ctx->perm_arena);
                if (res) res->is_half = true;
            } else if (fsuf & 1) {
                /* bit5 = _Float32 and plain f/F map to float. The
                 * _Float32 spelling keeps its flag: it is not
                 * default-promoted in variadic calls. */
                res = type_float(ctx->perm_arena);
                if ((fsuf & 32) && res) res->is_float32 = true;
            } else {
                res = type_double(ctx->perm_arena);
                /* Internal arithmetic stays double-width, but an l/L
                 * literal needs the same ABI type as a declared long double. */
                if (res && (fsuf & 2) && !zc_long_double_is_double(ctx->compiler)) {
                    res->is_long_double = true;
                }
            }
            break;
        }
        case NODE_STRING: {
            TypeInfo *elem_t = (node->flags & NODE_STRING_UTF16) ? type_ushort(ctx->perm_arena) :
                (node->flags & NODE_FLAG_WIDE) ?
                (node->flags & NODE_STRING_UNSIGNED ? type_uint(ctx->perm_arena) : type_int(ctx->perm_arena)) : type_plain_char(ctx->perm_arena, zc_plain_char_unsigned(ctx->compiler));
            res = type_pointer_to(ctx->perm_arena, elem_t);
            break;
        }
        case NODE_BOOL:
            res = type_bool(ctx->perm_arena);
            break;
        case NODE_NULLPTR: {
            TypeInfo *v = type_void(ctx->perm_arena);
            res = type_pointer_to(ctx->perm_arena, v);
            break;
        }
        default:
            expr_error(ctx, node, "unknown literal node tag %u", node->tag);
            return NULL;
    }

    if (res) {
        expr_node_set_type(ctx, node, res);
    }
    return res;
}

TypeInfo *expr_handle_identifier(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    const char *name = node->s.str;
    if (!name) {
        expr_error(ctx, node, "identifier node missing symbol name");
        return NULL;
    }

    Symbol *sym = scope_lookup(ctx->current_scope, name);
    if (!sym) {
        if (strcmp(name, "__func__") == 0 || strcmp(name, "__PRETTY_FUNCTION__") == 0 ||
            strcmp(name, "__FUNCTION__") == 0) {
            /* __func__ / __PRETTY_FUNCTION__ / __FUNCTION__ are implicitly
             * declared as static const char[] (pointer to the function-
             * name string). */
            TypeInfo *res = type_pointer_to(ctx->perm_arena, type_plain_char(ctx->perm_arena, zc_plain_char_unsigned(ctx->compiler)));
            expr_node_set_type(ctx, node, res);
            return res;
        }
        if (strcmp(name, "__builtin_alloca") == 0 || strcmp(name, "alloca") == 0) {
            TypeInfo *ret = type_pointer_to(ctx->perm_arena, type_void(ctx->perm_arena));
            TypeInfo *res = type_function(ctx->perm_arena, ret, NULL, 0, true);
            expr_node_set_type(ctx, node, res);
            return res;
        }
        if (strcmp(name, "__real") == 0 || strcmp(name, "__real__") == 0 ||
            strcmp(name, "__imag") == 0 || strcmp(name, "__imag__") == 0) {
            /* GNU complex part extractors: __real(E) / __real__(E).
             * Lowered to a part load of the complex operand; the value
             * model is the double-width FP model. */
            TypeInfo *res = type_function(ctx->perm_arena, type_double(ctx->perm_arena),
                                          NULL, 0, true);
            expr_node_set_type(ctx, node, res);
            return res;
        }
        if (strncmp(name, "__builtin_", 10) == 0 ||
            strncmp(name, "__sync_", 7) == 0 ||
            strncmp(name, "__atomic_", 9) == 0 ||
            strncmp(name, "__zerocc_", 9) == 0) {
            TypeInfo *ret = type_builtin_libc_return(
                        ctx->perm_arena, name, zc_long_double_is_double(ctx->compiler),
                        ctx->compiler->is_win64_abi);
            if (!ret) ret = type_int(ctx->perm_arena);
            TypeInfo *res = type_function(ctx->perm_arena, ret, NULL, 0, !type_builtin_is_libm(name));
            expr_node_set_type(ctx, node, res);
            return res;
        }
        if (strcmp(name, "__alignof__") == 0 || strcmp(name, "_Alignof") == 0 ||
            strcmp(name, "__builtin_alignof") == 0) {
            /* C99 6.5.3.4 builtin: __alignof__(E) = alignment of E's type. */
            TypeInfo *res = type_function(ctx->perm_arena, type_int(ctx->perm_arena), NULL, 0, true);
            expr_node_set_type(ctx, node, res);
            return res;
        }
        /* "did you mean" against every visible symbol in the scope chain
         * (same policy as the visitor's NODE_IDENT check). */
        const char *names[1024];
        size_t n = scope_chain_names(ctx->current_scope, names, 1024);
        const char *sugg = diag_best_match(name, strlen(name), names, n);
        if (sugg) {
            expr_error(ctx, node,
                       "use of undeclared identifier '%s'; did you mean '%s'?",
                       name, sugg);
        } else {
            expr_error(ctx, node, "use of undeclared identifier '%s'", name);
        }
        return NULL;
    }

    TypeInfo *res = sym->type;
    if (res) {
        expr_node_set_type(ctx, node, res);
    }
    return res;
}

TypeInfo *expr_handle_unary(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *operand = expr_get_node(ctx, node->left);
    if (!operand) {
        expr_error(ctx, node, "unary operator missing operand");
        return NULL;
    }

    TypeInfo *op_type = expr_handle_expression(ctx, operand);
    if (!op_type) {
        return NULL;
    }

    uint32_t op = node->aux.op;
    TypeInfo *res = NULL;

    switch (op) {
        case '&':
        case TK_AMP: {
            /* Address-of operator (&): operand must be an lvalue or function */
            if (!expr_is_lvalue(ctx, operand) && !type_is_function(op_type)) {
                expr_error(ctx, node, "cannot take the address of an rvalue");
                return NULL;
            }
            res = type_pointer_to(ctx->perm_arena, op_type);
            break;
        }
        case '*':
        case TK_STAR: {
            /* Dereference operator (*): operand must be a pointer, array, or function designator */
            if (type_is_pointer(op_type)) {
                res = op_type->details.pointer.base;
            } else if (type_is_array(op_type)) {
                res = op_type->details.array.base;
            } else if (op_type && op_type->kind == TYPE_KIND_FUNCTION) {
                res = (TypeInfo *)op_type;
            } else {
                expr_error(ctx, node, "indirection requires pointer operand");
                return NULL;
            }
            break;
        }
        case '+':
        case TK_PLUS:
        case '-':
        case TK_MINUS: {
            /* Unary plus and minus: arithmetic operand, or a GNU vector
             * (element-wise; the result keeps the vector type). */
            if (type_is_vector(op_type)) {
                res = (TypeInfo *)op_type;
            } else if (op_type && op_type->kind == TYPE_KIND_COMPLEX) {
                res = (TypeInfo *)op_type; /* Sprint 480: complex negate/plus keep the type */
            } else if (type_is_arithmetic(op_type)) {
                res = type_promote(ctx->perm_arena, op_type);
            } else {
                expr_error(ctx, node, "unary arithmetic operator requires arithmetic operand");
                return NULL;
            }
            break;
        }
        case '!':
        case TK_BANG: {
            /* Logical NOT: operand must be scalar (arithmetic, pointer, or complex) */
            if (!type_is_scalar(op_type)) {
                expr_error(ctx, node, "logical NOT requires scalar operand");
                return NULL;
            }
            res = type_int(ctx->perm_arena);
            break;
        }
        case '~':
        case TK_TILDE: {
            /* Bitwise NOT: integer operand, GNU vector (element-wise),
             * or complex operand (GNU complex conjugate: keeps the complex type). */
            if (type_is_vector(op_type) || (op_type && op_type->kind == TYPE_KIND_COMPLEX)) {
                res = (TypeInfo *)op_type;
            } else if (type_is_integer(op_type)) {
                res = type_promote(ctx->perm_arena, op_type);
            } else {
                expr_error(ctx, node, "bitwise NOT requires integer operand");
                return NULL;
            }
            break;
        }
        case TK_INC:
        case TK_DEC: {
            /* Increment and decrement (prefix and postfix): operand must be modifiable lvalue */
            if (!expr_is_lvalue(ctx, operand)) {
                expr_error(ctx, node, "expression is not assignable");
                return NULL;
            }
            if ((op_type->modifiers & TYPE_MOD_CONST) != 0) {
                expr_error(ctx, node, "cannot modify const-qualified operand");
                return NULL;
            }
            if (!type_is_arithmetic(op_type) && !type_is_pointer(op_type) &&
                op_type->kind != TYPE_KIND_COMPLEX) {
                expr_error(ctx, node, "increment/decrement operand must be arithmetic or pointer");
                return NULL;
            }
            res = op_type;
            break;
        }
        default:
            expr_error(ctx, node, "unsupported unary operator %u", op);
            return NULL;
    }

    if (res) {
        expr_node_set_type(ctx, node, res);
    }
    return res;
}

TypeInfo *expr_handle_binary(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *lhs = expr_get_node(ctx, node->left);
    ZeroCCASTNode *rhs = expr_get_node(ctx, node->right);
    if (!lhs || !rhs) {
        expr_error(ctx, node, "binary operator missing operand");
        return NULL;
    }

    TypeInfo *lt = expr_handle_expression(ctx, lhs);
    TypeInfo *rt = expr_handle_expression(ctx, rhs);
    if (!lt || !rt) {
        return NULL;
    }

    uint32_t op = node->aux.op;
    TypeInfo *res = promote_binary(op, lt, rt, ctx->perm_arena, ctx->diags);
    if (!res) {
        expr_error(ctx, node, "invalid operands to binary operator %u", op);
        return NULL;
    }

    expr_node_set_type(ctx, node, res);
    return res;
}

TypeInfo *expr_handle_assignment(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *lhs = expr_get_node(ctx, node->left);
    ZeroCCASTNode *rhs = expr_get_node(ctx, node->right);
    if (!lhs || !rhs) {
        expr_error(ctx, node, "assignment operator missing operand");
        return NULL;
    }

    TypeInfo *lt = expr_handle_expression(ctx, lhs);
    TypeInfo *rt = expr_handle_expression(ctx, rhs);
    if (!lt || !rt) {
        return NULL;
    }

    /* Left operand must be an lvalue */
    if (!expr_is_lvalue(ctx, lhs)) {
        expr_error(ctx, node, "expression is not assignable");
        return NULL;
    }

    /* Left operand must not be const */
    if ((lt->modifiers & TYPE_MOD_CONST) != 0) {
        expr_error(ctx, node, "cannot assign to const-qualified variable");
        return NULL;
    }

    uint32_t op = node->aux.op;

    if (op == EXPR_TK_ASSIGN || op == '=') {
        /* Simple assignment = */
        if (!type_compatible_assign(lt, rt) && !expr_empty_asm_pointer_tie(ctx, node, lt, rt)) {
            expr_error(ctx, node, "incompatible types in assignment");
            return NULL;
        }
    } else {
        /* Compound assignment: +=, -=, *=, etc. */
        uint32_t underlying_op = 0;
        switch (op) {
            case TK_ADD_ASSIGN: underlying_op = '+'; break;
            case TK_SUB_ASSIGN: underlying_op = '-'; break;
            case TK_MUL_ASSIGN: underlying_op = '*'; break;
            case TK_DIV_ASSIGN: underlying_op = '/'; break;
            case TK_MOD_ASSIGN: underlying_op = '%'; break;
            case TK_AND_ASSIGN: underlying_op = '&'; break;
            case TK_OR_ASSIGN:  underlying_op = '|'; break;
            case TK_XOR_ASSIGN: underlying_op = '^'; break;
            case TK_SHL_ASSIGN: underlying_op = TOK_SHL; break;
            case TK_SHR_ASSIGN: underlying_op = TOK_SHR; break;
            default:
                expr_error(ctx, node, "unknown compound assignment operator %u", op);
                return NULL;
        }

        TypeInfo *op_res = promote_binary(underlying_op, lt, rt, ctx->perm_arena, ctx->diags);
        if (!op_res) {
            expr_error(ctx, node, "invalid operands to compound assignment %u", op);
            return NULL;
        }

        if (!type_compatible_assign(lt, op_res)) {
            expr_error(ctx, node, "incompatible types in compound assignment");
            return NULL;
        }
    }

    expr_node_set_type(ctx, node, lt);
    return lt;
}

/* GNU `__real__ E` / `__imag__ E` on a real arithmetic E (GCC accepts it;
 * glibc <tgmath.h> relies on it). The call node is rewritten in place:
 * __real__ becomes E itself (so it stays an lvalue), __imag__ becomes
 * `(T)(E, 0)`, reusing the callee node as the comma. Returns false for any other operand. */
bool sem_rewrite_real_part(SemContext *ctx, ZeroCCASTNode *node, TypeInfo *arg_t, bool is_imag) {
    if (!arg_t || arg_t->kind == TYPE_KIND_COMPLEX || !type_is_arithmetic(arg_t)) return false;
    ZeroCCASTNode *arg = expr_get_node(ctx, node->right);
    ZeroCCASTNode *zero = expr_get_node(ctx, node->left);
    if (!arg || !zero || arg->next != AST_NULL) return false;
    if (!is_imag) {
        ASTRef next = node->next;
        *node = *arg;
        node->next = next;
        return true;
    }
    /* `(T)(E, 0)`: the cast converts correctly for every real type, long
     * double included, and is not an lvalue. Arena chunks never move, so
     * `node` stays valid. */
    ASTRef int_ref = zero_cc_ast_alloc_node(ctx->ast_arena, NODE_INT);
    ZeroCCASTNode *int_zero = expr_get_node(ctx, int_ref);
    if (!int_zero) return false;
    int_zero->line = zero->line;
    int_zero->col = zero->col;
    expr_node_set_type(ctx, int_zero, type_int(ctx->perm_arena));
    zero->tag = NODE_COMMA;
    zero->flags = 0;
    zero->left = node->right;
    zero->right = int_ref;
    memset(&zero->aux, 0, sizeof(zero->aux));
    expr_node_set_type(ctx, zero, type_int(ctx->perm_arena));
    node->tag = NODE_CAST;
    node->right = AST_NULL;
    return true;
}

TypeInfo *expr_handle_call(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *callee = expr_get_node(ctx, node->left);
    if (!callee) {
        expr_error(ctx, node, "function call missing callee");
        return NULL;
    }

    /* gnu89 implicit function declaration (see sem_implicit_fn_decl):
     * a call through an undeclared identifier gets an implicit
     * `int name(...)` declaration at the call site, with a warning -
     * matching GCC's default (-Wimplicit-function-declaration). */
    if (callee->tag == NODE_IDENT && callee->s.str) {
        (void)sem_implicit_fn_decl(ctx, callee->line, callee->col, callee->s.str);
    }

    TypeInfo *callee_t = expr_handle_expression(ctx, callee);
    if (!callee_t) {
        return NULL;
    }

    /* Callee must be a function or pointer to function */
    TypeInfo *fn_t = NULL;
    if (type_is_function(callee_t)) {
        fn_t = callee_t;
    } else if (type_is_pointer(callee_t) && callee_t->details.pointer.base &&
               type_is_function(callee_t->details.pointer.base)) {
        fn_t = callee_t->details.pointer.base;
    } else {
        expr_error(ctx, node, "called object is not a function or function pointer");
        return NULL;
    }

    /* Analyze and count arguments */
    size_t arg_count = 0;
    TypeInfo *first_arg_t = NULL;
    TypeInfo *second_arg_t = NULL;
    TypeInfo *vec_arg_t = NULL;
    ASTRef arg_ref = node->right;
    while (arg_ref != AST_NULL) {
        ZeroCCASTNode *arg_node = expr_get_node(ctx, arg_ref);
        if (!arg_node) break;

        TypeInfo *arg_t = expr_handle_expression(ctx, arg_node);
        if (!arg_t) {
            return NULL;
        }
        if (arg_count == 0) {
            first_arg_t = arg_t;
        }
        if (arg_count == 1) {
            second_arg_t = arg_t;
        }
        if (type_is_vector(arg_t)) {
            vec_arg_t = arg_t;
        }

        /* Check parameter type match if within declared parameter count */
        if (arg_count < fn_t->details.function.param_cnt) {
            TypeInfo *param_t = fn_t->details.function.params[arg_count];
            if (!type_compatible_assign(param_t, arg_t)) {
                expr_error(ctx, arg_node, "passing incompatible type for argument %zu of function call", arg_count + 1);
                return NULL;
            }
        }

        arg_count++;
        arg_ref = arg_node->next;
    }

    /* GNU part extractors require a complex operand: `__real(E)` /
     * `__imag(E)` on a non-complex value is a constraint violation
     * (GCC: "__real applied to a non-complex value").  Reject cleanly
     * instead of lowering a scalar temp as an address (segfault). */
    if (callee->tag == NODE_IDENT && callee->s.str &&
        (strcmp(callee->s.str, "__real") == 0 || strcmp(callee->s.str, "__real__") == 0 ||
         strcmp(callee->s.str, "__imag") == 0 || strcmp(callee->s.str, "__imag__") == 0)) {
        bool is_imag = callee->s.str[2] == 'i';
        if (sem_rewrite_real_part(ctx, node, first_arg_t, is_imag)) {
            if (is_imag) expr_node_set_type(ctx, node, first_arg_t);
            return first_arg_t;
        }
        if (!first_arg_t || first_arg_t->kind != TYPE_KIND_COMPLEX) {
            expr_error(ctx, node, "'%s' applied to a non-complex value", callee->s.str);
            return NULL;
        }
    }

    /* Verify argument count — only against prototype types; no-prototype
     * declarations (empty parens, implicit) constrain nothing (C99 6.7.5.3). */
    if (fn_t->details.function.is_prototype &&
        !(callee && callee->tag == NODE_IDENT &&
          sem_is_generic_atomic_builtin(callee->s.str))) {
        if (fn_t->details.function.is_variadic) {
            if (arg_count < fn_t->details.function.param_cnt) {
                expr_error(ctx, node, "too few arguments to function call (expected at least %zu, have %zu)",
                           fn_t->details.function.param_cnt, arg_count);
                return NULL;
            }
        } else {
            if (arg_count != fn_t->details.function.param_cnt) {
                expr_error(ctx, node, "argument count mismatch in function call (expected %zu, have %zu)",
                           fn_t->details.function.param_cnt, arg_count);
                return NULL;
            }
        }
    }

    TypeInfo *res = fn_t->details.function.ret;
    if (!res) {
        res = type_void(ctx->perm_arena);
    }

    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        (strcmp(callee->s.str, "__real") == 0 || strcmp(callee->s.str, "__real__") == 0 ||
         strcmp(callee->s.str, "__imag") == 0 || strcmp(callee->s.str, "__imag__") == 0)) {
        if (first_arg_t && first_arg_t->kind == TYPE_KIND_COMPLEX && first_arg_t->details.array.base) {
            res = first_arg_t->details.array.base;
        }
    }

    /* Sprint 1430: conj/creal/cimag (and __builtin_ forms) keep the
     * argument's complex/element type; the implicit declaration
     * otherwise types a _Complex _Float128 result as complex double
     * and consumers load its parts through the double model. */
    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        first_arg_t && first_arg_t->kind == TYPE_KIND_COMPLEX) {
        const char *bn = callee->s.str;
        if (strncmp(bn, "__builtin_", 10) == 0) bn += 10;
        if (!strcmp(bn, "conj") || !strcmp(bn, "conjf") || !strcmp(bn, "conjl"))
            res = first_arg_t;
        else if ((!strcmp(bn, "creal") || !strcmp(bn, "crealf") || !strcmp(bn, "creall") ||
                  !strcmp(bn, "cimag") || !strcmp(bn, "cimagf") || !strcmp(bn, "cimagl")) &&
                 first_arg_t->details.array.base)
            res = first_arg_t->details.array.base;
    }
    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        !strcmp(callee->s.str, "__builtin_complex") && first_arg_t && second_arg_t &&
        type_is_arithmetic(first_arg_t) && type_is_arithmetic(second_arg_t)) {
        TypeInfo *el = NULL;
        if (first_arg_t->is_float128 || second_arg_t->is_float128) {
            el = type_double(ctx->perm_arena);
            if (el) el->is_float128 = true;
        } else {
            el = type_common_arithmetic_type(ctx->perm_arena, first_arg_t, second_arg_t);
        }
        if (el) res = type_complex(ctx->perm_arena, el);
    }

    /* __builtin_shuffle(a, b), __builtin_shufflevector(a, b, ...), and __builtin_zerocc_v*(a, ...) yield the
     * first vector operand's type rather than the implicit int fallback. */
    if (arg_count >= 1 &&
        callee && callee->tag == NODE_IDENT && callee->s.str &&
        (((arg_count == 2 && strcmp(callee->s.str, "__builtin_shuffle") == 0) ||
          (arg_count >= 2 && strcmp(callee->s.str, "__builtin_shufflevector") == 0)) ||
         (strncmp(callee->s.str, "__builtin_zerocc_v", 18) == 0 &&
          !(strlen(callee->s.str) >= 5 && strcmp(callee->s.str + strlen(callee->s.str) - 5, "_mask") == 0)))) {
        if (first_arg_t && type_is_vector(first_arg_t)) {
            if (strcmp(callee->s.str, "__builtin_shufflevector") == 0 && first_arg_t->details.array.base) {
                size_t elsz = type_size(first_arg_t->details.array.base);
                size_t n_indices = (arg_count >= 2) ? (arg_count - 2) : 0;
                size_t total_sz = n_indices * elsz;
                if (total_sz > 0 && total_sz != type_size(first_arg_t)) {
                    res = type_vector(ctx->perm_arena, first_arg_t->details.array.base, total_sz);
                } else {
                    res = first_arg_t;
                }
            } else {
                res = first_arg_t;
            }
        } else if (vec_arg_t) {
            res = vec_arg_t;
        }
    }

    /* __builtin_zerocc_v* forms with no vector argument at all (the maskz
     * loads, which take only a mask and a pointer) yield the enclosing
     * function's vector return type, like the SVE builtins below. */
    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        strncmp(callee->s.str, "__builtin_zerocc_v", 18) == 0 &&
        !(strlen(callee->s.str) >= 5 && strcmp(callee->s.str + strlen(callee->s.str) - 5, "_mask") == 0) &&
        !(first_arg_t && type_is_vector(first_arg_t)) && !vec_arg_t &&
        ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
        res = ctx->current_fn_ret_type;
    }

    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        strncmp(callee->s.str, "__builtin_zerocc_sve_", 21) == 0) {
        if (strcmp(callee->s.str, "__builtin_zerocc_sve_red") == 0) {
            /* Scalar reduction: kind (arg 1) picks float/double (6..8,
             * esz arg 0), unsigned (1,4,5), else signed. */
            ZeroCCASTNode *a0 = expr_get_node(ctx, node->right);
            ZeroCCASTNode *a1 = a0 ? expr_get_node(ctx, a0->next) : NULL;
            int64_t esz = (a0 && a0->tag == NODE_INT) ? a0->int_val : 2;
            int64_t kind = (a1 && a1->tag == NODE_INT) ? a1->int_val : 0;
            res = (kind >= 6) ? (esz == 3 ? type_double(ctx->perm_arena)
                                          : type_float(ctx->perm_arena))
                  : (kind == 1 || kind == 4 || kind == 5)
                      ? type_ulong(ctx->perm_arena)
                      : type_long(ctx->perm_arena);
        } else if (strcmp(callee->s.str, "__builtin_zerocc_sve_cnt") == 0) {
            res = type_ulong(ctx->perm_arena);
        } else if (strcmp(callee->s.str, "__builtin_zerocc_sve_st1") == 0) {
            res = type_void(ctx->perm_arena);
        } else if (strcmp(callee->s.str, "__builtin_zerocc_sve_ptrue") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_sve_pfalse") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_sve_plog") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_sve_while") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_sve_cmp") == 0) {
            /* SVE predicate definitions return svbool_t, a 64-byte vector under -msve. */
            if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                res = ctx->current_fn_ret_type;
            }
        } else if (strcmp(callee->s.str, "__builtin_zerocc_sve_ptrue") != 0 &&
                   strcmp(callee->s.str, "__builtin_zerocc_sve_pfalse") != 0 &&
                   strcmp(callee->s.str, "__builtin_zerocc_sve_while") != 0 &&
                   strcmp(callee->s.str, "__builtin_zerocc_sve_cmp") != 0 &&
                   strcmp(callee->s.str, "__builtin_zerocc_sve_cnt") != 0 &&
                   strcmp(callee->s.str, "__builtin_zerocc_sve_red") != 0) {
            if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                res = ctx->current_fn_ret_type;
            } else if (vec_arg_t) {
                res = vec_arg_t;
            }
        }
    }

    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        strncmp(callee->s.str, "__builtin_zerocc_rvv_", 21) == 0) {
        if (strcmp(callee->s.str, "__builtin_zerocc_rvv_vfmv_f_s") == 0) {
            res = type_float(ctx->perm_arena);
        } else if (strcmp(callee->s.str, "__builtin_zerocc_rvv_vse") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_rvv_vsse") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_rvv_vsuxei") == 0) {
            res = type_void(ctx->perm_arena);
        } else if (strcmp(callee->s.str, "__builtin_zerocc_rvv_vsetvl") == 0 ||
                   strcmp(callee->s.str, "__builtin_zerocc_rvv_vmv_x_s") == 0) {
            res = type_ulong(ctx->perm_arena);
        } else {
            if (ctx->current_fn_ret_type && type_is_vector(ctx->current_fn_ret_type)) {
                res = ctx->current_fn_ret_type;
            } else if (vec_arg_t) {
                res = vec_arg_t;
            }
        }
    }

    /* Sprint 579: __atomic_load_n/exchange_n/fetch_* on a _Complex
     * pointee yield that complex type, not the implicit int fallback
     * (consumers converted the address-form result as a scalar).
     * Scoped to complex pointees; scalar forms keep prior typing. */
    if (callee && callee->tag == NODE_IDENT && callee->s.str &&
        first_arg_t && type_is_pointer(first_arg_t) &&
        first_arg_t->details.pointer.base &&
        first_arg_t->details.pointer.base->kind == TYPE_KIND_COMPLEX &&
        (strcmp(callee->s.str, "__atomic_load_n") == 0 ||
         strcmp(callee->s.str, "__atomic_exchange_n") == 0 ||
         strncmp(callee->s.str, "__atomic_fetch_", 15) == 0 ||
         strncmp(callee->s.str, "__sync_fetch_and_", 17) == 0 ||
         strcmp(callee->s.str, "__sync_lock_test_and_set") == 0)) {
        res = first_arg_t->details.pointer.base;
    }

    if (res) {
        (void)expr_complete_record(ctx, res);
        if (type_is_pointer(res))
            (void)expr_complete_record(ctx, res->details.pointer.base);
    }

    expr_node_set_type(ctx, node, res);
    return res;
}

TypeInfo *expr_handle_cast(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *expr = expr_get_node(ctx, node->left);
    if (!expr) {
        expr_error(ctx, node, "cast expression missing operand");
        return NULL;
    }

    TypeInfo *src_t = expr_handle_expression(ctx, expr);
    if (!src_t) {
        return NULL;
    }

    /* Target type is retrieved from node or default to int */
    TypeInfo *dst_t = expr_node_type(ctx, node);
    if (!dst_t) {
        dst_t = type_int(ctx->perm_arena);
    }

    if (!type_can_cast(src_t, dst_t)) {
        expr_error(ctx, node, "cannot cast expression of given type to target type");
        return NULL;
    }

    expr_node_set_type(ctx, node, dst_t);
    return dst_t;
}

TypeInfo *expr_handle_va_arg(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *ap_expr = expr_get_node(ctx, node->left);
    if (!ap_expr) {
        expr_error(ctx, node, "va_arg missing va_list argument");
        return NULL;
    }

    /* First argument must be a va_list (pointer type) */
    TypeInfo *ap_t = expr_handle_expression(ctx, ap_expr);
    if (!ap_t) {
        return NULL;
    }

    /* Accept pointer, array, or typedef that resolves to pointer */
    /* For now, accept any type since va_list can be typedef'd */
    /* A proper implementation would check if it's typedef'd to a pointer */

    /* Get the target type from aux.step (parsed TypeInfo*) or aux.extra (type tag) */
    TypeInfo *target_t = NULL;
    if (node->aux.extra == 0 && node->aux.step > 0) {
        target_t = (TypeInfo *)arena_index_to_ptr(ctx->perm_arena, (size_t)(node->aux.step - 1));
    }
    if (!target_t) {
        switch (node->aux.extra) {
            case 1: target_t = type_int(ctx->perm_arena); break;    /* int */
            case 2: target_t = type_plain_char(ctx->perm_arena, zc_plain_char_unsigned(ctx->compiler)); break;   /* char */
            case 3: target_t = type_double(ctx->perm_arena); break; /* double */
            case 4: target_t = type_float(ctx->perm_arena); break;  /* float */
            default: target_t = type_int(ctx->perm_arena); break;   /* default to int */
        }
    }

    /* Sprint 1430 residual: variadic _Complex _Float128 placement is
     * excluded ABI work; diagnose instead of miscompiling. */
    if (ctx->compiler && ctx->compiler->tgt.isa == ISA_X86_64 && target_t &&
        target_t->kind == TYPE_KIND_COMPLEX && target_t->details.array.base &&
        target_t->details.array.base->is_float128) {
        expr_error(ctx, node,
                   "_Complex _Float128 parameter/return is not supported on x86-64");
    }
    /* The result type is the target type */
    expr_node_set_type(ctx, node, target_t);
    return target_t;
}

TypeInfo *expr_handle_va_start(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *ap_expr = expr_get_node(ctx, node->left);
    if (!ap_expr) {
        expr_error(ctx, node, "va_start missing va_list argument");
        return NULL;
    }

    /* First argument must be a va_list (pointer type) */
    TypeInfo *ap_t = expr_handle_expression(ctx, ap_expr);
    if (!ap_t) {
        return NULL;
    }

    /* Second argument is the last fixed parameter (used for context, not value, optional in C23) */
    if (node->right != AST_NULL) {
        ZeroCCASTNode *last_expr = expr_get_node(ctx, node->right);
        if (!last_expr) {
            expr_error(ctx, node, "va_start missing last parameter");
            return NULL;
        }
    }

    /* The result type is void (it's a statement expression) */
    expr_node_set_type(ctx, node, type_void(ctx->perm_arena));
    return type_void(ctx->perm_arena);
}

/* Refresh a forward record snapshot before using its fields or size. A
 * pointer to that snapshot may have been captured in another field table
 * before the definition arrived. Update the shared details, preserving the
 * qualifiers of this particular TypeInfo. */
bool expr_complete_record(SemContext *ctx, TypeInfo *record) {
    if (!ctx->compiler || !type_is_struct_or_union(record) ||
        !record->details.record.tag || record->details.record.field_count != 0)
        return false;
    ZeroCCType *zt = zero_cc_find_struct(ctx->compiler, record->details.record.tag);
    if (!zt || zt->member_count == 0) return false;
    TypeInfo *full = zero_cc_type_to_typeinfo(ctx->perm_arena, *zt);
    if (!full || full->kind != record->kind || full->details.record.field_count == 0)
        return false;
    record->details = full->details;
    return true;
}

/* C99 6.7.3p8: qualifiers on an array type apply to the element type,
 * not the array type itself; propagate through nested array dimensions. */
static TypeInfo *expr_apply_member_qualifiers(Arena *arena, TypeInfo *t,
                                              uint32_t quals) {
    if (!t || !quals) return t;
    if (t->kind == TYPE_KIND_ARRAY && t->details.array.base) {
        TypeInfo *new_base = expr_apply_member_qualifiers(
            arena, t->details.array.base, quals);
        if (new_base == t->details.array.base) return t;
        TypeInfo *copy = type_new(arena);
        *copy = *t;
        copy->details.array.base = new_base;
        return copy;
    }
    if ((t->modifiers & quals) == quals) return t;
    TypeInfo *copy = type_new(arena);
    *copy = *t;
    copy->modifiers |= quals;
    return copy;
}

TypeInfo *expr_handle_member(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *target = expr_get_node(ctx, node->left);
    if (!target) {
        expr_error(ctx, node, "member access missing target");
        return NULL;
    }

    TypeInfo *target_t = expr_handle_expression(ctx, target);
    if (!target_t) {
        return NULL;
    }

    bool is_arrow = (node->flags & NODE_MEMBER_IS_ARROW) != 0;

    /* If arrow -> target must be pointer to struct/union */
    TypeInfo *struct_t = NULL;
    if (is_arrow) {
        if (target_t->kind == TYPE_KIND_ARRAY && target_t->details.array.base) {
            /* Array decay (C99 6.5.2.1): `d->x` on array `d` decays to `(&d[0])->x` */
            struct_t = target_t->details.array.base;
        } else if (!type_is_pointer(target_t) || !target_t->details.pointer.base) {
            expr_error(ctx, node, "member reference type is not a pointer");
            return NULL;
        } else {
            struct_t = target_t->details.pointer.base;
        }
    } else {
        struct_t = target_t;
    }

    if (struct_t->kind != TYPE_KIND_STRUCT && struct_t->kind != TYPE_KIND_UNION) {
        expr_error(ctx, node, "member reference base is not a structure or union");
        return NULL;
    }

    /* Field lookup from tag / struct definition in symbol table */
    TypeInfo *member_t = NULL;
    /* s.str is clobbered by the aux.alt offset store below; keep the name in
     * member_name so re-analysis of the same node still sees it. */
    if (!node->member_name) node->member_name = node->s.str;
    const char *member_name = node->member_name;
    size_t member_offset = 0;

    if (struct_t->details.record.tag) {
        Symbol *sym = scope_lookup(ctx->current_scope, struct_t->details.record.tag);
        if (sym && sym->type) {
            member_t = sym->type;
        }
        if (expr_complete_record(ctx, struct_t)) member_t = NULL;
    }

    /* Try to find field by name in struct fields */
    if (struct_t->details.record.fields && member_name) {
        struct StructField *fld = type_find_field_info(struct_t, member_name);
        if (fld) {
            member_t = fld->type;
            member_offset = fld->offset;
            if (fld->is_bitfield) {
                node->flags |= NODE_MEMBER_IS_BITFIELD;
                node->aux.step = ((uint32_t)fld->bit_offset) |
                                 (((uint32_t)fld->bit_width) << 8) |
                                 (((uint32_t)(fld->is_signed ? 1 : 0)) << 16) |
                                 (((uint32_t)(fld->sso_be ? 1 : 0)) << 17) |
                                 (((uint32_t)(fld->sso_unit & 0xF)) << 18) |
                                 /* bit 22: declared type is _Bool (member_t
                                  * promotes to int below, but assignment
                                  * conversion is to _Bool, not masking) */
                                 (((uint32_t)(member_t &&
                                               member_t->kind == TYPE_KIND_BOOL
                                                   ? 1 : 0)) << 22);
                /* C11 6.3.1.1p2: integer promotions apply to bit-fields:
                 * if int can represent all values, promote to int;
                 * otherwise if unsigned int can represent all values, promote to unsigned int. */
                if (fld->bit_width < 32 || (fld->bit_width == 32 && fld->is_signed)) {
                    member_t = type_int(ctx->perm_arena);
                } else if (fld->bit_width == 32 && !fld->is_signed) {
                    member_t = type_uint(ctx->perm_arena);
                }
            }
        } else {
            /* A field table exists but has no such member: C99 6.5.2.1p3
             * constraint violation.  (Previously silently defaulted to
             * int, so `p.y2 = 2` on a field-less struct compiled and the
             * write went to offset 0 — a miscompile.) */
            const char *tag_or_struct = struct_t->details.record.tag ?
                                        struct_t->details.record.tag : "struct";
            const char *names[128];
            size_t nn = 0;
            for (size_t fi = 0; fi < struct_t->details.record.field_count && nn < 128; fi++) {
                if (struct_t->details.record.fields[fi].name) names[nn++] = struct_t->details.record.fields[fi].name;
            }
            const char *sugg = diag_best_match(member_name, strlen(member_name), names, nn);
            if (sugg) {
                expr_error(ctx, node, "'%s' has no member named '%s'; did you mean '%s'?",
                           tag_or_struct, member_name, sugg);
            } else {
                expr_error(ctx, node, "'%s' has no member named '%s'",
                           tag_or_struct, member_name);
            }
            return NULL;
        }
    }

    if (!member_t) {
        /* No field table recorded (incomplete/late struct info): keep the
         * legacy lenient default rather than a false positive. */
        member_t = type_int(ctx->perm_arena);
    }

    /* `*record.ptr` also needs the complete pointee, even if no second
     * member access would otherwise have completed it. */
    if (type_is_pointer(member_t))
        (void)expr_complete_record(ctx, member_t->details.pointer.base);

    if (struct_t && member_t) {
        uint32_t mquals = struct_t->modifiers & (TYPE_MOD_CONST | TYPE_MOD_VOLATILE);
        if (mquals) {
            member_t = expr_apply_member_qualifiers(ctx->perm_arena, member_t, mquals);
        }
    }

    /* Store member offset in node->aux.alt for codegen (aux.extra used for type info) */
    node->aux.alt = (uint32_t)member_offset;

    expr_node_set_type(ctx, node, member_t);
    return member_t;
}

TypeInfo *expr_handle_index(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *arr = expr_get_node(ctx, node->left);
    ZeroCCASTNode *idx = expr_get_node(ctx, node->right);
    if (!arr || !idx) {
        expr_error(ctx, node, "array subscript missing operand");
        return NULL;
    }

    TypeInfo *arr_t = expr_handle_expression(ctx, arr);
    TypeInfo *idx_t = expr_handle_expression(ctx, idx);
    if (!arr_t || !idx_t) {
        return NULL;
    }

    /* In C, one operand must be pointer/array, the other integer.
     * A vector (GNU __attribute__((vector_size(N)))) behaves like a
     * fixed-length array: `v[i]` is element i, not pointer arithmetic. */
    TypeInfo *ptr_side = NULL;
    TypeInfo *idx_side = NULL;

    if (type_is_pointer(arr_t) || type_is_array(arr_t) || type_is_vector(arr_t)) {
        ptr_side = arr_t;
        idx_side = idx_t;
    } else if (type_is_pointer(idx_t) || type_is_array(idx_t) || type_is_vector(idx_t)) {
        ptr_side = idx_t;
        idx_side = arr_t;
    } else {
        expr_error(ctx, node, "subscripted value is not an array or pointer");
        return NULL;
    }

    if (!type_is_integer(idx_side)) {
        expr_error(ctx, node, "array subscript is not an integer");
        return NULL;
    }

    TypeInfo *elem_t = NULL;
    if (type_is_pointer(ptr_side)) {
        elem_t = ptr_side->details.pointer.base;
    } else {
        /* array or vector: element type in details.array.base */
        elem_t = ptr_side->details.array.base;
    }

    if (!elem_t) {
        elem_t = type_int(ctx->perm_arena);
    }

    expr_node_set_type(ctx, node, elem_t);
    return elem_t;
}

static bool zc_conditional_zero(const ZeroCCASTNode *node, const TypeInfo *type) {
    return node && node->tag == NODE_INT && node->int_val == 0 && type_is_integer(type);
}

TypeInfo *expr_conditional_type(SemContext *ctx, const ZeroCCASTNode *then_n,
                                TypeInfo *then_t, const ZeroCCASTNode *else_n,
                                TypeInfo *else_t) {
    if (!then_t || !else_t) return then_t ? then_t : else_t;
    /* C99 6.5.15: a pointer paired with a null pointer constant has the
     * pointer's type, even when literal zero is the first operand. */
    if (type_is_pointer(else_t) && zc_conditional_zero(then_n, then_t)) return else_t;
    if (type_is_pointer(then_t) && zc_conditional_zero(else_n, else_t)) return then_t;
    if ((type_is_arithmetic(then_t) || then_t->kind == TYPE_KIND_COMPLEX) &&
        (type_is_arithmetic(else_t) || else_t->kind == TYPE_KIND_COMPLEX)) {
        /* Sprint 1430: a _Complex _Float128 arm makes the conditional
         * _Complex _Float128 (the common-type helper drops the flag). */
        const TypeInfo *te = then_t->kind == TYPE_KIND_COMPLEX ? then_t->details.array.base : then_t;
        const TypeInfo *ee = else_t->kind == TYPE_KIND_COMPLEX ? else_t->details.array.base : else_t;
        if ((then_t->kind == TYPE_KIND_COMPLEX || else_t->kind == TYPE_KIND_COMPLEX) &&
            ((te && te->is_float128) || (ee && ee->is_float128))) {
            TypeInfo *el = type_double(ctx->perm_arena);
            if (el) el->is_float128 = true;
            return el ? type_complex(ctx->perm_arena, el) : then_t;
        }
        return type_common_arithmetic_type(ctx->perm_arena, then_t, else_t);
    }
    if (!type_is_compatible(then_t, else_t) &&
        type_is_pointer(then_t) && type_is_pointer(else_t) &&
        (type_is_void(then_t->details.pointer.base) ||
         type_is_void(else_t->details.pointer.base))) {
        return type_pointer_to(ctx->perm_arena, type_void(ctx->perm_arena));
    }
    return then_t;
}

TypeInfo *expr_handle_ternary(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    ZeroCCASTNode *cond = expr_get_node(ctx, node->left);
    /* GNU `a ?: b`: the condition is also the first arm. */
    ZeroCCASTNode *then_n = node->right ? expr_get_node(ctx, node->right) : cond;
    ZeroCCASTNode *else_n = expr_get_node(ctx, node->aux.alt);

    if (!cond || !then_n || !else_n) {
        expr_error(ctx, node, "ternary operator missing operand");
        return NULL;
    }

    TypeInfo *cond_t = expr_handle_expression(ctx, cond);
    TypeInfo *then_t = then_n == cond ? cond_t : expr_handle_expression(ctx, then_n);
    TypeInfo *else_t = expr_handle_expression(ctx, else_n);

    if (!cond_t || !then_t || !else_t) {
        return NULL;
    }

    if (!type_is_scalar(cond_t)) {
        expr_error(ctx, node, "conditional expression condition must be scalar");
        return NULL;
    }

    TypeInfo *res = expr_conditional_type(ctx, then_n, then_t, else_n, else_t);
    if (!res) {
        res = then_t;
    }

    expr_node_set_type(ctx, node, res);
    return res;
}

TypeInfo *expr_handle_expression(SemContext *ctx, ZeroCCASTNode *node) {
    if (!ctx || !node) return NULL;

    switch (node->tag) {
        /* Literals & Primary */
        case NODE_INT:
        case NODE_FLOAT:
        case NODE_STRING:
        case NODE_BOOL:
        case NODE_NULLPTR:
            return expr_handle_literal(ctx, node);

        case NODE_IDENT:
            return expr_handle_identifier(ctx, node);

        /* Operators */
        case NODE_UNOP:
            return expr_handle_unary(ctx, node);

        case NODE_BINOP:
            return expr_handle_binary(ctx, node);

        case NODE_ASSIGN:
            return expr_handle_assignment(ctx, node);

        case NODE_CALL:
            return expr_handle_call(ctx, node);

        case NODE_CAST:
            return expr_handle_cast(ctx, node);

        case NODE_VA_START:
            return expr_handle_va_start(ctx, node);

        case NODE_VA_ARG:
            return expr_handle_va_arg(ctx, node);

        case NODE_MEMBER:
            return expr_handle_member(ctx, node);

        case NODE_INDEX:
            return expr_handle_index(ctx, node);

        case NODE_TERNARY:
            return expr_handle_ternary(ctx, node);

        case NODE_COMMA: {
            ZeroCCASTNode *left_node = expr_get_node(ctx, node->left);
            if (left_node) (void)expr_handle_expression(ctx, left_node);
            ZeroCCASTNode *right_node = expr_get_node(ctx, node->right);
            TypeInfo *res = right_node ? expr_handle_expression(ctx, right_node) : NULL;
            expr_node_set_type(ctx, node, res);
            return res;
        }

        case NODE_COMPOUND_LIT: {
            ASTRef cur_ref = node->left;
            while (cur_ref != AST_NULL) {
                ZeroCCASTNode *elem_node = expr_get_node(ctx, cur_ref);
                if (elem_node) {
                    (void)expr_handle_expression(ctx, elem_node);
                    cur_ref = elem_node->next;
                } else {
                    break;
                }
            }
            return expr_node_type(ctx, node);
        }

        case NODE_STMT_EXPR: {
            ZeroCCASTNode *block = expr_get_node(ctx, node->left);
            if (block) {
                stmt_handle_block(ctx, block);
            }
            TypeInfo *last_t = NULL;
            if (block) {
                ASTRef cur = block->left;
                while (cur != AST_NULL) {
                    ZeroCCASTNode *st = expr_get_node(ctx, cur);
                    if (!st) break;
                    if (st->next == AST_NULL) {
                        if (st->tag == NODE_EXPR_STMT && st->left != AST_NULL) {
                            last_t = expr_node_type(ctx, expr_get_node(ctx, st->left));
                        }
                    }
                    cur = st->next;
                }
            }
            TypeInfo *res = last_t ? last_t : type_void(ctx->perm_arena);
            expr_node_set_type(ctx, node, res);
            return res;
        }

        default:
            /* Other expressions or statements */
            return expr_node_type(ctx, node);
    }
}
