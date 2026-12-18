#include "zero_cc/semantic/promote.h"
#include <string.h>
#include "zero_cc/types/token.h"

/* Token values matching ZeroCCTokType from token.h */
#define TOK_PLUS        TK_PLUS
#define TOK_MINUS       TK_MINUS
#define TOK_STAR        TK_STAR
#define TOK_SLASH       TK_SLASH
#define TOK_PERCENT     TK_PERCENT
#define TOK_AMP         TK_AMP
#define TOK_PIPE        TK_PIPE
#define TOK_CARET       TK_CARET
#define TOK_EQ          TK_EQ
#define TOK_NE          TK_NE
#define TOK_LT          TK_LT
#define TOK_LE          TK_LE
#define TOK_GT          TK_GT
#define TOK_GE          TK_GE
#define TOK_LOGAND      TK_LOGAND
#define TOK_LOGOR       TK_LOGOR
#define TOK_SHL         TK_SHL
#define TOK_SHR         TK_SHR

/* Helper to get integer rank according to C11 6.3.1.1 */
static int get_integer_rank(const TypeInfo *t) {
    if (!t) return 0;
    switch (t->kind) {
        case TYPE_KIND_BOOL:
            return 1;
        case TYPE_KIND_CHAR:
            return 2;
        case TYPE_KIND_SHORT:
            return 3;
        case TYPE_KIND_INT:
        case TYPE_KIND_ENUM:
            return 4;
        case TYPE_KIND_LONG:
            return 5;
        case TYPE_KIND_INT128:
            return 6;
        default:
            return 0;
    }
}

TypeInfo *type_promote(Arena *perm, const TypeInfo *t) {
    if (!t) return NULL;
    if (t->is_half) return (TypeInfo *)t; /* _Float16 is not an integer type */
    if (t->is_bf16) return (TypeInfo *)t; /* __bf16 is not an integer type */
    if (!type_is_integer(t)) {
        return (TypeInfo *)t;
    }

    int rank = get_integer_rank(t);
    int int_rank = 4; // rank of int

    if (rank < int_rank) {
        /*
         * In C11 6.3.1.1: If an int can represent all values of the original type,
         * the value is converted to an int; otherwise, it is converted to an unsigned int.
         * Here, short is 16-bit (max 65535) and int is 32-bit (max 2147483647).
         * So all values of unsigned char and unsigned short fit in a signed int.
         * Thus, small integer types always promote to signed int.
         */
        return type_int(perm);
    }

    return (TypeInfo *)t;
}

TypeInfo *promote_unary(Arena *perm, const TypeInfo *t) {
    return type_promote(perm, t);
}

TypeInfo *type_common_arithmetic_type(Arena *perm, const TypeInfo *t1, const TypeInfo *t2) {
    if (!t1 || !t2) return NULL;
    /* C99 6.3.1.8: if either operand is complex, the common type is the
     * complex type corresponding to the common real type of the element
     * types (a scalar operand contributes its own type as the real type). */
    if (t1->kind == TYPE_KIND_COMPLEX || t2->kind == TYPE_KIND_COMPLEX) {
        const TypeInfo *b1 = t1->kind == TYPE_KIND_COMPLEX ? t1->details.array.base : t1;
        const TypeInfo *b2 = t2->kind == TYPE_KIND_COMPLEX ? t2->details.array.base : t2;
        if (!b1 || !b2 || !type_is_arithmetic(b1) || !type_is_arithmetic(b2)) return NULL;
        TypeInfo *base = NULL;
        if (b1->is_long_double || b2->is_long_double) {
            base = type_double(perm);
            if (base) base->is_long_double = true;
        } else if (type_is_floating(b1) || type_is_floating(b2)) {
            base = (b1->kind == TYPE_KIND_DOUBLE || b2->kind == TYPE_KIND_DOUBLE)
                       ? type_double(perm) : type_float(perm);
        } else {
            base = type_common_arithmetic_type(perm, b1, b2);
        }
        return base ? type_complex(perm, base) : NULL;
    }
    if (!type_is_arithmetic(t1) || !type_is_arithmetic(t2)) return NULL;

    /* 0a. C23 decimal dominates: if either operand is a decimal type,
     * the common type is the wider decimal type; the other operand
     * (integer or binary FP) converts to it. Binary FP is never the
     * common type of a decimal operation. */
    if (t1->is_decimal || t2->is_decimal) {
        const TypeInfo *d = t1->is_decimal ? t1 : t2;
        if (t1->is_decimal && t2->is_decimal && t2->dec_width > d->dec_width) d = t2;
        TypeInfo *r = d->dec_width == 32 ? type_float(perm) : type_double(perm);
        if (r) { r->is_decimal = true; r->dec_width = d->dec_width; }
        return r;
    }

    /* 0. __float128 dominates: a quad operand (kind DOUBLE + the
     * is_float128 flag) makes the common type quad - without this the
     * plain-double rule below silently drops the flag and consumers
     * read the address-form value as a double-model scalar. */
    if (t1->is_float128 || t2->is_float128) {
        TypeInfo *r = type_double(perm);
        if (r) r->is_float128 = true;
        return r;
    }

    /* 1. If either operand is long double, result is long double
     * (Sprint 524: dropping the flag typed v + 1 as plain double, so
     * variadic callers marshalled it in the FP stream instead of the
     * SysV x87 stack slot). Otherwise double dominates. */
    if (t1->kind == TYPE_KIND_DOUBLE || t2->kind == TYPE_KIND_DOUBLE) {
        TypeInfo *r = type_double(perm);
        if (r && (t1->is_long_double || t2->is_long_double))
            r->is_long_double = true;
        return r;
    }

    /* 2. Otherwise, if either operand is float, result is float.
     * A _Float32 operand makes the result _Float32 (C23 usual
     * arithmetic conversions keep the _FloatN type), which matters
     * for the variadic non-promotion rule. */
    if (t1->kind == TYPE_KIND_FLOAT || t2->kind == TYPE_KIND_FLOAT) {
        TypeInfo *r = type_float(perm);
        if ((t1->is_float32 || t2->is_float32) && r) r->is_float32 = true;
        return r;
    }

    /* _Float16 (x86-64): half op half and half op integer stay half. */
    if (t1->is_half || t2->is_half) {
        const TypeInfo *h = t1->is_half ? t1 : t2;
        TypeInfo *r = type_ushort(perm);
        *r = *h;
        return r;
    }

    /* __bf16: bf16 op bf16 and bf16 op integer stay bf16. */
    if (t1->is_bf16 || t2->is_bf16) {
        const TypeInfo *h = t1->is_bf16 ? t1 : t2;
        TypeInfo *r = type_ushort(perm);
        *r = *h;
        return r;
    }

    /* 3. Both are integers: perform integer promotions */
    TypeInfo *p1 = type_promote(perm, t1);
    TypeInfo *p2 = type_promote(perm, t2);

    /* If both have identical types */
    if (type_equal(p1, p2)) {
        return p1;
    }

    bool u1 = type_is_unsigned(p1);
    bool u2 = type_is_unsigned(p2);
    int r1 = get_integer_rank(p1);
    int r2 = get_integer_rank(p2);

    /* If both operands have the same signedness */
    if (u1 == u2) {
        return (r1 >= r2) ? p1 : p2;
    }

    /* Operands have different signedness */
    TypeInfo *u_type = u1 ? p1 : p2;
    TypeInfo *s_type = u1 ? p2 : p1;
    int u_rank = u1 ? r1 : r2;
    int s_rank = u1 ? r2 : r1;

    /*
     * If the unsigned operand has rank greater than or equal to the signed operand,
     * convert signed to the unsigned type.
     */
    if (u_rank >= s_rank) {
        return u_type;
    }

    /*
     * Unsigned rank < signed rank.
     * Check if signed type can represent all values of unsigned type:
     * In our target, unsigned int is 32-bit (rank 4), signed long is 64-bit (rank 5).
     * Since sizeof(long) (8) > sizeof(uint) (4), signed long CAN represent all values of uint.
     * So convert unsigned operand to signed type.
     */
    if (type_size(s_type) > type_size(u_type)) {
        return s_type;
    }

    /* Otherwise, convert both to unsigned type of signed operand */
    if (s_type->kind == TYPE_KIND_LONG) {
        return type_ulong(perm);
    }
    return type_uint(perm);
}

TypeInfo *type_common_real(Arena *perm, const TypeInfo *t1, const TypeInfo *t2) {
    return type_common_arithmetic_type(perm, t1, t2);
}

bool type_is_compatible(const TypeInfo *t1, const TypeInfo *t2) {
    if (t1 == t2) return true;
    if (!t1 || !t2) return false;

    /* Strip top-level non-signedness modifiers when comparing compatibility */
    uint32_t m1 = t1->modifiers & TYPE_MOD_UNSIGNED;
    uint32_t m2 = t2->modifiers & TYPE_MOD_UNSIGNED;

    /* Special case: enum is compatible with its underlying integer type (int) */
    if (t1->kind == TYPE_KIND_ENUM && t2->kind == TYPE_KIND_INT && m2 == 0) return true;
    if (t2->kind == TYPE_KIND_ENUM && t1->kind == TYPE_KIND_INT && m1 == 0) return true;

    if (t1->kind != t2->kind) return false;
    if (m1 != m2) return false;

    switch (t1->kind) {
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

        case TYPE_KIND_POINTER:
            return type_is_compatible(t1->details.pointer.base, t2->details.pointer.base);

        case TYPE_KIND_ARRAY: {
            if (!type_is_compatible(t1->details.array.base, t2->details.array.base)) {
                return false;
            }
            /* Compatible if both sizes match, or either has size 0 (unspecified/incomplete) */
            if (t1->details.array.count == 0 || t2->details.array.count == 0) {
                return true;
            }
            return t1->details.array.count == t2->details.array.count;
        }

        case TYPE_KIND_VECTOR: {
            /* GNU vector: same element type and same lane count */
            if (!t1->details.array.base || !t2->details.array.base) return false;
            if (!type_is_compatible(t1->details.array.base, t2->details.array.base)) return false;
            return t1->details.array.count == t2->details.array.count;
        }

        case TYPE_KIND_COMPLEX: {
            /* C99 6.2.5p5: complex types are compatible when their element
             * types are compatible. */
            if (!t1->details.array.base || !t2->details.array.base) return false;
            return type_is_compatible(t1->details.array.base, t2->details.array.base);
        }

        case TYPE_KIND_FUNCTION: {
            if (!type_is_compatible(t1->details.function.ret, t2->details.function.ret)) {
                return false;
            }
            if ((t1->details.function.is_variadic && t1->details.function.param_cnt == 0) ||
                (t2->details.function.is_variadic && t2->details.function.param_cnt == 0)) {
                return true;
            }
            if (t1->details.function.is_variadic != t2->details.function.is_variadic) {
                return false;
            }
            if (t1->details.function.param_cnt != t2->details.function.param_cnt) {
                return false;
            }
            for (size_t i = 0; i < t1->details.function.param_cnt; ++i) {
                if (!type_is_compatible(t1->details.function.params[i], t2->details.function.params[i])) {
                    return false;
                }
            }
            return true;
        }

        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION: {
            if (t1->details.record.tag && t2->details.record.tag &&
                strcmp(t1->details.record.tag, t2->details.record.tag) == 0) {
                return true;
            }
            bool anon1 = !t1->details.record.tag || !t1->details.record.tag[0] ||
                         strncmp(t1->details.record.tag, "__anon_", 7) == 0;
            bool anon2 = !t2->details.record.tag || !t2->details.record.tag[0] ||
                         strncmp(t2->details.record.tag, "__anon_", 7) == 0;
            if (anon1 && anon2) {
                if (t1->details.record.size != t2->details.record.size ||
                    t1->details.record.align != t2->details.record.align ||
                    t1->details.record.field_count != t2->details.record.field_count) {
                    return false;
                }
                if (t1->details.record.field_count > 0 &&
                    (!t1->details.record.fields || !t2->details.record.fields)) {
                    return false;
                }
                for (size_t i = 0; i < t1->details.record.field_count; i++) {
                    if (t1->details.record.fields[i].offset != t2->details.record.fields[i].offset ||
                        !type_is_compatible(t1->details.record.fields[i].type,
                                            t2->details.record.fields[i].type)) {
                        return false;
                    }
                }
                return true;
            }
            return false;
        }

        case TYPE_KIND_ENUM:
            if (t1->details.record.tag && t2->details.record.tag) {
                return strcmp(t1->details.record.tag, t2->details.record.tag) == 0;
            }
            if (!t1->details.record.tag && !t2->details.record.tag) {
                return t1->details.record.size == t2->details.record.size &&
                       t1->details.record.align == t2->details.record.align;
            }
            return false;

        default:
            return false;
    }
}

bool type_can_cast(const TypeInfo *src, const TypeInfo *dst) {
    if (!src || !dst) return false;

    /* Any type can be cast to void */
    if (type_is_void(dst)) {
        return true;
    }

    /* Decay array or function src to pointer */
    if (type_is_array(src) || type_is_function(src)) {
        /* Pointers can cast to any scalar (pointer or integer) */
        if (type_is_pointer(dst) || type_is_integer(dst) || type_is_bool(dst)) {
            return true;
        }
        return false;
    }

    /* Complex casts: complex <-> complex and complex <-> arithmetic
     * (real part / (value, 0)); never to or from a pointer. */
    if (src->kind == TYPE_KIND_COMPLEX || dst->kind == TYPE_KIND_COMPLEX) {
        if (type_is_pointer(src) || type_is_pointer(dst)) return false;
        return (src->kind == TYPE_KIND_COMPLEX || type_is_arithmetic(src) ||
                type_is_bool(src)) &&
               (dst->kind == TYPE_KIND_COMPLEX || type_is_arithmetic(dst) ||
                type_is_bool(dst));
    }

    /* Scalar types can be explicitly cast to any scalar type */
    bool src_scalar = type_is_arithmetic(src) || type_is_pointer(src);
    bool dst_scalar = type_is_arithmetic(dst) || type_is_pointer(dst);

    /* GNU vector casts: casts between same-size vectors (identical or
     * different element types - a bitwise reinterpret, as in GCC), and
     * scalar -> vector (the scalar value is broadcast across all lanes at
     * lowering). */
    if (type_is_vector(dst) && type_is_vector(src)) {
        return type_size(src) == type_size(dst);
    }
    if (type_is_vector(dst) && type_is_arithmetic(src)) {
        return true;
    }
    /* Vector -> scalar: GCC requires matching sizes ("cannot convert a
     * vector ... to type which has different size"); the whole vector is
     * reinterpreted as one scalar of the target width. */
    if (type_is_vector(src) && type_is_arithmetic(dst)) {
        return type_size(src) == type_size(dst);
    }

    if (src_scalar && dst_scalar) {
        /*
         * Note: In C, float/double cannot be cast directly to pointer,
         * and pointer cannot be cast directly to float/double.
         */
        if (type_is_floating(src) && type_is_pointer(dst)) return false;
        if (type_is_pointer(src) && type_is_floating(dst)) return false;
        return true;
    }

    /* Otherwise, compatible types can cast (e.g. identical structs) */
    return type_is_compatible(src, dst);
}

bool type_compatible_assign(const TypeInfo *dst, const TypeInfo *src) {
    if (!dst || !src) return false;

    /* Both are arithmetic types */
    if (type_is_arithmetic(dst) && type_is_arithmetic(src)) {
        return true;
    }

    /* GNU vector: assignable between same-size vector types (GCC permits
     * implicit conversion between vector types of equal size, e.g. a
     * float-element predicate vector into an int-element vector). */
    if (type_is_vector(dst) && type_is_vector(src)) {
        if (type_size(dst) == type_size(src)) return true;
        return type_is_compatible(dst, src);
    }

    /* C99 6.2.5 complex: complex<->complex, and
     * complex<->scalar (GCC permits the implicit conversions with a
     * warning - the complex value's real part is used, the scalar is
     * converted to (scalar, 0)). */
    if (dst->kind == TYPE_KIND_COMPLEX && src->kind == TYPE_KIND_COMPLEX) {
        return true;
    }
    if (dst->kind == TYPE_KIND_COMPLEX && type_is_arithmetic(src)) {
        return true;
    }
    if (src->kind == TYPE_KIND_COMPLEX &&
        (type_is_arithmetic(dst) || dst->kind == TYPE_KIND_POINTER)) {
        return true;
    }

    /* Both are compatible structure or union types */
    if ((dst->kind == TYPE_KIND_STRUCT || dst->kind == TYPE_KIND_UNION) &&
        (src->kind == TYPE_KIND_STRUCT || src->kind == TYPE_KIND_UNION)) {
        return type_is_compatible(dst, src);
    }

    /* Decay array or function src to pointer */
    const TypeInfo *effective_src = src;
    TypeInfo decay_src_buf;
    if (src->kind == TYPE_KIND_ARRAY) {
        decay_src_buf.kind = TYPE_KIND_POINTER;
        decay_src_buf.modifiers = TYPE_MOD_NONE;
        decay_src_buf.details.pointer.base = src->details.array.base;
        effective_src = &decay_src_buf;
    } else if (src->kind == TYPE_KIND_FUNCTION) {
        decay_src_buf.kind = TYPE_KIND_POINTER;
        decay_src_buf.modifiers = TYPE_MOD_NONE;
        decay_src_buf.details.pointer.base = (TypeInfo *)src;
        effective_src = &decay_src_buf;
    }

    /* If dst is _Bool, any arithmetic or pointer type can be assigned */
    if (type_is_bool(dst)) {
        return type_is_arithmetic(effective_src) || type_is_pointer(effective_src);
    }

    /* C89/GNU pointer-to-integer conversion (gcc -Wint-conversion warns):
     * `int x = p;` truncates the pointer to the integer's width.  The
     * lowering already sign/zero-extends the RHS to the LHS width
     * (lower_assign_conv_zt), so the value is well-defined. */
    if (type_is_arithmetic(dst) && !type_is_floating(dst) &&
        type_is_pointer(effective_src)) {
        return true;
    }

    /* Pointer assignment rules */
    if (type_is_pointer(dst)) {
        /* Right operand is a pointer */
        if (type_is_pointer(effective_src)) {
            TypeInfo *dst_base = dst->details.pointer.base;
            TypeInfo *src_base = effective_src->details.pointer.base;

            /* Check qualifier constraints: dst must have all qualifiers of src target */
            if (dst_base && src_base) {
                uint32_t src_quals = src_base->modifiers & (TYPE_MOD_CONST | TYPE_MOD_VOLATILE | TYPE_MOD_RESTRICT | TYPE_MOD_ATOMIC);
                uint32_t dst_quals = dst_base->modifiers & (TYPE_MOD_CONST | TYPE_MOD_VOLATILE | TYPE_MOD_RESTRICT | TYPE_MOD_ATOMIC);
                if ((src_quals & ~dst_quals) != 0) {
                    /* Discards qualifiers */
                    return false;
                }
            }

            /* One operand is a pointer to void (void* or const void* etc.) */
            if ((dst_base && type_is_void(dst_base)) || (src_base && type_is_void(src_base))) {
                return true;
            }

            /* C99 6.4.5: a string literal may be stored in char or
             * unsigned char, so char* and unsigned char* pointers are
             * mutually compatible in assignment/initialization. */
            if (dst_base->kind == TYPE_KIND_CHAR && src_base->kind == TYPE_KIND_CHAR) {
                return true;
            }

            /* Pointers to compatible types - and, matching GCC's C99
             * mode, ANY pointer-to-pointer conversion: 6.5.16.1p2 makes
             * the converted representation implementation-defined, GCC
             * warns but accepts (c-torture compile/pr90275-2
             * `long long *d = a;` from a function designator,
             * compile/pr43635 fn-ptr signature change) - permissive
             * dialect, so accept without a warning. */
            return true;
        }

        /* Integer 0 or null constant assignment to pointer */
        if (type_is_integer(effective_src)) {
            return true;
        }
        return false;
    }

    return false;
}

TypeInfo *promote_binary(uint32_t op, const TypeInfo *l, const TypeInfo *r, Arena *perm, DiagBuf *diag) {
    if (!l || !r) {
        if (diag) diag_report(diag, 0, 0, "null operand in binary expression");
        return NULL;
    }

    /* Decay array and function types to pointers for operands */
    const TypeInfo *lp = l;
    if (l->kind == TYPE_KIND_ARRAY) {
        lp = type_pointer_to(perm, l->details.array.base);
    } else if (l->kind == TYPE_KIND_FUNCTION) {
        lp = type_pointer_to(perm, (TypeInfo *)l);
    }

    const TypeInfo *rp = r;
    if (r->kind == TYPE_KIND_ARRAY) {
        rp = type_pointer_to(perm, r->details.array.base);
    } else if (r->kind == TYPE_KIND_FUNCTION) {
        rp = type_pointer_to(perm, (TypeInfo *)r);
    }

    bool is_plus = (op == '+' || op == TOK_PLUS || op == PROMOTE_OP_ADD);
    bool is_minus = (op == '-' || op == TOK_MINUS || op == PROMOTE_OP_SUB);
    bool is_relational = (op == '<' || op == '>' || op == TOK_LT || op == TOK_GT ||
                          op == TOK_LE || op == TOK_GE ||
                          op == PROMOTE_OP_LT || op == PROMOTE_OP_GT ||
                          op == PROMOTE_OP_LE || op == PROMOTE_OP_GE);
    bool is_equality = (op == TOK_EQ || op == TOK_NE || op == PROMOTE_OP_EQ || op == PROMOTE_OP_NE);
    bool is_logical = (op == TOK_LOGAND || op == TOK_LOGOR || op == PROMOTE_OP_LOG_AND || op == PROMOTE_OP_LOG_OR);
    bool is_shift = (op == TOK_SHL || op == TOK_SHR || op == PROMOTE_OP_SHL || op == PROMOTE_OP_SHR);
    bool is_bitwise = (op == '&' || op == '|' || op == '^' ||
                       op == TOK_AMP || op == TOK_PIPE || op == TOK_CARET ||
                       op == PROMOTE_OP_BIT_AND || op == PROMOTE_OP_BIT_OR || op == PROMOTE_OP_BIT_XOR);
    bool is_mod = (op == '%' || op == TOK_PERCENT || op == PROMOTE_OP_MOD);
    bool is_mult_div = (op == '*' || op == '/' || op == TOK_STAR || op == TOK_SLASH ||
                        op == PROMOTE_OP_MUL || op == PROMOTE_OP_DIV);

    /* 0. GNU vector arithmetic (element-wise): any arithmetic/bitwise/
     * shift operator with at least one vector operand yields the vector
     * type; the scalar operand is broadcast across all lanes at lowering.
     * Comparisons (<,<=,>,>=,==,!=) yield a same-size integer-element
     * vector (GCC semantics) with per-lane -1/0 predicate lanes. */
    if (type_is_vector(l) || type_is_vector(r)) {
        bool is_cmp = (is_relational || is_equality);
        bool is_arith = (is_plus || is_minus || is_mult_div || is_mod || is_bitwise || is_shift);
        if ((is_arith || is_cmp) && !type_is_pointer(lp) && !type_is_pointer(rp)) {
            const TypeInfo *vec = type_is_vector(l) ? l : r;
            if (is_cmp) {
                TypeInfo *cr = type_vector_cmp_result(perm, vec);
                if (cr) return cr;
            }
            return (TypeInfo *)(vec);
        }
        if (diag) diag_report(diag, 0, 0, "invalid operands to binary vector operator");
        return NULL;
    }

    /* && and || accept all scalar operands after decay, including complex. */
    if (is_logical) {
        if (type_is_scalar(lp) && type_is_scalar(rp)) return type_int(perm);
        if (diag) diag_report(diag, 0, 0, "invalid operands to logical operator");
        return NULL;
    }

    /* 1b. C99 6.5.5 complex arithmetic: +,-,*,/ on complex operands keep
     * the complex type (usual arithmetic conversions on the real and
     * imaginary parts); ==/!= yield int. */
    {
        bool lp_cx = (lp->kind == TYPE_KIND_COMPLEX);
        bool rp_cx = (rp->kind == TYPE_KIND_COMPLEX);
        if (lp_cx || rp_cx) {
            if (type_is_pointer(lp) || type_is_pointer(rp)) {
                if (diag) diag_report(diag, 0, 0,
                    "invalid operands to binary operator with complex");
                return NULL;
            }
            if (is_equality) {
                return type_int(perm);
            }
            if (is_plus || is_minus || is_mult_div) {
                const TypeInfo *l_base = (lp->kind == TYPE_KIND_COMPLEX) ? lp->details.array.base : lp;
                const TypeInfo *r_base = (rp->kind == TYPE_KIND_COMPLEX) ? rp->details.array.base : rp;
                TypeInfo *base = NULL;
                if ((l_base && (l_base->is_long_double || l_base->is_float128)) ||
                    (r_base && (r_base->is_long_double || r_base->is_float128))) {
                    /* 734: a long-double operand widens the complex
                     * result (1.0L + _Complex double is cld); dropping
                     * it marshalled variadic args in the FP stream. */
                    base = type_double(perm);
                    if (base) {
                        if ((l_base && l_base->is_float128) || (r_base && r_base->is_float128))
                            base->is_float128 = true;
                        else
                            base->is_long_double = true;
                    }
                } else if ((l_base && type_is_floating(l_base) && type_size(l_base) == 8) ||
                    (r_base && type_is_floating(r_base) && type_size(r_base) == 8)) {
                    base = type_double(perm);
                } else if ((l_base && type_is_floating(l_base) && type_size(l_base) == 4) ||
                           (r_base && type_is_floating(r_base) && type_size(r_base) == 4)) {
                    base = type_float(perm);
                } else if (type_get_target_ptr_size() == 8 &&
                           type_is_integer(l_base) && type_is_integer(r_base) &&
                           (type_size(l_base) == 8 || type_size(r_base) == 8)) {
                    /* A 64-bit integer operand needs 64-bit components on
                     * LP64. ILP32 still needs pair arithmetic and a wide ABI. */
                    base = type_common_arithmetic_type(perm, l_base, r_base);
                } else {
                    const TypeInfo *cx = lp_cx ? lp : rp;
                    base = (TypeInfo *)cx->details.array.base;
                }
                TypeInfo *r = type_new(perm);
                if (r) {
                    r->kind = TYPE_KIND_COMPLEX;
                    r->modifiers = TYPE_MOD_NONE;
                    r->details.array.base = base;
                    r->details.array.count = 2;
                }
                return r;
            }
            if (diag) diag_report(diag, 0, 0, "invalid operands to binary operator with complex");
            return NULL;
        }
    }

    /* 1. Pointer arithmetic cases */
    if (type_is_pointer(lp) || type_is_pointer(rp)) {
        if (is_plus) {
            /* pointer + integer -> pointer */
            if (type_is_pointer(lp) && type_is_integer(rp)) {
                return (TypeInfo *)lp;
            }
            /* integer + pointer -> pointer */
            if (type_is_integer(lp) && type_is_pointer(rp)) {
                return (TypeInfo *)rp;
            }
        } else if (is_minus) {
            /* pointer - integer -> pointer */
            if (type_is_pointer(lp) && type_is_integer(rp)) {
                return (TypeInfo *)lp;
            }
            /* pointer - pointer -> ptrdiff_t (long) */
            if (type_is_pointer(lp) && type_is_pointer(rp)) {
                if (type_is_compatible(lp->details.pointer.base, rp->details.pointer.base) ||
                    type_is_void(lp->details.pointer.base) || type_is_void(rp->details.pointer.base)) {
                    return type_long(perm);
                }
                if (diag) diag_report(diag, 0, 0, "subtraction of incompatible pointer types");
                return NULL;
            }
        } else if (is_relational || is_equality) {
            /* Comparison between pointers returns int. A pointer may also be
             * compared to a null pointer constant (an integer constant 0):
             * `p == 0` / `p != 0`.  Allow pointer-integer equality/relational
             * (lenient: this also admits `p == 5`, which C11 6.5.9p6 forbids
             * but GCC warns on rather than rejecting outright). */
            if (type_is_pointer(lp) && type_is_pointer(rp)) {
                return type_int(perm);
            }
            if (type_is_pointer(lp) && type_is_integer(rp)) {
                return type_int(perm);
            }
            if (type_is_integer(lp) && type_is_pointer(rp)) {
                return type_int(perm);
            }
        }

        if (diag) diag_report(diag, 0, 0, "invalid operands to binary operator with pointer");
        return NULL;
    }

    /* 3. Relational and equality operators (<, <=, >, >=, ==, !=) -> returns int */
    if (is_relational || is_equality) {
        if (type_is_arithmetic(lp) && type_is_arithmetic(rp)) {
            return type_int(perm);
        }
        if (diag) diag_report(diag, 0, 0, "invalid operands to comparison operator");
        return NULL;
    }

    /* 4. Bitwise shift operators (<<, >>) */
    if (is_shift) {
        if (type_is_integer(lp) && type_is_integer(rp)) {
            /* Result is type of promoted left operand */
            return type_promote(perm, lp);
        }
        if (diag) diag_report(diag, 0, 0, "bitwise shift operands must be integers");
        return NULL;
    }

    /* 5. Bitwise & | ^ and % (modulo) */
    if (is_bitwise || is_mod) {
        if (!type_is_integer(lp) || !type_is_integer(rp)) {
            if (diag) diag_report(diag, 0, 0, "bitwise/modulo operands must be integers");
            return NULL;
        }
        return type_common_arithmetic_type(perm, lp, rp);
    }

    /* 6. Arithmetic operators (+, -, *, /) */
    if (is_plus || is_minus || is_mult_div) {
        if (!type_is_arithmetic(lp) || !type_is_arithmetic(rp)) {
            if (diag) diag_report(diag, 0, 0, "arithmetic operands must have arithmetic type");
            return NULL;
        }
        return type_common_arithmetic_type(perm, lp, rp);
    }

    /* Generic fallback for any other arithmetic binary op */
    if (type_is_arithmetic(lp) && type_is_arithmetic(rp)) {
        return type_common_arithmetic_type(perm, lp, rp);
    }

    if (diag) diag_report(diag, 0, 0, "unsupported binary operator %u", op);
    return NULL;
}
