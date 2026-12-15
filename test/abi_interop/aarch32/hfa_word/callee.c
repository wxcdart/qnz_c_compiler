#include "cases.h"
int check_hfa(int a, Single s, double d, float f, int b) {
    return a == 1 && s.x == 2.5f && d == 3.5 && f == 4.5f && b == 5;
}

int check_stacked(FULL_VFP_ARGS, Single s, double d, int tail) {
    return f0 == 0.0f && f1 == 1.0f && f2 == 2.0f && f3 == 3.0f &&
        f4 == 4.0f && f5 == 5.0f && f6 == 6.0f && f7 == 7.0f &&
        f8 == 8.0f && f9 == 9.0f && f10 == 10.0f && f11 == 11.0f &&
        f12 == 12.0f && f13 == 13.0f && f14 == 14.0f && f15 == 15.0f &&
        s.x == 2.5f && d == 3.5 && tail == 5;
}
