/* Regression: loop_idiom (-O2) must not turn a loop that computes its stored
 * value into memcpy. The body loads c[i] but then reuses the same temp for an
 * unrelated result (and reads d[i >> 3] through a pointer dereference), so the
 * stored value is not the loaded one. */
#include <stdio.h>
int main(void) {
    unsigned char c[64], r[64];
    unsigned long long d[8];
    for (int i = 0; i < 64; i++) c[i] = (unsigned char)(i * 13 + 7);
    for (int i = 0; i < 8; i++) d[i] = 0x0123456789abcdefULL * (unsigned)(i + 3);
    for (int i = 0; i < 64; i++) {
        unsigned n = c[i] & 63;
        unsigned long long v = d[i >> 3];
        r[i] = (unsigned char)((v >> n) | (v << ((64 - n) & 63)));
    }
    unsigned h = 0;
    for (int i = 0; i < 64; i++) h = h * 31 + r[i];
    printf("%u\n", h);
    return h == 1361201510u ? 0 : 1;
}
