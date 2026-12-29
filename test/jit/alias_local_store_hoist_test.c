/*
 * alias_local_store_hoist_test.c - Sprint 1408 regression.
 *
 * LICM store hoisting delayed an invariant-address store (`*p = 5`,
 * p = &limit) to the loop exits and kept the value in an accumulator
 * temp, but the loop bound read the local directly (`i < limit`), so
 * it observed the stale slot: alias_local(100) summed 0..99 (4950)
 * instead of 0..4 (10) at -O2/-O3 on every ISA. The same hole let any
 * other in-loop access to the stored object (another pointer, a
 * global, an array element, a struct field, a narrower width, or a
 * direct slot store the exit commit overwrote) observe or lose the
 * delayed store. Store hoisting now refuses unless every other
 * in-loop memory access is proven disjoint by pointer origin.
 */

#include <stdio.h>

static int failures;

static void check(const char *name, int got, int want) {
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", name, got, want);
        failures++;
    }
}

static int alias_local(int n) {
    int limit = n;
    int *p = &limit;
    int s = 0;
    for (int i = 0; i < limit; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int other_ptr(void) {
    int limit = 100;
    int *p = &limit;
    int *q = &limit;
    int s = 0;
    for (int i = 0; i < *q; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int global_limit;

static int global_read(void) {
    global_limit = 100;
    int *p = &global_limit;
    int s = 0;
    for (int i = 0; i < global_limit; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int array_read(void) {
    int a[4] = {100, 0, 0, 0};
    int *p = &a[0];
    int s = 0;
    for (int i = 0; i < a[0]; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int struct_read(void) {
    struct ctx { int count; int dummy; } ctx = {100, 0};
    int *p = &ctx.count;
    int s = 0;
    for (int i = 0; i < ctx.count; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int narrow_read(void) {
    int limit = 100;
    int *p = &limit;
    short *q = (short *)&limit;
    int s = 0;
    for (int i = 0; i < *q; i++) {
        s += i;
        if (i == 3) *p = 5;
    }
    return s;
}

static int slot_write(void) {
    int x = 0;
    int *p = &x;
    for (int i = 0; i < 5; i++) {
        *p += 1;
        if (i == 2) x = 100;
    }
    return x;
}

/* Control: the disjoint accumulator pattern store hoisting exists
 * for must keep working (and keep hoisting). */
static int accum_ok(void) {
    int a[5] = {1, 2, 3, 4, 5};
    int sum = 0;
    int *p = &sum;
    for (int i = 0; i < 5; i++) *p += a[i];
    return sum;
}

int main(void) {
    check("alias_local", alias_local(100), 10);
    check("other_ptr", other_ptr(), 10);
    check("global_read", global_read(), 10);
    check("array_read", array_read(), 10);
    check("struct_read", struct_read(), 10);
    check("narrow_read", narrow_read(), 10);
    check("slot_write", slot_write(), 102);
    check("accum_ok", accum_ok(), 15);
    if (failures) {
        printf("alias_local store hoist: %d failures\n", failures);
        return 1;
    }
    printf("alias_local store hoist tests passed\n");
    return 0;
}
