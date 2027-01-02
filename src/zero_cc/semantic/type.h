#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "zero_cc/common/arena.h"
#include "zero_cc/semantic/builtin_libm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TypeKind {
    TYPE_KIND_VOID,
    TYPE_KIND_BOOL,
    TYPE_KIND_CHAR,
    TYPE_KIND_SHORT,
    TYPE_KIND_INT,
    TYPE_KIND_LONG,
    TYPE_KIND_INT128,  /* GNU __int128 / unsigned __int128: 16 bytes */
    TYPE_KIND_FLOAT,
    TYPE_KIND_DOUBLE,
    TYPE_KIND_POINTER,
    TYPE_KIND_ARRAY,
    TYPE_KIND_FUNCTION,
    TYPE_KIND_STRUCT,
    TYPE_KIND_UNION,
    TYPE_KIND_ENUM,
    TYPE_KIND_VECTOR,
    TYPE_KIND_COMPLEX   /* C99 6.2.5: details.array holds the element type, count == 2 */
} TypeKind;

/* Forward declaration */
typedef struct TypeInfo TypeInfo;
typedef struct FieldInfo FieldInfo;

/* Field info for struct member access */
struct FieldInfo {
    const char *name;
    size_t      offset;
    TypeInfo   *type;
};

/* Type modifier flags */
enum TypeModifier {
    TYPE_MOD_NONE     = 0,
    TYPE_MOD_UNSIGNED = 1 << 0,
    TYPE_MOD_CONST    = 1 << 1,
    TYPE_MOD_VOLATILE = 1 << 2,
    TYPE_MOD_RESTRICT = 1 << 3,
    TYPE_MOD_ATOMIC   = 1 << 4,
    TYPE_MOD_PLAIN_CHAR = 1 << 5  /* plain `char`, distinct from signed/unsigned char */
};

struct TypeInfo {
    TypeKind kind;
    uint32_t modifiers; // Bitmask of enum TypeModifier
    union {
        struct {
            TypeInfo *base;
            size_t    count;
            bool      is_vla;
        } array; // TYPE_ARRAY
        struct {
            TypeInfo *base;
        } pointer; // TYPE_POINTER
        struct {
            TypeInfo **params;
            size_t     param_cnt;
            TypeInfo  *ret;
            bool       is_variadic;
            /* True when the type came from a declaration with a parameter
             * list (incl. explicit (void)).  Empty-paren () declarations and
             * implicit declarations are NOT prototypes: C99 6.7.5.3 only
             * constrains argument counts against prototype types. */
            bool       is_prototype;
            /* `()` rebuilt from a ZeroCCType is marked variadic so argument
             * counts go unchecked; the ABI must not treat it that way. */
            bool       empty_parens;
            bool       is_ms_abi;
            int        a32_pcs;
        } function; // TYPE_FUNCTION
        // Struct / union / enum representation extensions
        struct {
            const char *tag;
            size_t      size;
            size_t      align;
            /* True when the record has a VLA member (GNU extension);
             * `size` is then the static placeholder layout and runtime
             * sizeof / allocation re-lay it out with the real dimension
             * (see zero_cc_type_to_typeinfo / zc_vla_struct_size_ast). */
            bool        is_vla_struct;
            // For structs/unions: field info (optional, for member access)
            struct StructField {
                const char *name;
                size_t      offset;
                TypeInfo   *type;
                bool        is_bitfield;
                uint8_t     bit_offset;
                uint8_t     bit_width;
                bool        is_signed;
                bool        is_flexible; /* Flexible array member */
                /* GNU scalar_storage_order("big-endian"): the bit-field's
                 * allocation unit is stored big-endian; sso_unit is the
                 * unit size in bytes (load/store/initialization must
                 * byte-swap within it). */
                bool        sso_be;
                uint8_t     sso_unit;
            } *fields;
            size_t      field_count;
        } record;
    } details;
    bool is_long_double; /* C99 6.2.5: long double (16-byte storage, 8-byte value) */
    bool is_float128;   /* GNU __float128 (16-byte storage, 8-byte double value) */
    bool is_half;       /* _Float16: 2-byte storage held as an unsigned short (IEEE binary16 bits); value semantics are applied at load/store/arith hooks */
    bool is_bf16;       /* __bf16: 2-byte storage held as an unsigned short (bfloat16 bits); same hooks as is_half, different conversion math */
    bool is_float32;    /* _Float32: float kind, but NOT default-promoted in variadic calls (C23); plain float is */
    bool is_decimal;    /* C23 _Decimal32/64/128: BID bit pattern in a float/double-kind object */
    uint8_t dec_width;  /* 32/64/128 when is_decimal (kind alone cannot split 64 from 128) */
};

/** Allocate a new TypeInfo from the permanent arena */
static inline TypeInfo *type_new(Arena *perm) {
    TypeInfo *t = (TypeInfo *)arena_alloc(perm, sizeof(TypeInfo));
    if (t) memset(t, 0, sizeof(TypeInfo));
    return t;
}

/* Canonical primitive type accessors/constructors */
TypeInfo *type_void(Arena *perm);
TypeInfo *type_bool(Arena *perm);
TypeInfo *type_char(Arena *perm);  /* plain char, signed representation */
TypeInfo *type_schar(Arena *perm);
TypeInfo *type_plain_char(Arena *perm, bool is_unsigned);
TypeInfo *type_short(Arena *perm);
TypeInfo *type_int(Arena *perm);
TypeInfo *type_long(Arena *perm);
TypeInfo *type_float(Arena *perm);
TypeInfo *type_double(Arena *perm);

/* Unsigned primitive constructors */
TypeInfo *type_uchar(Arena *perm);
TypeInfo *type_ushort(Arena *perm);
TypeInfo *type_uint(Arena *perm);
TypeInfo *type_ulong(Arena *perm);
TypeInfo *type_int128(Arena *perm);
TypeInfo *type_uint128(Arena *perm);

static inline TypeInfo *type_complex(Arena *perm, TypeInfo *elem) {
    TypeInfo *t = type_new(perm);
    if (t) {
        t->kind = TYPE_KIND_COMPLEX;
        t->details.array.base = elem;
        t->details.array.count = 2;
    }
    return t;
}

/* C99 6.4.4.1p6: the type of an integer constant. `suffix` is the lexer
 * int_suffix bit pattern (bit0 = u, bit1 = l, bit2 = ll); a suffix fixes
 * the type even when the value fits a narrower type (1ULL is long long).
 * Unsuffixed: first of int / unsigned int / long (long long) in which the
 * value fits (hex/binary wrap past 2^63 is unsigned long long). */
TypeInfo *type_int_literal(Arena *perm, uint8_t suffix, int64_t value);

/* Derived type constructors */
TypeInfo *type_pointer_to(Arena *perm, TypeInfo *base);
TypeInfo *type_array_of(Arena *perm, TypeInfo *base, size_t count);
TypeInfo *type_function(Arena *perm, TypeInfo *ret, TypeInfo **params, size_t param_cnt, bool is_variadic);
/* GNU vector type (`__attribute__((__vector_size__(N)))`): `details.array.base`
 * holds the element type and `details.array.count` the lane count, so the
 * vector's size is count * sizeof(element). Vectors never decay to
 * pointers; arithmetic/comparison/casts are handled vector-wise in
 * promote_binary (see semantic/promote.c). */
TypeInfo *type_vector(Arena *perm, TypeInfo *elem, size_t size_bytes);
/* Result type of a vector comparison (GCC semantics): for floating-point
 * element vectors the result is a same-size vector of the matching integer
 * element type (float -> int, double -> long, ...); integer element vectors
 * keep their own type. Per-lane lanes are the -1/0 predicate. */
TypeInfo *type_vector_cmp_result(Arena *perm, const TypeInfo *vec);

/* Return type of a `__builtin_<name>` that the lowering lowers to a direct
 * call of the libc function `<name>` (mirrors the __builtin_ mapping in
 * ir/lowering/expr.c).  Without the real signature the generic
 * implicit-declaration rule would type these as returning `int`, and the
 * lowering would then sign-extend the call result to 32 bits - corrupting
 * pointer returns (e.g. `__builtin_malloc` on a 48-bit JIT heap).
 * Returns NULL for builtins not in the libc-mapped set (they keep the
 * legacy `int` return, which the directly-lowered intrinsics never use). */
int type_get_target_long_size(void);
int type_get_target_ptr_size(void);

/* A libm alias has a fixed prototype. Typing it variadic would pass its
 * arguments in core registers on AArch32, where libm expects VFP ones. */
static inline bool type_builtin_is_libm(const char *name) {
    return name && strncmp(name, "__builtin_", 10) == 0 && zc_builtin_libm(name + 10, NULL);
}

static inline TypeInfo *type_builtin_libc_return(Arena *perm, const char *name,
                                                  bool long_double_is_double,
                                                  bool llp64) {
    if (!name || strncmp(name, "__builtin_", 10) != 0) return NULL;
    const char *base = name + 10;
    if (strcmp(base, "malloc") == 0 || strcmp(base, "calloc") == 0 ||
        strcmp(base, "realloc") == 0 || strcmp(base, "memcpy") == 0 ||
        strcmp(base, "memmove") == 0 || strcmp(base, "memchr") == 0 ||
        strcmp(base, "memset") == 0 ||
        strcmp(base, "return_address") == 0 || strcmp(base, "frame_address") == 0) {
        return type_pointer_to(perm, type_void(perm));
    }
    if (strcmp(base, "strlen") == 0 || strcmp(base, "object_size") == 0) {
        /* size_t: TYPE_KIND_LONG is always 64-bit here. */
        return type_get_target_ptr_size() == 4 ? type_uint(perm) : type_ulong(perm);
    }
    if (strcmp(base, "strcpy") == 0 || strcmp(base, "strncpy") == 0 ||
        strcmp(base, "strcat") == 0 || strcmp(base, "strchr") == 0 ||
        strcmp(base, "strrchr") == 0 || strcmp(base, "strstr") == 0 ||
        strcmp(base, "strdup") == 0 || strcmp(base, "strndup") == 0) {
        return type_pointer_to(perm, type_char(perm));
    }
    if (strcmp(base, "abort") == 0 || strcmp(base, "exit") == 0 ||
        strcmp(base, "free") == 0 || strcmp(base, "ia32_pause") == 0) {
        return type_void(perm);
    }
    if (strcmp(base, "sqrtf") == 0 || strcmp(base, "fabsf") == 0 ||
        strcmp(base, "copysignf") == 0 || strcmp(base, "huge_valf") == 0) return type_float(perm);
    if (strcmp(base, "sqrt") == 0 || strcmp(base, "fabs") == 0 ||
        strcmp(base, "copysign") == 0 || strcmp(base, "huge_val") == 0) return type_double(perm);
    if (strcmp(base, "sqrtl") == 0 || strcmp(base, "floorl") == 0 ||
        strcmp(base, "fabsl") == 0 || strcmp(base, "copysignl") == 0 || strcmp(base, "huge_vall") == 0 ||
        strcmp(base, "ceill") == 0 || strcmp(base, "roundl") == 0 ||
        strcmp(base, "truncl") == 0 || strcmp(base, "expl") == 0 ||
        strcmp(base, "logl") == 0 || strcmp(base, "log2l") == 0 ||
        strcmp(base, "log10l") == 0 || strcmp(base, "sinl") == 0 ||
        strcmp(base, "cosl") == 0 || strcmp(base, "tanl") == 0 ||
        strcmp(base, "fmaxl") == 0 || strcmp(base, "fminl") == 0 ||
        strcmp(base, "fmodl") == 0 || strcmp(base, "powl") == 0 ||
        strcmp(base, "atan2l") == 0) {
        TypeInfo *ld = type_double(perm);
        if (ld && !long_double_is_double) ld->is_long_double = true;
        return ld;
    }
    /* C23 FP special constants (Sprint 160): __builtin_inf{,f,l,f16,f32,
     * f64,f128,f32x,f64x,f128x,f16b} / __builtin_nan.../ __builtin_nans...
     * return the indicated floating type (the lowering emits a double-model
     * bit pattern; width follows the suffix). */
    {
        const char *spfx = NULL;
        size_t splen = 0;
        if (strncmp(base, "nans", 4) == 0 || strncmp(base, "nan", 3) == 0) {
            splen = (base[3] == 's') ? 4 : 3;
            spfx = base;
        } else if (strncmp(base, "inf", 3) == 0) {
            splen = 3;
            spfx = base;
        }
        if (spfx) {
            const char *sfx = spfx + splen;
            if (*sfx == 0) return type_double(perm);
            if (strcmp(sfx, "f") == 0) return type_float(perm);
            if (strcmp(sfx, "l") == 0) {
                TypeInfo *ld = type_double(perm);
                if (ld && !long_double_is_double) ld->is_long_double = true;
                return ld;
            }
            /* C23 width spellings: `16/16b/32` and the `f`-led forms
             * (the builtin names carry the full `f16/f32/f64/f128` suffix). */
            if (strcmp(sfx, "16") == 0 || strcmp(sfx, "16b") == 0 ||
                strcmp(sfx, "32") == 0 || strcmp(sfx, "f16") == 0 ||
                strcmp(sfx, "f16b") == 0 || strcmp(sfx, "f32") == 0) {
                return type_float(perm);
            }
            if (strcmp(sfx, "64") == 0 || strcmp(sfx, "32x") == 0 ||
                strcmp(sfx, "f64") == 0 || strcmp(sfx, "f32x") == 0) {
                return type_double(perm);
            }
            if (strcmp(sfx, "128") == 0 || strcmp(sfx, "64x") == 0 ||
                strcmp(sfx, "128x") == 0 || strcmp(sfx, "f128") == 0 ||
                strcmp(sfx, "f64x") == 0 || strcmp(sfx, "f128x") == 0) {
                /* The 128-family spellings return __float128 (the
                 * float128 object model), NOT a plain double: without
                 * the flag, consumers convert the lowering's
                 * address-form result as if it were an integer/double
                 * (the literal path sets the same flag, expr.c). */
                TypeInfo *qt = type_double(perm);
                if (qt) qt->is_float128 = true;
                return qt;
            }
        }
    }
    if (strcmp(base, "conjf") == 0) return type_complex(perm, type_float(perm));
    if (strcmp(base, "conj") == 0) return type_complex(perm, type_double(perm));
    if (strcmp(base, "conjl") == 0) {
        TypeInfo *elem = type_double(perm);
        if (elem && !long_double_is_double) elem->is_long_double = true;
        return type_complex(perm, elem);
    }
    /* C99 complex part extractors: expanded inline (real/imag half load),
     * return the element type. `l` variants use the double model. */
    if (strcmp(base, "crealf") == 0 || strcmp(base, "cimagf") == 0) return type_float(perm);
    if (strcmp(base, "creall") == 0 || strcmp(base, "cimagl") == 0) {
        TypeInfo *ld = type_double(perm);
        if (ld && !long_double_is_double) ld->is_long_double = true;
        return ld;
    }
    if (strcmp(base, "creal") == 0 || strcmp(base, "cimag") == 0) return type_double(perm);
    /* libm math builtins: the result type comes from the shared table that
     * the lowering also uses to pick the symbol and parameter types. */
    {
        char width = 'd';
        const ZcBuiltinLibm *m = zc_builtin_libm(base, &width);
        if (m) {
            /* Sema models long long (and LP64 long) as TYPE_KIND_LONG. */
            if (m->sig[0] == 'i') return type_int(perm);
            if (m->sig[0] == 'q') return type_long(perm);
            if (m->sig[0] == 'l') {
                return llp64 || type_get_target_long_size() == 4 ? type_int(perm) : type_long(perm);
            }
            if (width == 'f') return type_float(perm);
            TypeInfo *fp = type_double(perm);
            if (fp && width == 'l' && !long_double_is_double) fp->is_long_double = true;
            return fp;
        }
    }
    /* _Float128 spellings and huge_val. */
    {
        static const char *const dbl_m[] = {
            "fabs", "fmax", "fmin", "floor", "ceil", "round", "trunc",
            "fmod", "pow", "exp", "log", "log2", "log10", "sin", "cos",
            "tan", "atan2", "sinh", "cosh", "tanh", "copysign", "huge_val",
        };
        static const size_t ndbl = sizeof(dbl_m) / sizeof(dbl_m[0]);
        for (size_t mi = 0; mi < ndbl; mi++) {
            if (strcmp(base, dbl_m[mi]) == 0) return type_double(perm);
            char fb[64];
            snprintf(fb, sizeof(fb), "%sf", dbl_m[mi]);
            if (strcmp(base, fb) == 0) return type_float(perm);
            char qb[72];
            snprintf(qb, sizeof(qb), "%sf128", dbl_m[mi]);
            if (strcmp(base, qb) == 0) {
                /* _Float128 spelling (fabsf128, copysignf128,
                 * huge_valf128, ...): __float128 return. */
                TypeInfo *qt = type_double(perm);
                if (qt) qt->is_float128 = true;
                return qt;
            }
        }
    }
    if (strcmp(base, "memcmp") == 0 || strcmp(base, "strcmp") == 0 ||
        strcmp(base, "strncmp") == 0 || strcmp(base, "printf") == 0 ||
        strcmp(base, "fprintf") == 0 || strcmp(base, "sprintf") == 0 ||
        strcmp(base, "snprintf") == 0 || strcmp(base, "puts") == 0 ||
        strcmp(base, "putchar") == 0 || strcmp(base, "fputc") == 0 ||
        strcmp(base, "fputs") == 0) {
        return type_int(perm);
    }
    return NULL;
}

/* Predicates */
bool type_is_void(const TypeInfo *t);
bool type_is_bool(const TypeInfo *t);
bool type_is_integer(const TypeInfo *t);
bool type_is_floating(const TypeInfo *t);
bool type_is_arithmetic(const TypeInfo *t);
bool type_is_scalar(const TypeInfo *t);
bool type_is_pointer(const TypeInfo *t);
bool type_is_array(const TypeInfo *t);
bool type_is_function(const TypeInfo *t);
bool type_is_vector(const TypeInfo *t);
bool type_is_unsigned(const TypeInfo *t);

static inline bool type_is_struct(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_STRUCT;
}

static inline bool type_is_union(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_UNION;
}

static inline bool type_is_struct_or_union(const TypeInfo *t) {
    return t && (t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION);
}

static inline bool type_is_complex(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_COMPLEX;
}

static inline bool type_is_func_ptr(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_POINTER && t->details.pointer.base &&
           t->details.pointer.base->kind == TYPE_KIND_FUNCTION;
}

static inline bool type_is_callable(const TypeInfo *t) {
    return t && (t->kind == TYPE_KIND_FUNCTION || type_is_func_ptr(t));
}

static inline bool type_is_aggregate(const TypeInfo *t) {
    return t && (t->kind == TYPE_KIND_STRUCT || t->kind == TYPE_KIND_UNION || t->kind == TYPE_KIND_ARRAY);
}

/* Comparison and metrics */
bool   type_equal(const TypeInfo *a, const TypeInfo *b);
size_t type_size(const TypeInfo *t);
size_t type_align(const TypeInfo *t);
void   type_set_target_metrics(int ptr_sz, int long_sz);
void   type_set_target_vector_align(int cap);
int    type_get_target_ptr_size(void);
int    type_get_target_long_size(void);

/* Struct field access */
void type_add_field(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type);
void type_add_bitfield(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type, uint8_t bit_offset, uint8_t bit_width, bool is_signed);
void type_add_field_ext(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type, bool is_bitfield, uint8_t bit_offset, uint8_t bit_width, bool is_signed, bool is_flexible);
TypeInfo *type_find_field(const TypeInfo *struct_t, const char *name);
size_t type_get_field_offset(const TypeInfo *struct_t, const char *name);
struct StructField *type_find_field_info(const TypeInfo *struct_t, const char *name);

#ifdef __cplusplus
}
#endif
