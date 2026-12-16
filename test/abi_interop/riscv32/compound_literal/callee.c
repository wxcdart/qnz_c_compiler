#include "cases.h"
unsigned check_pair(struct pair p) { return p.low == 7 && p.high == 100; }
unsigned check_bytes(struct bytes p) { return p.data[0] == 3 && p.data[4] == 61; }
unsigned check_split(int a, int b, int c, int d, int e, int f, int g,
                     struct pair p) {
    return a + b + c + d + e + f + g == 28 && check_pair(p);
}
unsigned check_stack(int a, int b, int c, int d, int e, int f, int g, int h,
                     struct pair p) {
    return a + b + c + d + e + f + g + h == 36 && check_pair(p);
}
