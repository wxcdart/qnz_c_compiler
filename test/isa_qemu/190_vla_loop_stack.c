/* A VLA declared in a loop, or re-entered by a backward goto, must not grow
 * the stack each time (C99 6.2.4p7).  Sprint 1349: aarch64, riscv and aarch32
 * ignored the saved stack pointer that x86-64 restores, and overflowed.
 * Values are printed as unsigned int so 32- and 64-bit targets agree. */
int printf(const char *, ...);

__attribute__((noinline)) static unsigned nested(int n) {
    unsigned s = 0;
    for (int i = 0; i < 20000; i++) {
        int a[n];
        a[0] = i;
        {
            char b[n * 3];
            b[0] = 1;
            b[n * 3 - 1] = 2;
            s += (unsigned)(b[0] + b[n * 3 - 1]);
        }
        int c[n + 1];
        c[n] = i;
        s += (unsigned)(a[0] + c[n]);
    }
    return s;
}

__attribute__((noinline)) static unsigned backward_goto(int n) {
    int i = 0;
    unsigned s = 0;
again:;
    {
        int a[n];
        a[n - 1] = i;
        s += (unsigned)a[n - 1];
    }
    if (++i < 100000) goto again;
    return s;
}

/* A frame large enough that the saved-SP slot needs a long offset. */
__attribute__((noinline)) static unsigned far_slot(int n) {
    volatile char pad[5000];
    unsigned s = 0;
    pad[0] = 1;
    pad[4999] = 2;
    for (int i = 0; i < 20000; i++) {
        long long a[n];
        a[n - 1] = i;
        s += (unsigned)a[n - 1];
    }
    return s + (unsigned)(pad[0] + pad[4999]);
}

int main(void) {
    printf("%u %u %u\n", nested(100), backward_goto(64), far_slot(128));
    return 0;
}
