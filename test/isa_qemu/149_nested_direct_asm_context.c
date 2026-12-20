/* Sprint 898: a text trampoline can name its context even though all
 * calls in this translation unit are direct. Cover .data and .bss. */
__attribute__((noinline)) static int small_context(int seed) {
    int captured = seed + 1;
    int nested(int value) { return captured + value; }
    return nested(6) + 2;
}

__attribute__((noinline)) static int large_context(int seed) {
    int a = seed + 1, b = seed + 2, c = seed + 3, d = seed + 4, e = seed + 5;
    int f = seed + 6, g = seed + 7, h = seed + 8, i = seed + 9;
    int nested(int value) { return a + b + c + d + e + f + g + h + i + value; }
    return nested(6) + 2;
}

int main(void) {
    if (small_context(35) != 44) return 1;
    if (large_context(35) != 368) return 2;
    return 0;
}
