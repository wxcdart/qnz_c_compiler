/* Half records reach a call as a packed word or an address, and scalar halves
 * past the S registers go on the stack by value (Sprint 1492). */
#include <stdio.h>

typedef struct { _Float16 a; } H1;
typedef struct { _Float16 a, b; } H2;
typedef struct { _Float16 a, b, c, d; } H4;
typedef struct { int tag; H2 h; } Box;

static H2 make(int a, int b) { H2 r = {a, b}; return r; }
static int one(H1 x) { return (int)x.a; }
static int two(H2 x) { return (int)x.a * 10 + (int)x.b; }
static int four(H4 x) {
    return (int)x.a * 1000 + (int)x.b * 100 + (int)x.c * 10 + (int)x.d;
}

static int late(float a, float b, float c, float d, float e, float f, float g,
                float h, float i, float j, float k, float l, float m, float n,
                float o, float p, H2 y, H1 z, _Float16 w) {
    float sum = a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + p;
    return (int)sum * 1000 + two(y) * 10 + one(z) + (int)w * 100000;
}

int main(void) {
    int (*volatile p1)(H1) = one;
    int (*volatile p2)(H2) = two;
    int (*volatile p4)(H4) = four;
    H1 h1 = {7};
    H2 h2 = {1, 2}, arr[2] = {{3, 4}, {5, 6}}, *ptr = &arr[1];
    H4 h4 = {1, 2, 3, 4};
    Box box = {0, {8, 9}};
    printf("%d %d %d\n", p1(h1), p2(h2), p4(h4));
    printf("%d %d %d %d\n", p2(arr[0]), p2(*ptr), p2(box.h), p2(make(2, 3)));
    printf("%d\n", late(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, arr[0], h1, 2));
    printf("%d\n", late(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, make(5, 6), h1, 3));
    return 0;
}
