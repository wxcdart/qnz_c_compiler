#ifndef ZERO_CC_TYPES_TYPE_FUNCS_H
#define ZERO_CC_TYPES_TYPE_FUNCS_H

/* Base Types */
static inline ZeroCCType zero_cc_type_void(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_VOID; t.size = 0; t.align = 1;
    return t;
}
static inline ZeroCCType zero_cc_type_bool(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_BOOL; t.size = 1; t.align = 1;
    return t;
}
/* Plain `char` in its signed representation (x86-64 SysV). On targets
 * whose ABI makes plain char unsigned, creation sites use
 * zero_cc_type_plain_char(c) (types/symbols.h), which flips the tag. */
static inline ZeroCCType zero_cc_type_char(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT8; t.size = 1; t.align = 1; t.is_plain_char = true;
    return t;
}
static inline ZeroCCType zero_cc_type_schar(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT8; t.size = 1; t.align = 1;
    return t;
}
static inline bool zc_matches_string_units(ZeroTypeTag tag, size_t width) {
    if (width == 2) return tag == TYPE_UINT16;
    if (width == 4) return tag == TYPE_INT32 || tag == TYPE_UINT32;
    return tag == TYPE_INT8 || tag == TYPE_UINT8;
}

static inline ZeroCCType zero_cc_type_uint8(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_UINT8; t.size = 1; t.align = 1;
    return t;
}
static inline ZeroCCType zero_cc_type_int16(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT16; t.size = 2; t.align = 2;
    return t;
}
static inline ZeroCCType zero_cc_type_uint16(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_UINT16; t.size = 2; t.align = 2;
    return t;
}
static inline ZeroCCType zero_cc_type_int(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT32; t.size = 4; t.align = 4;
    return t;
}
static inline ZeroCCType zero_cc_type_uint32(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_UINT32; t.size = 4; t.align = 4;
    return t;
}
static inline ZeroCCType zero_cc_type_int64(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT64; t.size = 8; t.align = 8;
    return t;
}
static inline ZeroCCType zero_cc_type_uint64(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_UINT64; t.size = 8; t.align = 8;
    return t;
}
/* GNU __int128 / unsigned __int128: 16-byte integer, 16-byte alignment
 * (matches GCC on x86-64). The value model lowers it through two 64-bit
 * halves; see the int128 codegen (isa/x86/x86_64.c). */
static inline ZeroCCType zero_cc_type_int128(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_INT128; t.size = 16; t.align = 16;
    return t;
}
static inline ZeroCCType zero_cc_type_uint128(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_UINT128; t.size = 16; t.align = 16;
    return t;
}
static inline ZeroCCType zero_cc_type_float(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_FLOAT; t.size = 4; t.align = 4;
    return t;
}
static inline ZeroCCType zero_cc_type_double(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_DOUBLE; t.size = 8; t.align = 8;
    return t;
}
/* AArch64 uses the 32-byte AAPCS64 cursor. Other targets retain the
 * internal target-pointer stream record. */
static inline ZeroCCType zero_cc_type_va_list(size_t pointer_size, bool aapcs64) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_STRUCT;
    t.size = aapcs64 ? 32 : 5 * pointer_size;
    t.align = pointer_size;
    snprintf(t.struct_name, sizeof(t.struct_name), "%s", "__builtin_va_list");
    return t;
}
/* C99 long double: the x86-64 SysV object is 16 bytes (80-bit extended
 * precision, 16-byte alignment); the compiler's value model lowers it
 * through the 64-bit double path. */
static inline ZeroCCType zero_cc_type_long_double(void) {
    ZeroCCType t = zero_cc_type_double();
    t.size = 16; t.align = 16; t.is_long_double = true;
    return t;
}
/* GNU __float128 (binary128): 16-byte object, 16-byte alignment.
 * The compiler's value model lowers it through the 64-bit double path
 * (value in the low 8 bytes; true quad precision is not implemented -
 * same object/value model as long double). */
static inline ZeroCCType zero_cc_type_float128(void) {
    ZeroCCType t = zero_cc_type_double();
    t.size = 16; t.align = 16; t.is_float128 = true;
    return t;
}
/* 16-byte wide-floating-point object lowered through the 64-bit double
 * value model (value in the low 8 bytes): long double and __float128.
 * Load/store/arith/ABI code that special-cases long double must treat
 * __float128 the same way. */
static inline bool zero_cc_type_is_wide_fp(const ZeroCCType *t) {
    return t && (t->is_long_double || t->is_float128);
}
/* C23 _Float16: 2-byte object carrying binary16 bits, tagged
 * TYPE_UINT16 so every storage path (locals, members, arrays, globals)
 * treats it as an unsigned short; is_half marks the value semantics. */
/* double -> IEEE binary16 bits, round-to-nearest-even, SINGLE rounding:
 * the 52-bit double mantissa is rounded directly to binary16 precision.
 * (The previous implementation rounded through float first, which
 * double-rounds in rare cases - a double just below a half-way point
 * whose float rounding lands exactly on it rounds the wrong way -
 * and disagreed with gcc's constant folding.) Mirrors the runtime
 * __truncdfhf2 in zero_rt/core/soft_float.c; keep the two in sync. */
static inline uint16_t zero_cc_double_to_half_bits(double d) {
    union { double d; uint64_t u; } v;
    v.d = d;
    uint64_t x = v.u;
    uint32_t sign = (uint32_t)((x >> 48) & 0x8000u);
    int exp = (int)((x >> 52) & 0x7ffu);
    uint64_t man = x & 0xfffffffffffffull;   /* 52 fraction bits */
    if (exp == 0x7ff) {
        /* Inf stays Inf; NaN keeps a payload (quiet bit + top bits). */
        if (man) return (uint16_t)(sign | 0x7c00u | 0x0200u | (uint32_t)(man >> 42));
        return (uint16_t)(sign | 0x7c00u);
    }
    if (exp == 0) return (uint16_t)sign;  /* zero / subnormal double -> +-0 */
    int e = exp - 1023;                   /* unbiased exponent */
    if (e > 15) return (uint16_t)(sign | 0x7c00u);   /* overflow -> Inf */
    if (e >= -14) {
        /* Normal half: round the mantissa from 52 to 10 bits, RNE. */
        uint64_t m = man >> 42;
        uint64_t rem = man & 0x3ffffffffffull;
        if (rem > 0x20000000000ull || (rem == 0x20000000000ull && (m & 1u))) {
            m++;
            if (m == 1024) {   /* mantissa carry: bump the exponent */
                m = 0;
                if (++e > 15) return (uint16_t)(sign | 0x7c00u);
            }
        }
        return (uint16_t)(sign | ((uint32_t)(e + 15) << 10) | (uint32_t)m);
    }
    /* Subnormal half (or zero): the value is sig * 2^(e-52) with the
     * implicit bit restored; the binary16 subnormal quantum is 2^-24,
     * so the result magnitude is RNE(sig >> (28 - e)). e >= -25 keeps
     * the shift within the significand; below that the value is under
     * half the quantum and rounds to (signed) zero. A result of 1024
     * is the minimum normal (0x0400), which the encoding gives for
     * free. */
    if (e < -25) return (uint16_t)sign;
    uint64_t sig = man | 0x10000000000000ull;
    int shift = 28 - e;                   /* 43..53 */
    uint64_t m = sig >> shift;
    uint64_t rem = sig & ((1ull << shift) - 1ull);
    uint64_t halfway = 1ull << (shift - 1);
    if (rem > halfway || (rem == halfway && (m & 1u))) m++;
    return (uint16_t)(sign | (uint32_t)m);
}

/* double -> bfloat16 bits, round-to-nearest-even, SINGLE rounding:
 * the 52-bit double mantissa is rounded directly to bfloat16's 7-bit
 * mantissa (bfloat16 shares float's 8-bit exponent, bias 127).
 * Mirrors the runtime __truncdfbf2 in zero_rt/core/soft_float.c;
 * keep the two in sync. */
static inline uint16_t zero_cc_double_to_bf16_bits(double d) {
    union { double d; uint64_t u; } v;
    v.d = d;
    uint64_t x = v.u;
    uint32_t sign = (uint32_t)((x >> 48) & 0x8000u);
    int exp = (int)((x >> 52) & 0x7ffu);
    uint64_t man = x & 0xfffffffffffffull;   /* 52 fraction bits */
    if (exp == 0x7ff) {
        /* Inf stays Inf; NaN keeps a payload (quiet bit + top bits). */
        if (man) return (uint16_t)(sign | 0x7f80u | 0x0040u | (uint32_t)(man >> 46));
        return (uint16_t)(sign | 0x7f80u);
    }
    if (exp == 0) return (uint16_t)sign;  /* zero / subnormal double -> +-0 */
    int e = exp - 1023;                   /* unbiased exponent */
    if (e > 127) return (uint16_t)(sign | 0x7f80u);   /* overflow -> Inf */
    uint64_t sig = man | 0x10000000000000ull;         /* 53-bit significand */
    if (e >= -126) {
        /* Normal bf16: round the significand from 53 to 8 bits, RNE. */
        uint64_t m = sig >> 45;
        uint64_t rem = sig & ((1ull << 45) - 1ull);
        if (rem > (1ull << 44) || (rem == (1ull << 44) && (m & 1u))) {
            m++;
            if (m == 256) {   /* significand carry: bump the exponent */
                m = 128;
                if (++e > 127) return (uint16_t)(sign | 0x7f80u);
            }
        }
        return (uint16_t)(sign | ((uint32_t)(e + 127) << 7) | (uint32_t)(m & 0x7fu));
    }
    /* Subnormal bf16 (or zero): the quantum is 2^-133, so the result
     * magnitude is RNE(sig >> -(e + 81)). e >= -135 keeps the shift
     * within the significand; below that the value is under half the
     * quantum and rounds to (signed) zero. A result of 128 is the
     * minimum normal (0x0080), which the encoding gives for free. */
    if (e < -135) return (uint16_t)sign;
    int shift = -(e + 81);                /* 46..54 */
    uint64_t m = sig >> shift;
    uint64_t rem = sig & ((shift >= 64) ? ~0ull : ((1ull << shift) - 1ull));
    uint64_t halfway = 1ull << (shift - 1);
    if (rem > halfway || (rem == halfway && (m & 1u))) m++;
    return (uint16_t)(sign | (uint32_t)m);
}

/* bfloat16 bits -> double, exact (bf16 is the top 16 bits of a float,
 * and float -> double is exact). */
static inline double zero_cc_bf16_bits_to_double(uint16_t b) {
    union { float f; uint32_t u; } v;
    v.u = ((uint32_t)b) << 16;
    return (double)v.f;
}

static inline ZeroCCType zero_cc_type_half(void) {
    ZeroCCType t = zero_cc_type_uint16();
    t.is_half = true;
    return t;
}
static inline ZeroCCType zero_cc_type_bf16(void) {
    ZeroCCType t = zero_cc_type_uint16();
    t.is_bf16 = true;
    return t;
}
static inline ZeroCCType zero_cc_type_float32(void) {
    ZeroCCType t = zero_cc_type_float();
    t.is_float32 = true;
    return t;
}
/* C23 _Decimal32/64/128: BID bit patterns in float/double-shaped
 * objects (4/8/16 bytes, xmm ABI like float/double/__float128). */
static inline void zero_cc_type_set_decimal_width(ZeroCCType *t, uint8_t width) {
    t->dec_width = width;
    t->is_decimal = width != 0;
}

static inline ZeroCCType zero_cc_type_decimal32(void) {
    ZeroCCType t = zero_cc_type_float();
    zero_cc_type_set_decimal_width(&t, 32);
    return t;
}
static inline ZeroCCType zero_cc_type_decimal64(void) {
    ZeroCCType t = zero_cc_type_double();
    zero_cc_type_set_decimal_width(&t, 64);
    return t;
}
static inline ZeroCCType zero_cc_type_decimal128(void) {
    ZeroCCType t = zero_cc_type_double();
    t.size = 16; t.align = 16;
    zero_cc_type_set_decimal_width(&t, 128);
    return t;
}
static inline ZeroCCType zero_cc_type_nullptr(void) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_NULLPTR; t.size = 8; t.align = 8;
    return t;
}
static inline ZeroCCType zero_cc_type_enum(const char *name) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_ENUM; t.size = 4; t.align = 4;
    if (name) snprintf(t.struct_name, sizeof(t.struct_name), "%s", name);
    return t;
}
static inline ZeroCCType zero_cc_type_user(int user_idx, size_t size, size_t align) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = (ZeroTypeTag)(TYPE_USER_0 + (user_idx & 3));
    t.size = size ? size : 16;
    t.align = align ? align : 16;
    return t;
}

typedef struct ZeroCCTypeNode {
    struct ZeroCCTypeNode *next;
    ZeroCCType type;
} ZeroCCTypeNode;

void zero_cc_type_pool_free(void);

/* Free every struct/union member array owned by `c` (registration
 * tables) plus the arrays held by the live type-pool nodes (nested
 * anonymous structs).  Call at the end of a compilation, while the pool is
 * still alive - after zero_cc_type_pool_free those nested arrays are
 * unreachable.  Distinct arrays are recorded (NOT freed) in the
 * compiler's members_arrays list; zero_cc_compiler_free is the single
 * point of release (the structs/typedefs tables persist across compiles,
 * and an array retired by a redefinition overwrite is unreachable from
 * the tables by end-of-compile).  Implemented in parser.c (needs the
 * pool list). */
void zero_cc_free_all_struct_arrays(ZeroCCCompiler *c);
/* Record a distinct member-array pointer in the compiler's ownership
 * list (see zero_cc_free_all_struct_arrays). */
void zero_cc_note_members_array(ZeroCCCompiler *c, ZeroCCStructMember *m);
ZeroCCType *zero_cc_type_alloc_base(const ZeroCCType *base);

/* Pool-resident fn_params array (flexible member behind a pool node, so
 * zero_cc_type_pool_free's free(curr) covers the whole allocation).
 * fn_params arrays are carried inside ZeroCCType values that get copied
 * by value into the function table (which outlives the pool) - a raw
 * malloc would leak (LeakSanitizer: `make asan`) or dangle (freed early);
 * the pool outlives the compilation (DWARF reads member base records
 * afterwards, Sprint 537) and is freed by zero_cc_compiler_free, the
 * next compilation's start, or LTO cleanup.  Implemented in parser.c
 * (needs the pool list). */
typedef struct ZeroCCTypePoolArrNode {
    struct ZeroCCTypeNode *next;
    size_t n_elems;
    ZeroCCType elems[];
} ZeroCCTypePoolArrNode;
void *zero_cc_type_pool_alloc_fn_params(size_t n);
int type_get_target_ptr_size(void);
int type_get_target_vector_align(void);

static inline ZeroCCType zero_cc_type_ptr(ZeroCCType *base) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    int psz = type_get_target_ptr_size();
    t.tag = TYPE_PTR; t.size = (size_t)psz; t.align = (size_t)psz;
    if (base) {
        t.base = zero_cc_type_alloc_base(base);
    } else {
        t.base = NULL;
    }
    return t;
}

/* C99 6.7.6.3: a parameter declared with function type is adjusted
 * to a pointer to that same function type, preserving its prototype. */
static inline ZeroCCType zero_cc_type_adjust_function_param(ZeroCCType type) {
    if (!type.is_func) return type;
    ZeroCCType ptr = zero_cc_type_ptr(&type);
    ptr.is_func_ptr = true;
    return ptr;
}

/* GNU vector type (`__attribute__((__vector_size__(N)))`). Reuses the
 * reserved TYPE_USER_0 tag with `base` pointing at the heap-allocated
 * element type and `array_len` holding the lane count (N / elem_size).
 * The type behaves like an opaque N-byte object for layout, but lowering
 * intercepts arithmetic, comparison, casts, and subscripting (see
 * semantic/promote.c and ir/lowering/expr.c) so it keeps vector
 * semantics instead of decaying to a pointer like a plain array. */
static inline bool zero_cc_type_is_vector(const ZeroCCType *t) {
    return t && t->tag == TYPE_USER_0;
}
static inline ZeroCCType zero_cc_type_vector(const ZeroCCType *elem, size_t n_bytes) {
    ZeroCCType t; memset(&t, 0, sizeof(t));
    t.tag = TYPE_USER_0;
    t.size = n_bytes;
    /* GNU: a vector's alignment is its size (power-of-two sizes), so
     * __m256 is 32-aligned and __m512 is 64-aligned like gcc.  Non-power-
     * of-two or wider-than-64 sizes keep 16. */
    if (n_bytes >= 2 && n_bytes <= 64 && (n_bytes & (n_bytes - 1)) == 0)
        t.align = n_bytes; /* Sprint 1494: sizes below 16 too */
    else if (n_bytes >= 16)
        t.align = 16;
    else
        t.align = (elem && elem->align) ? elem->align : 1;
    /* GCC caps vector alignment: AArch32 8, AArch64/RISC-V 16 (Sprint 1502). */
    if (t.align > (size_t)type_get_target_vector_align())
        t.align = (size_t)type_get_target_vector_align();
    if (elem) {
        t.base = zero_cc_type_alloc_base(elem);
        t.array_len = (elem->size > 0) ? n_bytes / elem->size : 0;
    } else {
        t.base = NULL;
        t.array_len = 0;
    }
    return t;
}

/* C99 6.2.5: _Complex T - two contiguous objects of element type `elem`
 * (real, then imaginary).  Same tag as the element so float-ness
 * detection keeps working; is_complex marks the complex semantics. */
static inline bool zero_cc_type_is_complex(const ZeroCCType *t) {
    return t && t->is_complex;
}
/* The three C/GNU spellings of the complex type specifier. */
static inline bool zero_cc_tok_is_complex_spec(const char *s) {
    return s && (strcmp(s, "_Complex") == 0 ||
                 strcmp(s, "__complex__") == 0 ||
                 strcmp(s, "__complex") == 0);
}
/* Sprint 524: _Atomic _Complex T aligns to the whole object (capped
 * at 16), unlike plain _Complex T which aligns to the element:
 * gcc x86-64 _Alignof(_Atomic _Complex double)=16 (plain 8),
 * _Atomic _Complex float=8 (plain 4), long double=16. */
static inline void zero_cc_type_atomic_complex_align(ZeroCCType *t) {
    if (t && t->is_atomic && t->is_complex && t->size > t->align) {
        size_t a = t->size > 16 ? 16 : t->size;
        if (a > t->align) t->align = a;
    }
}
static inline ZeroCCType zero_cc_type_complex(const ZeroCCType *elem) {
    ZeroCCType t;
    if (elem) {
        t = *elem;
        /* _Complex long double / _Complex _Float128: 32-byte object,
         * each part a 16-byte element slot holding the double-model
         * value in its low 8 bytes (imaginary part at +16). The
         * semantic TypeInfo already sizes it this way; collapsing the
         * element to double here made the two type systems disagree
         * on the stride, so parameter/return/va_arg halves landed at
         * +8 while body reads used +16 (and vice versa). */
        if (elem->is_long_double || elem->is_float128) {
            t.base = zero_cc_type_alloc_base(elem);
            t.size = 32;
            t.align = 16;
        } else {
            t.base = zero_cc_type_alloc_base(elem);
            t.size = elem->size * 2;
            t.align = elem->align > 0 ? elem->align : 8;
        }
    } else {
        ZeroCCType d = zero_cc_type_double();
        t = d;
        t.base = zero_cc_type_alloc_base(&d);
        t.size = 16;
        t.align = 16;
    }
    t.is_complex = true;
    t.is_vla = false;
    t.is_func = false;
    t.is_func_ptr = false;
    t.is_atomic = false;
    return t;
}

/* True when the type is, or contains (through array/pointer chains), a
 * VLA array or a struct/union with VLA members. Runtime `sizeof` on such
 * types loads the per-declaration runtime size slot (NODE_VLA_SLOT)
 * instead of using the static size. */
static inline int zc_type_chain_has_vla(ZeroCCType ty) {
    while (ty.tag == TYPE_ARRAY && ty.base) {
        if (ty.is_vla) return 1;
        ty = *ty.base;
    }
    if ((ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION) && ty.is_vla_struct) return 1;
    return 0;
}

static inline ZeroCCType zero_cc_type_array(ZeroCCType *base, ssize_t length) {
    ZeroCCType t;
    memset(&t, 0, sizeof(t));
    t.tag = TYPE_ARRAY;
    if (base) {
        t.base = zero_cc_type_alloc_base(base);
        if (length > 0) {
            t.size = base->size * length;
        } else {
            t.size = 0;
        }
        t.align = base->align;
    } else {
        t.base = NULL;
        t.size = 0;
        t.align = 8;
    }
    t.array_len = length;
    return t;
}

static inline ZeroCCType zero_cc_type_strip_qualifiers(ZeroCCType ty) {
    ty.is_const = false;
    ty.is_volatile = false;
    ty.is_restrict = false;
    ty.is_atomic = false;
    return ty;
}

/* ---------------------------------------------------------------------------
 * Canonical type classification predicates & accessors for ZeroCCType.
 * Synchronized with the TypeInfo predicates in semantic/type.h.
 * ------------------------------------------------------------------------- */
static inline bool zero_cc_type_is_void(const ZeroCCType *t) {
    return t && t->tag == TYPE_VOID;
}

static inline bool zero_cc_type_is_bool(const ZeroCCType *t) {
    return t && t->tag == TYPE_BOOL;
}

static inline bool zero_cc_type_is_integer(const ZeroCCType *t) {
    if (!t) return false;
    switch (t->tag) {
        case TYPE_BOOL:
        case TYPE_INT8:
        case TYPE_UINT8:
        case TYPE_INT16:
        case TYPE_UINT16:
        case TYPE_INT32:
        case TYPE_UINT32:
        case TYPE_INT64:
        case TYPE_UINT64:
        case TYPE_INT128:
        case TYPE_UINT128:
        case TYPE_ENUM:
            return true;
        default:
            return false;
    }
}

static inline bool zero_cc_type_is_floating(const ZeroCCType *t) {
    if (!t) return false;
    return t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE;
}

static inline bool zero_cc_type_is_arithmetic(const ZeroCCType *t) {
    return zero_cc_type_is_integer(t) || zero_cc_type_is_floating(t);
}

static inline bool zero_cc_type_is_pointer(const ZeroCCType *t) {
    return t && (t->tag == TYPE_PTR || t->tag == TYPE_NULLPTR);
}

static inline bool zero_cc_type_is_array(const ZeroCCType *t) {
    return t && t->tag == TYPE_ARRAY;
}

static inline bool zero_cc_type_is_function(const ZeroCCType *t) {
    return t && t->is_func;
}

static inline bool zero_cc_type_is_func_ptr(const ZeroCCType *t) {
    if (!t) return false;
    if (t->is_func_ptr) return true;
    return t->tag == TYPE_PTR && t->base && t->base->is_func;
}

static inline bool zero_cc_type_is_struct(const ZeroCCType *t) {
    return t && t->tag == TYPE_STRUCT;
}

static inline bool zero_cc_type_is_union(const ZeroCCType *t) {
    return t && t->tag == TYPE_UNION;
}

static inline bool zero_cc_type_is_struct_or_union(const ZeroCCType *t) {
    return t && (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION);
}

static inline bool zero_cc_type_is_unsigned(const ZeroCCType *t) {
    if (!t) return false;
    switch (t->tag) {
        case TYPE_BOOL:
        case TYPE_UINT8:
        case TYPE_UINT16:
        case TYPE_UINT32:
        case TYPE_UINT64:
        case TYPE_UINT128:
            return true;
        default:
            return false;
    }
}

static inline bool zero_cc_type_is_signed(const ZeroCCType *t) {
    if (!t) return false;
    switch (t->tag) {
        case TYPE_INT8:
        case TYPE_INT16:
        case TYPE_INT32:
        case TYPE_INT64:
        case TYPE_INT128:
            return true;
        default:
            return false;
    }
}

static inline bool zero_cc_type_is_scalar(const ZeroCCType *t) {
    return zero_cc_type_is_arithmetic(t) || zero_cc_type_is_pointer(t) || zero_cc_type_is_complex(t);
}

static inline bool zero_cc_type_is_aggregate(const ZeroCCType *t) {
    return zero_cc_type_is_struct_or_union(t) || zero_cc_type_is_array(t);
}

static inline size_t zero_cc_type_size(const ZeroCCType *t) {
    return t ? t->size : 0;
}

static inline size_t zero_cc_type_align(const ZeroCCType *t) {
    return t ? t->align : 0;
}

static inline const ZeroCCStructMember *zero_cc_type_find_member_info(const ZeroCCType *st, const char *name) {
    if (!st || !st->members || !name) return NULL;
    for (size_t i = 0; i < st->member_count; i++) {
        if (strcmp(st->members[i].name, name) == 0) {
            return &st->members[i];
        }
    }
    return NULL;
}

static inline size_t zero_cc_type_get_member_offset(const ZeroCCType *st, const char *name) {
    const ZeroCCStructMember *m = zero_cc_type_find_member_info(st, name);
    return m ? m->offset : 0;
}

static inline bool zero_cc_type_equal(const ZeroCCType *a, const ZeroCCType *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->tag != b->tag) return false;
    if (a->is_complex != b->is_complex) return false;
    if (a->is_long_double != b->is_long_double) return false;
    if (a->is_float128 != b->is_float128) return false;
    if (a->is_half != b->is_half) return false;
    if (a->is_bf16 != b->is_bf16) return false;
    if (a->is_decimal != b->is_decimal) return false;
    if (a->is_func != b->is_func) return false;
    if (a->is_func_ptr != b->is_func_ptr) return false;

    switch (a->tag) {
        case TYPE_VOID:
        case TYPE_BOOL:
        case TYPE_INT8:
        case TYPE_UINT8:
        case TYPE_INT16:
        case TYPE_UINT16:
        case TYPE_INT32:
        case TYPE_UINT32:
        case TYPE_INT64:
        case TYPE_UINT64:
        case TYPE_INT128:
        case TYPE_UINT128:
        case TYPE_FLOAT:
        case TYPE_DOUBLE:
        case TYPE_NULLPTR:
            return true;

        case TYPE_PTR:
            if (!a->base || !b->base) return a->base == b->base;
            return zero_cc_type_equal(a->base, b->base);

        case TYPE_ARRAY:
            if (a->array_len != b->array_len) return false;
            if (!a->base || !b->base) return a->base == b->base;
            return zero_cc_type_equal(a->base, b->base);

        case TYPE_STRUCT:
        case TYPE_UNION:
        case TYPE_ENUM:
            if (a->struct_name[0] && b->struct_name[0]) {
                return strcmp(a->struct_name, b->struct_name) == 0;
            }
            return a->size == b->size && a->align == b->align;

        case TYPE_USER_0:
        case TYPE_USER_1:
        case TYPE_USER_2:
        case TYPE_USER_3:
            if (a->size != b->size) return false;
            if (!a->base || !b->base) return a->base == b->base;
            return zero_cc_type_equal(a->base, b->base);

        default:
            return false;
    }
}

/* ---------------------------------------------------------------------------
 * Aggregate scalar-leaf walking (shared by the brace-initializer parser in
 * parser/ast_expr.h and the compound-literal lowering in ir/lowering/expr.c).
 * A "scalar leaf" is the smallest initializable unit in C layout order: a
 * scalar member, one element of an array member, or (recursively) the leaves
 * of a nested struct/union member.  Padding is not a leaf.
 * ------------------------------------------------------------------------- */
static inline bool zc_struct_resolve_scalar_leaf_bf(const ZeroCCType *st, size_t target_idx, size_t *cur_idx,
                                                     size_t base_off, size_t *out_off, size_t *out_sz,
                                                     bool *out_is_bf, uint8_t *out_boff, uint8_t *out_bw,
                                                     const char **out_flex_name, bool *out_is_float,
                                                     bool *out_sso, uint8_t *out_sso_unit,
                                                     bool *out_is_bool) {
    if (out_is_float) *out_is_float = false;
    if (out_is_bool) *out_is_bool = false;
    if (out_sso) *out_sso = false;
    if (out_sso_unit) *out_sso_unit = 0;
    if (!st || !st->members) return false;
    for (size_t i = 0; i < st->member_count; i++) {
        const ZeroCCStructMember *m = &st->members[i];
        if (m->is_flexible) {
            if (*cur_idx == target_idx) {
                if (out_flex_name) *out_flex_name = m->name;
                return false;
            }
            continue;
        }
        if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
            size_t count = m->size / m->base->size;
            if (target_idx < *cur_idx + count) {
                size_t a_idx = target_idx - *cur_idx;
                *out_off = base_off + m->offset + a_idx * m->base->size;
                *out_sz = m->base->size;
                if (out_is_bf) *out_is_bf = false;
                if (out_is_float) *out_is_float = (m->base->tag == TYPE_FLOAT || m->base->tag == TYPE_DOUBLE);
                if (out_is_bool) *out_is_bool = (m->base->tag == TYPE_BOOL);
                return true;
            }
            *cur_idx += count;
        } else if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base && m->base->member_count > 0) {
            if (zc_struct_resolve_scalar_leaf_bf(m->base, target_idx, cur_idx, base_off + m->offset,
                                                  out_off, out_sz, out_is_bf, out_boff, out_bw, out_flex_name, out_is_float,
                                                  out_sso, out_sso_unit, out_is_bool)) {
                return true;
            }
            if (out_flex_name && *out_flex_name) return false;
        } else if (m->is_complex) {
            /* C99 6.7.9: complex member = two scalar leaves (re, im). */
            size_t esz = (m->size >= 2) ? m->size / 2 : 8;
            if (target_idx < *cur_idx + 2) {
                size_t half = target_idx - *cur_idx;
                *out_off = base_off + m->offset + half * esz;
                *out_sz = esz;
                if (out_is_bf) *out_is_bf = false;
                if (out_is_float) *out_is_float = true;
                return true;
            }
            *cur_idx += 2;
        } else {
            if (*cur_idx == target_idx) {
                *out_off = base_off + m->offset;
                *out_sz = m->size;
                if (out_is_bf) *out_is_bf = m->is_bitfield;
                if (out_boff) *out_boff = m->bit_offset;
                if (out_bw) *out_bw = m->bit_width;
                if (out_is_float) *out_is_float = (m->tag == TYPE_FLOAT || m->tag == TYPE_DOUBLE);
                if (out_is_bool) *out_is_bool = (m->tag == TYPE_BOOL);
                if (out_sso) *out_sso = m->sso_be;
                if (out_sso_unit) *out_sso_unit = m->sso_unit;
                return true;
            }
            (*cur_idx)++;
        }
    }
    return false;
}

static inline bool zc_struct_resolve_scalar_leaf(const ZeroCCType *st, size_t target_idx, size_t *cur_idx,
                                                  size_t base_off, size_t *out_off, size_t *out_sz,
                                                  const char **out_flex_name, bool *out_is_float) {
    return zc_struct_resolve_scalar_leaf_bf(st, target_idx, cur_idx, base_off, out_off, out_sz,
                                             NULL, NULL, NULL, out_flex_name, out_is_float, NULL, NULL, NULL);
}

static inline size_t zc_object_count_scalar_leaves(const ZeroCCType *t) {
    if (!t) return 0;
    if (zero_cc_type_is_complex(t)) {
        /* C99 6.7.9: a complex scalar has two scalar leaves (re, im). */
        return 2;
    }
    if (t->tag == TYPE_ARRAY) {
        if (!t->base || t->array_len == 0) return 0;
        return t->array_len * zc_object_count_scalar_leaves(t->base);
    }
    if (t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) {
        /* GNU vector: N scalar lanes (element in base, count in array_len) */
        if (!t->base || t->array_len == 0) return 0;
        return t->array_len * zc_object_count_scalar_leaves(t->base);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        if (!t->members) return 0;
        size_t n = 0;
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (m->is_flexible) continue;
            if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                n += (m->size / m->base->size) * zc_object_count_scalar_leaves(m->base);
            } else if (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) {
                n += m->base ? zc_object_count_scalar_leaves(m->base) : 1;
            } else {
                n += m->is_complex ? 2 : 1;
            }
        }
        return n;
    }
    return 1;
}

static inline bool zc_object_resolve_scalar_leaf_bf(const ZeroCCType *t, size_t target_idx,
                                                     size_t *out_off, size_t *out_sz,
                                                     bool *out_is_bf, uint8_t *out_boff, uint8_t *out_bw,
                                                     bool *out_is_float,
                                                     bool *out_sso, uint8_t *out_sso_unit,
                                                     bool *out_is_bool) {
    if (out_is_bf) *out_is_bf = false;
    if (out_boff) *out_boff = 0;
    if (out_bw) *out_bw = 0;
    if (out_is_float) *out_is_float = false;
    if (out_sso) *out_sso = false;
    if (out_sso_unit) *out_sso_unit = 0;
    if (out_is_bool) *out_is_bool = false;
    if (!t) return false;
    if (t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) {
        /* GNU vector: lane i lives at i * elem_size */
        const ZeroCCType *el = t->base;
        if (!el || el->size == 0 || t->array_len == 0) return false;
        if (target_idx >= t->array_len) return false;
        *out_off = target_idx * el->size;
        *out_sz = el->size;
        if (out_is_float) *out_is_float = (el->tag == TYPE_FLOAT || el->tag == TYPE_DOUBLE);
        if (out_is_bool) *out_is_bool = (el->tag == TYPE_BOOL);
        return true;
    }
    if (t->tag == TYPE_ARRAY) {
        const ZeroCCType *el = t->base;
        if (!el || el->size == 0 || t->array_len == 0) return false;
        if (el->tag == TYPE_ARRAY || el->tag == TYPE_STRUCT || el->tag == TYPE_UNION) {
            size_t per = zc_object_count_scalar_leaves(el);
            if (per == 0 || target_idx >= t->array_len * per) return false;
            size_t ei = target_idx / per;
            size_t wi = target_idx % per;
            size_t sub_off, sub_sz;
            if (el->tag == TYPE_ARRAY) {
                if (!zc_object_resolve_scalar_leaf_bf(el, wi, &sub_off, &sub_sz, out_is_bf, out_boff, out_bw, out_is_float, out_sso, out_sso_unit, out_is_bool)) return false;
            } else {
                size_t ci = 0;
                const char *flex = NULL;
                if (!zc_struct_resolve_scalar_leaf_bf(el, wi, &ci, 0, &sub_off, &sub_sz, out_is_bf, out_boff, out_bw, &flex, out_is_float, out_sso, out_sso_unit, out_is_bool))
                    return false;
            }
            *out_off = ei * el->size + sub_off;
            *out_sz = sub_sz;
            return true;
        }
        /* scalar elements */
        if (target_idx >= t->array_len) return false;
        *out_off = target_idx * el->size;
        *out_sz = el->size;
        if (out_is_float) *out_is_float = (el->tag == TYPE_FLOAT || el->tag == TYPE_DOUBLE);
        if (out_is_bool) *out_is_bool = (el->tag == TYPE_BOOL);
        return true;
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        size_t ci = 0;
        const char *flex = NULL;
        return zc_struct_resolve_scalar_leaf_bf(t, target_idx, &ci, 0, out_off, out_sz, out_is_bf, out_boff, out_bw, &flex, out_is_float, out_sso, out_sso_unit, out_is_bool);
    }
    if (target_idx == 0) {
        *out_off = 0;
        *out_sz = t->size ? t->size : 4;
        if (out_is_float) *out_is_float = (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE);
        if (out_is_bool) *out_is_bool = (t->tag == TYPE_BOOL);
        return true;
    }
    return false;
}

static inline bool zc_object_resolve_scalar_leaf(const ZeroCCType *t, size_t target_idx,
                                                  size_t *out_off, size_t *out_sz, bool *out_is_float) {
    return zc_object_resolve_scalar_leaf_bf(t, target_idx, out_off, out_sz, NULL, NULL, NULL, out_is_float, NULL, NULL, NULL);
}

/* Stamp encoding for NODE_FLAG_INIT_ABS initializer elements:
 * desig_idx = (absolute byte offset within the aggregate) << 3 | size code,
 * size code = log2(element size) (1->0, 2->1, 4->2, 8->3).
 * When ZC_INIT_BF_TAG (bit 30) is set, bits 18..23 hold bit_offset and
 * bits 24..29 hold bit_width minus one (widths 1 through 64), while
 * bits 3..17 hold the byte offset.
 * (Bit 31 is ZC_INIT_ABS_TAG - free bits are exhausted, so the
 * scalar_storage_order("big-endian") flag is derived from the target
 * struct's member layout at the stored offset, not from the stamp.) */
#define ZC_INIT_BF_TAG              (1u << 30)
#define ZC_INIT_ABS_SIZE_CODE(sz)   (((sz) >= 8) ? 3u : (((sz) >= 4) ? 2u : (((sz) >= 2) ? 1u : 0u)))
#define ZC_INIT_ABS_STAMP(off, sz)  ((uint32_t)(ZC_INIT_ABS_TAG | (((off) << 3) | ZC_INIT_ABS_SIZE_CODE((sz)))))
#define ZC_INIT_BF_STAMP(off, sz, boff, bw) \
    ((uint32_t)(ZC_INIT_ABS_TAG | ZC_INIT_BF_TAG | \
                ((((uint32_t)(bw) - 1u) & 0x3Fu) << 24) | \
                (((uint32_t)(boff) & 0x3Fu) << 18) | \
                ((((uint32_t)(off) & 0x7FFFu) << 3) | ZC_INIT_ABS_SIZE_CODE((sz)))))
#define ZC_INIT_IS_BF(stamp)        (((stamp) & ZC_INIT_BF_TAG) != 0 && !ZC_INIT_IS_WIDE_BF(stamp))
#define ZC_INIT_BF_BOFF(stamp)      ((uint8_t)(((stamp) >> 18) & 0x3Fu))
#define ZC_INIT_BF_BW(stamp)        ((uint8_t)((((stamp) >> 24) & 0x3Fu) + 1u))
#define ZC_INIT_ABS_OFF(stamp)      (ZC_INIT_IS_WIDE_BF(stamp) ? ZC_INIT_WB_OFF(stamp) : (ZC_INIT_IS_BF(stamp) ? (size_t)(((stamp) >> 3) & 0x7FFFu) : (size_t)(((stamp) & 0x7FFFFFFFu) >> 3)))
#define ZC_INIT_ABS_SIZE(stamp)     ((size_t)1u << (size_t)((stamp) & 7u))

/* Wide bit-field stamp (Sprint 113): a 16-byte allocation unit where the
 * field does not fit the narrow stamp's 6-bit boff/bw fields (boff + bw >
 * 64).  Distinguished by size code 4 (16-byte unit; normal stamps cap at
 * 8).  Layout (bit 31 = ZC_INIT_ABS_TAG):
 *   bits  2..0  : 4 (wide marker)
 *   bit   3     : bit 6 of (boff + bw - 1)
 *   bits  6..4  : 0 (reserved)
 *   bits 17..7  : unit byte offset >> 4 (16-aligned, 32 KB aggregate cap)
 *   bits 24..18 : boff (0..127)
 *   bits 30..25 : (boff + bw - 1) & 0x3F   ("end-1"; bw = end - boff) */
#define ZC_INIT_IS_WIDE_BF(stamp)   ((bool)((stamp) & ZC_INIT_ABS_TAG) && ((stamp) & 7u) == 4u)
#define ZC_INIT_WIDE_BF_STAMP(off, boff, bw) \
    ((uint32_t)(ZC_INIT_ABS_TAG | 4u | \
                ((((uint32_t)(boff) + (uint32_t)(bw) - 1u) & 1u) << 3) | \
                ((((uint32_t)(off) >> 4) & 0x7FFu) << 7) | \
                (((uint32_t)(boff) & 0x7Fu) << 18) | \
                ((((uint32_t)(boff) + (uint32_t)(bw) - 1u) & 0x3Fu) << 25)))
#define ZC_INIT_WB_OFF(stamp)       ((size_t)(((stamp) >> 7) & 0x7FFu) << 4)
#define ZC_INIT_WB_BOFF(stamp)      ((uint8_t)(((stamp) >> 18) & 0x7Fu))
#define ZC_INIT_WB_ENDMINUS1(stamp) ((uint8_t)((((stamp) >> 25) & 0x3Fu) | \
                                                (((stamp) >> 3) & 1u) << 6))
#define ZC_INIT_WB_BW(stamp)        ((uint8_t)(ZC_INIT_WB_ENDMINUS1(stamp) + 1u - ZC_INIT_WB_BOFF(stamp)))

#endif /* ZERO_CC_TYPES_TYPE_FUNCS_H */
