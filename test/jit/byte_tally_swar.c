/* Sprint 1409: SWAR main loop in the closed byte tally.  Covers the
 * chunk/tail boundary, the 127-iteration lane-flush block boundary,
 * unaligned starts, and keys outside [0, 255] (never match). */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((noinline)) int cnt(unsigned char *p, int n, int ch) {
    int c = 0;
    for (int i = 0; i < n; i++) c += (p[i] == ch);
    return c;
}

static int ref_count(const unsigned char *p, int n, int ch) {
    int c = 0;
    for (int i = 0; i < n; i++) c += (p[i] == ch);
    return c;
}

int main(void) {
    static const int ns[] = {0, -1, -100, 1, 2, 7, 8, 15, 16, 17, 31, 32, 33,
                             47, 48, 63, 64, 100, 255, 256, 1000, 2031, 2032,
                             2033, 2047, 2048, 4063, 4064, 4065, 100000};
    static const int chs[] = {0, 1, 'a', 127, 128, 255, 256, 511, -1, -128,
                              INT_MAX, INT_MIN};
    int cap = 100000 + 16;
    unsigned char *buf = malloc((size_t)cap);
    if (!buf) return 2;
    int ok = 1;
    for (int pattern = 0; pattern < 4; pattern++) {
        for (int i = 0; i < cap; i++) {
            if (pattern == 0) buf[i] = 'a';
            else if (pattern == 1) buf[i] = (unsigned char)(i & 1 ? 'a' : 'b');
            else if (pattern == 2) buf[i] = (unsigned char)(i * 37 + (i >> 3));
            else buf[i] = (unsigned char)(i % 251 == 0 ? 0 : 255);
        }
        for (unsigned a = 0; a < sizeof ns / sizeof *ns; a++) {
            for (unsigned b = 0; b < sizeof chs / sizeof *chs; b++) {
                for (int off = 0; off < 8; off++) {
                    int got = cnt(buf + off, ns[a], chs[b]);
                    int want = ref_count(buf + off, ns[a], chs[b]);
                    if (got != want) {
                        printf("mismatch pattern=%d n=%d ch=%d off=%d got=%d want=%d\n",
                               pattern, ns[a], chs[b], off, got, want);
                        ok = 0;
                    }
                }
            }
        }
    }
    /* Null pointer with non-positive n and out-of-range key: no read. */
    if (cnt(NULL, 0, 'a') != 0 || cnt(NULL, -5, 'a') != 0 ||
        cnt(buf, 1000, 256) != 0 || cnt(buf, 1000, -1) != 0) ok = 0;
    free(buf);
    printf("ok=%d\n", ok);
    return !ok;
}
