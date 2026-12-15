#include "cases.h"

static Single global = {2.5f};
static __attribute__((noinline)) Single make(float x) {
    Single s = {x};
    return s;
}
static __attribute__((noinline)) Single identity(Single s) {
    return s;
}

int main(void) {
    Single local = {2.5f};
    Single a[2] = {{0.0f}, {2.5f}};
    struct { Single field; } nested = {{2.5f}};
    Single *volatile p = &local;
    if (!check_hfa(1, local, 3.5, 4.5f, 5)) return 1;
    if (!check_hfa(1, (Single){2.5f}, 3.5, 4.5f, 5)) return 2;
    if (!check_hfa(1, identity(make(2.5f)), 3.5, 4.5f, 5)) return 3;
    if (!check_hfa(1, global, 3.5, 4.5f, 5)) return 4;
    if (!check_hfa(1, a[1], 3.5, 4.5f, 5)) return 5;
    if (!check_hfa(1, nested.field, 3.5, 4.5f, 5)) return 6;
    if (!check_hfa(1, *p, 3.5, 4.5f, 5)) return 7;
    if (!check_stacked(FULL_VFP_VALUES, local, 3.5, 5)) return 8;
    if (!check_stacked(FULL_VFP_VALUES, a[1], 3.5, 5)) return 9;
    return 0;
}
