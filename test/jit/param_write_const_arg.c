/* Regression: at -O2 a static function called with a constant argument was
 * specialized with that parameter frozen to the constant, even when the body
 * assigns to the parameter. `while (n > 0) n -= vl;` then never terminated
 * (RVV-style strip-mining loops hit this). Must be swept at -O0..-O3. */
#include <stddef.h>

static int count_down(int n) {
    int s = 0;
    while (n > 0) { s += 1; n -= 1; }
    return s;
}

static size_t take(size_t n) { return n > 4 ? 4 : n; }

static int strip(size_t n) {
    int chunks = 0;
    for (size_t vl; n > 0; n -= vl) { vl = take(n); chunks++; }
    return chunks;
}

static int bump(int x) { x += 100; return x * 2; }

static int addr(int x) { int *p = &x; *p += 3; return x; }

int main(void) {
    if (count_down(10) != 10) return 1;
    if (strip(10) != 3) return 2;
    if (bump(1) != 202) return 3;
    if (addr(4) != 7) return 4;
    return 0;
}
