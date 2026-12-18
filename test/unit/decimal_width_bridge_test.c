/* The decimal width must follow the scalar, not the enclosing object size. */
#include <stdio.h>

#include "zero_cc/types/type_info.h"

static int check_width(Arena *perm, ZeroCCType leaf, uint8_t width) {
    ZeroCCType row = zero_cc_type_array(&leaf, 2);
    ZeroCCType plane = zero_cc_type_array(&row, 3);
    ZeroCCType ptr = zero_cc_type_ptr(&plane);
    TypeInfo *sem = zero_cc_type_to_typeinfo(perm, ptr);
    if (!type_is_pointer(sem)) return 0;
    TypeInfo *outer = sem->details.pointer.base;
    if (!type_is_array(outer) || outer->dec_width != 0) return 0;
    TypeInfo *inner = outer->details.array.base;
    if (!type_is_array(inner) || inner->dec_width != 0) return 0;
    TypeInfo *scalar = inner->details.array.base;
    if (!scalar || scalar->dec_width != width || sem->dec_width != 0) return 0;

    ZeroCCType round_trip = typeinfo_to_zero_cc_type(sem);
    if (!zero_cc_type_equal(&ptr, &round_trip) ||
        !zero_cc_type_matches_typeinfo(&round_trip, sem)) return 0;
    const ZeroCCType *result = round_trip.base->base->base;
    if (result->dec_width != width || result->size != width / 8 ||
        result->align != width / 8) return 0;

    /* Erasing the width alone must not be masked by the old classification
     * marker or by the still-correct layout in either representation. */
    ZeroCCType erased = leaf;
    erased.dec_width = 0;
    TypeInfo *erased_sem = zero_cc_type_to_typeinfo(perm, erased);
    if (!erased_sem || erased_sem->dec_width != 0) return 0;
    scalar->dec_width = 0;
    return typeinfo_to_zero_cc_type(scalar).dec_width == 0;
}

int main(void) {
    Arena *perm = arena_create(4096);
    if (!perm) return 1;
    int ok = check_width(perm, zero_cc_type_decimal32(), 32) &&
             check_width(perm, zero_cc_type_decimal64(), 64) &&
             check_width(perm, zero_cc_type_decimal128(), 128);
    zero_cc_type_pool_free();
    arena_destroy(perm);
    if (!ok) fputs("decimal scalar width lost or inferred from layout\n", stderr);
    return ok ? 0 : 1;
}
