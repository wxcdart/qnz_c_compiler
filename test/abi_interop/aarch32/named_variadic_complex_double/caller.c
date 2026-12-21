#include "cases.h"
int exercise(void) {
    double _Complex val;
    __real__ val = 3.25;
    __imag__ val = -7.5;
    unsigned a = cx_first(val, 41, 73);
    unsigned b = cx_split(29, val, 41, 73);
    unsigned c = cx_spill(29, 13, 19, val, 41, 73);
    unsigned d = fixed_ctrl(val, 41, 73);
    unsigned e = real_ctrl(29, 3.25, 41, 73);
    unsigned f = cx_padded(29, 13, 19, 23, 31, val, 41, 73, -1.25);
    int (*volatile indirect)(int, double _Complex, int, ...) = cx_split;
    unsigned g = indirect(29, val, 41, 73);
    return a | (b << 5) | (c << 10) | (d << 15) | (e << 20) | (f << 25) | (g ? 1u << 30 : 0);
}
