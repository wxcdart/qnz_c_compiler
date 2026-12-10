/* Both static-storage paths must write components in their destination
 * representation, without rounding wide integer constants through double. */
#include <stdio.h>

static _Complex signed char gc = 1 - 2i;
static _Complex short gs = {3 + 4i};
static _Complex int gi = 5 - 6i;
static _Complex double gd = 1.25 + 2.5i;
static _Complex float gf = (1e20f + 1e20if) / (1e20f + 1e20if);
static _Complex float gh = (1e20f + 1e20if) * (1e20f - 1e20if);
static const struct { _Complex int a; _Complex int b; } ga = {
    .a = {11 - 12i}, -13 + 9i
};

static _Complex int range[3] = {[1 ... 2] = 15 + 16i};

static void show(void) {
    static _Complex signed char sc = -1 + 2i;
    static _Complex short ss = {-3 - 4i};
    static _Complex int si = 7 + 8i;
    static _Complex double sd = 3.25 - 4.5i;
    static unsigned long long scalar = 0x1122334455667788ULL;
    printf("%d %d %d %d %d %d\n", (int)__real__ gc, (int)__imag__ gc,
           (int)__real__ gs, (int)__imag__ gs, __real__ gi, __imag__ gi);
    printf("%d %d %d %d %d %d\n", (int)__real__ sc, (int)__imag__ sc,
           (int)__real__ ss, (int)__imag__ ss, __real__ si, __imag__ si);
    printf("%g %g %g %g\n", __real__ gd, __imag__ gd, __real__ sd, __imag__ sd);
    printf("%d %d %d\n", __real__ gf == 1.0f, __imag__ gf == 0.0f, __imag__ gh == 0.0f);
    printf("%d %d %d %d\n", __real__ ga.a, __imag__ ga.a, __real__ ga.b, __imag__ ga.b);
    printf("%d %d %d %d\n", __real__ range[1], __imag__ range[1],
           __real__ range[2], __imag__ range[2]);
    printf("%llx\n", scalar);
    scalar += 0x100000000ULL;
    __imag__ si = 99;
    printf("%d\n", __imag__ si);
}

int main(void) {
    show();
    show();
    return 0;
}
