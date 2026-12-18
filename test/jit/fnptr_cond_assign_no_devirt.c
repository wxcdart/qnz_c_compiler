#include <stdio.h>

static int target_custom(int x) { return x + 100; }
static int target_fallback(int x) { return x + 1; }
static int target_alt(int x) { return x + 200; }

static int (*g_hook)(int) = target_custom;
static int (*g_null)(int) = 0;
static int (*g_mut)(int) = target_fallback;

static int call_with_fallback(int (*initial)(int), int v) {
    int (*fp)(int) = initial;
    if (!fp)
        fp = target_fallback;
    return fp(v);
}

static int call_branch(int cond, int v) {
    int (*fp)(int);
    if (cond)
        fp = target_custom;
    else
        fp = target_alt;
    return fp(v);
}

int main(void) {
    if (call_with_fallback(g_hook, 5) != 105) {
        fprintf(stderr, "FAIL: non-null hook\n");
        return 1;
    }
    if (call_with_fallback(g_null, 5) != 6) {
        fprintf(stderr, "FAIL: null fallback\n");
        return 1;
    }
    if (call_branch(1, 5) != 105) {
        fprintf(stderr, "FAIL: branch true\n");
        return 1;
    }
    if (call_branch(0, 5) != 205) {
        fprintf(stderr, "FAIL: branch false\n");
        return 1;
    }
    g_mut = target_alt;
    if (g_mut(5) != 205) {
        fprintf(stderr, "FAIL: mutable global\n");
        return 1;
    }
    printf("PASS: fnptr_cond_assign_no_devirt\n");
    return 0;
}
