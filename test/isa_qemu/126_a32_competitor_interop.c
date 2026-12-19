/* Sprint 825: AArch32 external-ABI competitor shapes. Nested HFA
 * {F2,F2} and half HFA {_Float16 x4} are VFP objects (one S lane per
 * leaf, packed object bytes on stack overflow); non-HFA composites
 * F5 {float x5} and MixDF {double,float} pass by value in core
 * registers/stack words. zerocc previously used legacy placement /
 * a hidden pointer for these, agreeing with itself while GCC
 * interop failed at the struct argument in both directions. */
#include <stdio.h>

typedef struct { float a, b; } F2;
typedef struct { F2 x, y; } NestedF4;
typedef struct { _Float16 a, b, c, d; } Half4;
typedef struct { float a, b, c, d, e; } F5;
typedef struct { double a; float b; } MixDF;

__attribute__((noinline)) static int nested_small(float p0, NestedF4 p1,
                                                  float p2, double p3,
                                                  float p4, int p5) {
    return !(p0 == 1.25f && p1.x.a == 2.25f && p1.x.b == 3.25f &&
             p1.y.a == 4.25f && p1.y.b == 5.25f && p2 == 6.25f &&
             p3 == 7.25 && p4 == 8.25f && p5 == 1009);
}
__attribute__((noinline)) static int half4_exceed(
    float p0, float p1, float p2, float p3, float p4, float p5, float p6,
    float p7, float p8, float p9, float p10, float p11, float p12,
    Half4 p13, float p14, double p15, int p16) {
    return !(p0 == 1.25f && p12 == 13.25f && (float)p13.a == 14.25f &&
             (float)p13.b == 15.25f && (float)p13.c == 16.25f &&
             (float)p13.d == 17.25f && p14 == 18.25f && p15 == 19.25 &&
             p16 == 1020);
}
__attribute__((noinline)) static int f5_small(float p0, F5 p1, float p2,
                                              double p3, float p4, int p5) {
    return !(p0 == 1.25f && p1.a == 2.25f && p1.b == 3.25f &&
             p1.c == 4.25f && p1.d == 5.25f && p1.e == 6.25f &&
             p2 == 7.25f && p3 == 8.25 && p4 == 9.25f && p5 == 1010);
}
__attribute__((noinline)) static int mixdf_exceed(
    float p0, float p1, float p2, float p3, float p4, float p5, float p6,
    float p7, float p8, float p9, float p10, float p11, float p12,
    MixDF p13, float p14, double p15, int p16) {
    return !(p0 == 1.25f && p12 == 13.25f && p13.a == 14.25 &&
             p13.b == 15.25f && p14 == 16.25f && p15 == 17.25 &&
             p16 == 1018);
}
__attribute__((noinline)) static int odd_mixdf(int a, float x, MixDF v,
                                               float y, int b) {
    return !(a == 7 && x == 0.5f && v.a == 1.25 && v.b == 2.25f &&
             y == 3.5f && b == 9);
}

int main(void) {
    int fails = 0;
    fails += nested_small(1.25f, (NestedF4){{2.25f, 3.25f}, {4.25f, 5.25f}},
                          6.25f, 7.25, 8.25f, 1009);
    int (*volatile fp)(float, NestedF4, float, double, float, int) =
        nested_small;
    fails += fp(1.25f, (NestedF4){{2.25f, 3.25f}, {4.25f, 5.25f}}, 6.25f,
                7.25, 8.25f, 1009);
    fails += half4_exceed(1.25f, 2.25f, 3.25f, 4.25f, 5.25f, 6.25f, 7.25f,
                          8.25f, 9.25f, 10.25f, 11.25f, 12.25f, 13.25f,
                          (Half4){(_Float16)14.25, (_Float16)15.25,
                                  (_Float16)16.25, (_Float16)17.25},
                          18.25f, 19.25, 1020);
    fails += f5_small(1.25f, (F5){2.25f, 3.25f, 4.25f, 5.25f, 6.25f}, 7.25f,
                      8.25, 9.25f, 1010);
    fails += mixdf_exceed(1.25f, 2.25f, 3.25f, 4.25f, 5.25f, 6.25f, 7.25f,
                          8.25f, 9.25f, 10.25f, 11.25f, 12.25f, 13.25f,
                          (MixDF){14.25, 15.25f}, 16.25f, 17.25, 1018);
    fails += odd_mixdf(7, 0.5f, (MixDF){1.25, 2.25f}, 3.5f, 9);
    printf("fails=%d\n", fails);
    return fails;
}
