#include "zero_cc/semantic/type.h"
#include <string.h>
#include "zero_cc/types/type_info.h"

/* Allocate and initialize a basic type */
static TypeInfo *make_basic(Arena *perm, TypeKind kind, uint32_t modifiers) {
    TypeInfo *t = type_new(perm);
    if (!t) return NULL;
    t->kind = kind;
    t->modifiers = modifiers;
    memset(&t->details, 0, sizeof(t->details));
    return t;
}

TypeInfo *type_void(Arena *perm) {
    return make_basic(perm, TYPE_KIND_VOID, TYPE_MOD_NONE);
}

TypeInfo *type_bool(Arena *perm) {
    return make_basic(perm, TYPE_KIND_BOOL, TYPE_MOD_NONE);
}

TypeInfo *type_char(Arena *perm) {
    return make_basic(perm, TYPE_KIND_CHAR, TYPE_MOD_PLAIN_CHAR);
}

TypeInfo *type_schar(Arena *perm) {
    return make_basic(perm, TYPE_KIND_CHAR, TYPE_MOD_NONE);
}

TypeInfo *type_plain_char(Arena *perm, bool is_unsigned) {
    return make_basic(perm, TYPE_KIND_CHAR,
                      TYPE_MOD_PLAIN_CHAR | (is_unsigned ? TYPE_MOD_UNSIGNED : TYPE_MOD_NONE));
}

TypeInfo *type_short(Arena *perm) {
    return make_basic(perm, TYPE_KIND_SHORT, TYPE_MOD_NONE);
}

TypeInfo *type_int(Arena *perm) {
    return make_basic(perm, TYPE_KIND_INT, TYPE_MOD_NONE);
}

TypeInfo *type_long(Arena *perm) {
    return make_basic(perm, TYPE_KIND_LONG, TYPE_MOD_NONE);
}

TypeInfo *type_float(Arena *perm) {
    return make_basic(perm, TYPE_KIND_FLOAT, TYPE_MOD_NONE);
}

TypeInfo *type_double(Arena *perm) {
    return make_basic(perm, TYPE_KIND_DOUBLE, TYPE_MOD_NONE);
}

TypeInfo *type_uchar(Arena *perm) {
    return make_basic(perm, TYPE_KIND_CHAR, TYPE_MOD_UNSIGNED);
}

TypeInfo *type_ushort(Arena *perm) {
    return make_basic(perm, TYPE_KIND_SHORT, TYPE_MOD_UNSIGNED);
}

TypeInfo *type_uint(Arena *perm) {
    return make_basic(perm, TYPE_KIND_INT, TYPE_MOD_UNSIGNED);
}

TypeInfo *type_ulong(Arena *perm) {
    return make_basic(perm, TYPE_KIND_LONG, TYPE_MOD_UNSIGNED);
}

/* GNU __int128 / unsigned __int128 (16-byte integer). */
TypeInfo *type_int128(Arena *perm) {
    return make_basic(perm, TYPE_KIND_INT128, TYPE_MOD_NONE);
}

TypeInfo *type_uint128(Arena *perm) {
    return make_basic(perm, TYPE_KIND_INT128, TYPE_MOD_UNSIGNED);
}

/* C99 6.4.4.1p6: the type of an integer constant.
 * Suffix (bit0 = u, bit1 = l, bit2 = ll) fixes the type even when the value
 * fits in a narrower type (1ULL is long long, not int).  Unsuffixed: the
 * first of int / unsigned int / long / long long in which the value fits;
 * hex/binary constants that wrap past 2^63 arrive negative and are
 * unsigned long long. */
TypeInfo *type_int_literal(Arena *perm, uint8_t suffix, int64_t value) {
    if (suffix & 16) {                   /* wb / uwb: C23 bit-precise integer */
        return (suffix & 0x01) ? type_ulong(perm) : type_long(perm);
    }
    if (suffix & 0x04) {                 /* ll: always 64-bit */
        return (suffix & 0x01) ? type_ulong(perm) : type_long(perm);
    }
    if (suffix & 0x02) {                 /* l: target long width (4 on ILP32/LLP64, 8 on LP64) */
        if (type_get_target_long_size() == 4) {
            if (suffix & 0x01) {
                return (value < 0 || value > INT64_C(0xFFFFFFFF))
                           ? type_ulong(perm) : type_uint(perm);
            }
            if (value < 0) return type_ulong(perm);
            if (value > INT64_C(0xFFFFFFFF)) return type_long(perm);
            if (value > INT32_MAX) return type_uint(perm); /* hex/octal */
            return type_int(perm);
        }
        return (suffix & 0x01) ? type_ulong(perm) : type_long(perm);
    }
    if (suffix & 0x01) {                 /* u: unsigned int (long if too large) */
        return (value > INT64_C(0xFFFFFFFF)) ? type_ulong(perm) : type_uint(perm);
    }
    if (value < 0) return type_ulong(perm);          /* wrapped 64-bit hex literal */
    if (value > INT64_C(0xFFFFFFFF)) return type_long(perm);
    if (value > INT32_MAX) return type_uint(perm);
    return type_int(perm);
}

TypeInfo *type_pointer_to(Arena *perm, TypeInfo *base) {
    TypeInfo *t = make_basic(perm, TYPE_KIND_POINTER, TYPE_MOD_NONE);
    if (!t) return NULL;
    t->details.pointer.base = base;
    return t;
}

TypeInfo *type_array_of(Arena *perm, TypeInfo *base, size_t count) {
    TypeInfo *t = make_basic(perm, TYPE_KIND_ARRAY, TYPE_MOD_NONE);
    if (!t) return NULL;
    t->details.array.base = base;
    t->details.array.count = count;
    return t;
}

/* GNU vector type. `size_bytes` is the full vector width (the
 * __vector_size__ argument); the lane count is derived from the element
 * size. Reuses the `array` union member (base = element type, count =
 * lane count) so the vector's size stays count * sizeof(element). */
TypeInfo *type_vector(Arena *perm, TypeInfo *elem, size_t size_bytes) {
    TypeInfo *t = make_basic(perm, TYPE_KIND_VECTOR, TYPE_MOD_NONE);
    if (!t) return NULL;
    t->details.array.base = elem;
    size_t esz = type_size(elem);
    t->details.array.count = (esz > 0 && size_bytes >= esz) ? (size_bytes / esz) : 0;
    return t;
}

TypeInfo *type_vector_cmp_result(Arena *perm, const TypeInfo *vec) {
    if (!vec || !type_is_vector(vec)) return (TypeInfo *)vec;
    const TypeInfo *el = vec->details.array.base;
    if (!el || !type_is_floating(el)) return (TypeInfo *)vec;
    size_t esz = type_size(el);
    /* Matching signed integer element of the same width (float -> int,
     * double -> long on LP64). */
    TypeInfo *iel;
    if (esz == 1) iel = type_schar(perm);
    else if (esz == 2) iel = type_short(perm);
    else if (esz == 4) iel = type_int(perm);
    else iel = type_long(perm);
    if (!iel) return (TypeInfo *)vec;
    return type_vector(perm, (TypeInfo *)iel, type_size(vec));
}

TypeInfo *type_function(Arena *perm, TypeInfo *ret, TypeInfo **params, size_t param_cnt, bool is_variadic) {
    TypeInfo *t = make_basic(perm, TYPE_KIND_FUNCTION, TYPE_MOD_NONE);
    if (!t) return NULL;
    t->details.function.ret = ret;
    t->details.function.param_cnt = param_cnt;
    t->details.function.is_variadic = is_variadic;
    // FIX: Only copy params if both param_cnt > 0 AND params is non-NULL
    // This prevents memcpy from NULL when external function signatures are malformed
    if (param_cnt > 0 && params != NULL) {
        TypeInfo **p_copy = (TypeInfo **)arena_alloc(perm, param_cnt * sizeof(TypeInfo *));
        if (p_copy) {
            memcpy(p_copy, params, param_cnt * sizeof(TypeInfo *));
            t->details.function.params = p_copy;
        } else {
            t->details.function.params = NULL;
        }
    } else {
        t->details.function.params = NULL;
    }
    return t;
}

bool type_is_void(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_VOID;
}

bool type_is_bool(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_BOOL;
}

bool type_is_integer(const TypeInfo *t) {
    if (!t) return false;
    switch (t->kind) {
        case TYPE_KIND_BOOL:
        case TYPE_KIND_CHAR:
        case TYPE_KIND_SHORT:
        case TYPE_KIND_INT:
        case TYPE_KIND_LONG:
        case TYPE_KIND_INT128:
        case TYPE_KIND_ENUM:
            return true;
        default:
            return false;
    }
}

bool type_is_floating(const TypeInfo *t) {
    if (!t) return false;
    return t->kind == TYPE_KIND_FLOAT || t->kind == TYPE_KIND_DOUBLE;
}

bool type_is_arithmetic(const TypeInfo *t) {
    return type_is_integer(t) || type_is_floating(t);
}

bool type_is_scalar(const TypeInfo *t) {
    if (!t) return false;
    return type_is_arithmetic(t) || type_is_pointer(t) || t->kind == TYPE_KIND_COMPLEX;
}

bool type_is_pointer(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_POINTER;
}

bool type_is_array(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_ARRAY;
}

bool type_is_function(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_FUNCTION;
}

bool type_is_vector(const TypeInfo *t) {
    return t && t->kind == TYPE_KIND_VECTOR;
}

bool type_is_unsigned(const TypeInfo *t) {
    return t && ((t->modifiers & TYPE_MOD_UNSIGNED) != 0);
}

bool type_equal(const TypeInfo *a, const TypeInfo *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->kind != b->kind) return false;
    /* Basic unsigned vs signed check */
    if ((a->modifiers & TYPE_MOD_UNSIGNED) != (b->modifiers & TYPE_MOD_UNSIGNED)) {
        return false;
    }
    if ((a->modifiers & TYPE_MOD_PLAIN_CHAR) != (b->modifiers & TYPE_MOD_PLAIN_CHAR)) {
        return false;
    }

    switch (a->kind) {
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
            return type_equal(a->details.pointer.base, b->details.pointer.base);

        case TYPE_KIND_ARRAY:
            if (a->details.array.count != b->details.array.count) return false;
            return type_equal(a->details.array.base, b->details.array.base);

        case TYPE_KIND_FUNCTION: {
            if (a->details.function.is_variadic != b->details.function.is_variadic) return false;
            if (a->details.function.param_cnt != b->details.function.param_cnt) return false;
            if (!type_equal(a->details.function.ret, b->details.function.ret)) return false;
            for (size_t i = 0; i < a->details.function.param_cnt; ++i) {
                if (!type_equal(a->details.function.params[i], b->details.function.params[i])) {
                    return false;
                }
            }
            return true;
        }

        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION:
        case TYPE_KIND_ENUM:
            if (a->details.record.tag && b->details.record.tag) {
                return strcmp(a->details.record.tag, b->details.record.tag) == 0;
            }
            if (!a->details.record.tag && !b->details.record.tag) {
                return a->details.record.size == b->details.record.size &&
                       a->details.record.align == b->details.record.align;
            }
            return false;

        default:
            return false;
    }
}

static int s_target_ptr_size = 8;
static int s_target_long_size = 8;
static int s_target_vector_align = 64;

void type_set_target_metrics(int ptr_sz, int long_sz) {
    s_target_ptr_size = (ptr_sz > 0) ? ptr_sz : 8;
    s_target_long_size = (long_sz > 0) ? long_sz : 8;
}

void type_set_target_vector_align(int cap) { s_target_vector_align = cap; }

int type_get_target_vector_align(void) { return s_target_vector_align; }

int type_get_target_ptr_size(void) {
    return s_target_ptr_size;
}

int type_get_target_long_size(void) {
    return s_target_long_size;
}

size_t type_size(const TypeInfo *t) {
    if (!t) return 0;
    switch (t->kind) {
        case TYPE_KIND_VOID:
            return 0; // In standard C, sizeof(void) is incomplete / 0 (GNU C allows 1)
        case TYPE_KIND_BOOL:
            return 1;
        case TYPE_KIND_CHAR:
            return 1;
        case TYPE_KIND_SHORT:
            return 2;
        case TYPE_KIND_INT:
            return 4;
        case TYPE_KIND_LONG:
            return 8;
        case TYPE_KIND_INT128:
            return 16;
        case TYPE_KIND_FLOAT:
            return 4;
        case TYPE_KIND_DOUBLE:
            if (t->is_decimal) return t->dec_width == 128 ? 16 : 8;
            return (t->is_long_double || t->is_float128) ? 16 : 8;
        case TYPE_KIND_POINTER:
            return (size_t)s_target_ptr_size;
        case TYPE_KIND_ARRAY:
            return t->details.array.count * type_size(t->details.array.base);
        case TYPE_KIND_VECTOR:
            return t->details.array.count * type_size(t->details.array.base);
        case TYPE_KIND_FUNCTION:
            return 0;
        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION:
            return t->details.record.size;
        case TYPE_KIND_ENUM:
            return 4;
        case TYPE_KIND_COMPLEX:
            /* Two-element object: real half first, then imaginary. */
            return 2 * type_size(t->details.array.base);
        default:
            return 0;
    }
}

size_t type_align(const TypeInfo *t) {
    if (!t) return 0;
    switch (t->kind) {
        case TYPE_KIND_VOID:
            return 1;
        case TYPE_KIND_BOOL:
            return 1;
        case TYPE_KIND_CHAR:
            return 1;
        case TYPE_KIND_SHORT:
            return 2;
        case TYPE_KIND_INT:
            return 4;
        case TYPE_KIND_LONG:
            return 8;
        case TYPE_KIND_INT128:
            return 16;
        case TYPE_KIND_FLOAT:
            return 4;
        case TYPE_KIND_DOUBLE:
            if (t->is_decimal) return t->dec_width == 128 ? 16 : 8;
            return (t->is_long_double || t->is_float128) ? 16 : 8;
        case TYPE_KIND_POINTER:
            return (size_t)s_target_ptr_size;
        case TYPE_KIND_ARRAY:
            return type_align(t->details.array.base);
        case TYPE_KIND_VECTOR: {
            size_t esz = type_size(t->details.array.base);
            /* Vectors align to their element width, capped at 16 bytes
             * (matches GCC for register-sized vectors; oversized vectors
             * also get 16, which is all the codegen needs). */
            size_t ea = type_align(t->details.array.base);
            size_t sz = esz * t->details.array.count;
            if (sz >= 16) return 16;
            return ea > esz ? ea : esz;
        }
        case TYPE_KIND_FUNCTION:
            return 1;
        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION:
            return t->details.record.align ? t->details.record.align : 1;
        case TYPE_KIND_ENUM:
            return 4;
        case TYPE_KIND_COMPLEX: {
            /* Matches GCC on x86-64: _Alignof(_Complex double) = 16,
             * _Alignof(_Complex float) = 8. */
            size_t ea = type_align(t->details.array.base);
            size_t es = type_size(t->details.array.base);
            if (es == 8) return 16;
            return ea > es ? ea : es;
        }
        default:
            return 1;
    }
}

/* Add a field with full attributes (bitfield + flexible array member) to a struct/union type */
void type_add_field_ext(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type,
                        bool is_bitfield, uint8_t bit_offset, uint8_t bit_width, bool is_signed, bool is_flexible) {
    if (!struct_t || !name || !field_type) return;

    // Allocate or grow field array
    size_t new_count = struct_t->details.record.field_count + 1;
    void *new_fields = arena_alloc(perm, new_count * sizeof(struct StructField));
    if (!new_fields) return;

    // Copy existing fields
    if (struct_t->details.record.fields) {
        memcpy(new_fields, struct_t->details.record.fields, struct_t->details.record.field_count * sizeof(struct StructField));
    }

    // Add new field
    struct StructField *fields = (struct StructField *)new_fields;
    /* Copy the name into the permanent arena: callers may pass pointers into
     * the token buffer, which is reallocated/freed during parsing. */
    size_t nlen = strlen(name) + 1;
    char *name_copy = (char *)arena_alloc(perm, nlen);
    if (name_copy) memcpy(name_copy, name, nlen);
    memset(&fields[new_count - 1], 0, sizeof(struct StructField));
    fields[new_count - 1].name = name_copy ? name_copy : name;
    fields[new_count - 1].offset = offset;
    fields[new_count - 1].type = field_type;
    fields[new_count - 1].is_bitfield = is_bitfield || (bit_width > 0);
    fields[new_count - 1].bit_offset = bit_offset;
    fields[new_count - 1].bit_width = bit_width;
    fields[new_count - 1].is_signed = is_signed;
    fields[new_count - 1].is_flexible = is_flexible;
    fields[new_count - 1].sso_be = false;
    fields[new_count - 1].sso_unit = 0;

    struct_t->details.record.fields = fields;
    struct_t->details.record.field_count = new_count;
}

/* Add a field to a struct type */
void type_add_field(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type) {
    type_add_field_ext(perm, struct_t, name, offset, field_type, false, 0, 0, false, false);
}

/* Add a bit-field to a struct type */
void type_add_bitfield(Arena *perm, TypeInfo *struct_t, const char *name, size_t offset, TypeInfo *field_type, uint8_t bit_offset, uint8_t bit_width, bool is_signed) {
    type_add_field_ext(perm, struct_t, name, offset, field_type, true, bit_offset, bit_width, is_signed, false);
}

/* Find full field info by name in a struct type */
struct StructField *type_find_field_info(const TypeInfo *struct_t, const char *name) {
    if (!struct_t || !name) return NULL;
    if (!struct_t->details.record.fields) return NULL;

    for (size_t i = 0; i < struct_t->details.record.field_count; i++) {
        if (strcmp(struct_t->details.record.fields[i].name, name) == 0) {
            return &struct_t->details.record.fields[i];
        }
    }
    return NULL;
}

/* Find a field by name in a struct type */
TypeInfo *type_find_field(const TypeInfo *struct_t, const char *name) {
    struct StructField *fld = type_find_field_info(struct_t, name);
    return fld ? fld->type : NULL;
}

/* Get field offset by name */
size_t type_get_field_offset(const TypeInfo *struct_t, const char *name) {
    struct StructField *fld = type_find_field_info(struct_t, name);
    return fld ? fld->offset : 0;
}

/* ---------------------------------------------------------------------------
 * zero_cc_type_to_typeinfo memo state (declared extern in jit/type_info.h).
 *
 * Defined HERE (not as `static` locals of the `static inline` converter) so
 * there is exactly ONE memo for the whole process: a function-static inside
 * a `static inline` header function yields one copy per including object
 * file, which fragments the memo and defeats an external reset.  The memo
 * persists across top-level calls within one compilation (Sprint 124:
 * re-expanding the shared struct DAG per call blew the perm arena past
 * 4 GB on sqlite3.c) and is reset at the start of each compilation by
 * zero_cc_compile_c99 -> zero_cc_t2ti_memo_reset(): the perm arena is
 * per-compile, so any entry left over from a previous TU dangles the moment
 * that arena is freed (and malloc address-reuse made the old perm-pointer
 * ring heuristic mis-detect "same compilation" for every multi-TU AOT run).
 * ------------------------------------------------------------------------- */
int zc_t2ti_depth = 0;
ZCT2TIMemo *zc_t2ti_memo = NULL;
size_t zc_t2ti_memo_cap = 0;
size_t zc_t2ti_memo_cnt = 0;
