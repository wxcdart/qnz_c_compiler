#include "cases.h"

static Pair global = {100.125, -3.25};
static int side;
static __attribute__((noinline)) One pass_one(One s) { return s; }
static __attribute__((noinline)) Pair pass_pair(Pair s) { return s; }
static __attribute__((noinline)) int relay(Pair s) {
    return check_pair(11, s, 2.5, 13);
}
static __attribute__((noinline)) int update(Pair *p) {
    ++side;
    p->y = -3.25;
    return side;
}

int main(void) {
    One a = {-775.0};
    Pair b = {100.125, -3.25};
    TwoFloats f = {1.25f, -4.5f};
    One c = pass_one(a);
    Pair e = pass_pair(b);
    Pair arr[2] = {{0, 0}, {100.125, -3.25}};
    Pair *volatile p = &e;
    if (!check_one(11, c, 2.5, 13)) return 1;
    if (!check_pair(11, e, 2.5, 13)) return 2;
    if (!check_floats(f)) return 3;
    if (!relay(e)) return 4;
    if (!check_stack(0, 1, 2, 3, 4, 5, 6, 7, 11, e, 2.5, 13)) return 5;
    e.y = 0.0;
    if (!check_pair(11, (update(&e), e), 2.5, 13) || side != 1) return 6;
    if (!check_pair(11, global, 2.5, 13)) return 7;
    if (!check_pair(11, arr[1], 2.5, 13)) return 8;
    if (!check_pair(11, *p, 2.5, 13)) return 9;
    if (!check_pair(11, pass_pair((Pair){100.125, -3.25}), 2.5, 13)) return 10;
    return 0;
}
