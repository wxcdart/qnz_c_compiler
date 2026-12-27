/* Sprint 1322: inside an ms_abi function a call to a System V function uses the
 * System V registers, and no live value sits in rsi or rdi across it. */
#define MS __attribute__((ms_abi, noinline))

__attribute__((noinline)) static long seven(long a, long b, long c, long d,
                                            long e, long f, long g) {
    return a * 1000000 + b * 100000 + c * 10000 + d * 1000 + e * 100 + f * 10 + g;
}

__attribute__((noinline)) static int same(int x) {
    __asm__ volatile("" ::: "rsi", "rdi");
    return x;
}

MS static long call_seven(long x) { return seven(1, 2, 3, 4, 5, 6, x); }

MS static long live_across(int a, int b, int c, int d) {
    long s = 0;
    int v[10];
    for (int i = 0; i < 10; i++) v[i] = same(a + i) * same(b + i) + c + d;
    for (int i = 0; i < 10; i++) s = s * 3 + same(v[i]);
    return s + a + b + c + d;
}

int main(void) {
    long r = 0;
    if (call_seven(7) != 1234567) return 1;
    for (int k = 0; k < 8; k++) r += live_across(k, 2, 3, 4);
    return r == 4191848 ? 0 : 2;
}
