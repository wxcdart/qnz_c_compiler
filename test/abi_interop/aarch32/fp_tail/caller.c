#include "cases.h"

int main(void) {
    if (!fp_tail_float65(V64, -9.25f, 65)) return 1;
    if (!fp_tail_double72(V64, V8, 72)) return 2;
    if (!fp_tail_float192(V64, V64, V64, 192)) return 3;
    return 0;
}
