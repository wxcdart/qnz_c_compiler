#include "cases.h"
int main(void) {
    if (!reg_float(3.5f, 17, -8.0f)) return 1;
    if (!reg_double(17, 2.5, 31)) return 2;
    if (!named_pair(3.5f, 17, 2.5, 31)) return 3;
    if (!stacked(1, 2, 3, 3.5f, 17, 2.5, -1.25f, 41, 31, -8.0f)) return 4;
    if (!hole(1, 2, 3, 2.5, 17, 31)) return 5;
    int (*volatile p)(float, int, ...) = reg_float;
    if (!p(3.5f, 17, -8.0f)) return 6;
    return 0;
}
