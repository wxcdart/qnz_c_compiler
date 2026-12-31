/*
 * opt_licm_store_hoist_safety.c - Sprint 1489 (Joint 14) regression.
 *
 * opt_licm_store_hoist must not speculatively load before a loop header or
 * commit at loop exit when a store is inside a conditional branch or when a
 * top-tested loop may execute 0 trips on an arbitrary pointer (NULL/read-only).
 */
#include <stdio.h>

static int failures;

static void check(const char *name, int got, int want) {
    if (got != want) {
        printf("FAIL %s: got %d want %d\n", name, got, want);
        failures++;
    }
}

__attribute__((noinline)) static void zero_trip_store(int *p, int n) {
    for (int i = 0; i < n; i++) *p = 99;
}

__attribute__((noinline)) static void cond_store(int *p, int n, int flag) {
    for (int i = 0; i < n; i++) {
        if (flag) *p = 99;
    }
}

__attribute__((noinline)) static int bottom_tested_sum(int *p, const int *a, int n) {
    int i = 0;
    do {
        *p += a[i];
        i++;
    } while (i < n);
    return *p;
}

__attribute__((noinline)) static int local_accum(const int *a, int n) {
    int acc = 3;
    int *p = &acc;
    for (int i = 0; i < n; i++) *p += a[i];
    return acc;
}

__attribute__((noinline)) static void same_ptr_rw(int *a, int *b, int n) {
    for (int i = 0; i < n; i++) *a = *b + 1;
}

static const int ro_val = 77;

int main(void) {
    int x = 5;
    zero_trip_store(&x, 0);
    check("zero_trip_live", x, 5);
    zero_trip_store((int *)0, 0);
    zero_trip_store(&x, 3);
    check("nonzero_trip_store", x, 99);

    x = 5;
    cond_store(&x, 4, 0);
    check("cond_false_live", x, 5);
    cond_store((int *)0, 4, 0);
    cond_store((int *)&ro_val, 4, 0);
    check("cond_false_ro", ro_val, 77);
    cond_store(&x, 4, 1);
    check("cond_true_live", x, 99);

    int arr[4] = {10, 20, 30, 40};
    int s = 1;
    check("bottom_tested", bottom_tested_sum(&s, arr, 4), 101);
    check("local_accum_0", local_accum(arr, 0), 3);
    check("local_accum_4", local_accum(arr, 4), 103);

    int y = 10;
    same_ptr_rw(&y, &y, 4);
    check("same_ptr_rw", y, 14);

    if (failures == 0) printf("PASS\n");
    return failures ? 1 : 0;
}
