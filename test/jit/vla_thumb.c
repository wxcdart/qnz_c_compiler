/* Variable-length arrays, including reallocation inside a loop. Also run as
 * Thumb GNU text by test/abi_interop/aarch32/thumb_word_cas/run.sh. */
#include <stdio.h>

static int squares(int n) {
    int a[n];
    for (int i = 0; i < n; i++) a[i] = i * i;
    int s = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

static int regrow(void) {
    int total = 0;
    for (int i = 1; i < 200; i++) {
        char b[i * 8];
        b[0] = 1;
        b[i * 8 - 1] = 1;
        total += b[0] + b[i * 8 - 1];
    }
    return total;
}

int main(void) {
    int a = squares(10), b = squares(100), c = regrow();
    printf("%d %d %d\n", a, b, c);
    return a == 285 && b == 328350 && c == 398 ? 0 : 1;
}
