/* Sprint 549: guarded arithmetic with an unused result must not false-trap. */
__attribute__((noinline)) static void discard(long x, long y) {
    x += y;
    x *= y;
    x++;
    (void)x;
}

int main(void) {
    volatile long x = 6, y = 7;
    discard(x, y);
    return 0;
}
