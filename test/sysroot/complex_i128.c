#include <stdio.h>
#include <complex.h>
int main(void) {
    double complex a = 1.0 + 2.0 * I, b = 3.0 - 1.0 * I;
    double complex c = a * b;
    unsigned __int128 big = ((unsigned __int128)1 << 100) / 12345u;
    printf("%.1f %.1f %llu\n", __real__ c, __imag__ c, (unsigned long long)(big >> 40));
    return 0;
}
