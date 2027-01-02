/* Integer helpers an ARMv6-M program calls, checked against the host. */
#ifdef __arm__
extern volatile int g_baremetal_semihosting;
int zeroc_rt_write(int, const void *, unsigned long long);
#define write zeroc_rt_write
#else
#include <unistd.h>
#endif
typedef unsigned long long u64;
static u64 seed = 0x9e3779b97f4a7c15ull;
static volatile unsigned long long hv = 1469598103934665603ull;
static u64 next(void) {
    seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
    return seed;
}
static void mix(u64 v) { hv = (hv ^ v) * 1099511628211ull; }
static u64 pick(int i) {
    static const u64 edge[] = {0, 1, 2, 3, 0x7fffffffull, 0x80000000ull, 0xffffffffull,
        0x100000000ull, 0x7fffffffffffffffull, 0x8000000000000000ull, ~0ull, ~1ull, 10};
    u64 r = next();
    if (i % 3 == 0) return edge[r % 13];
    return r >> (next() & 63);
}
int main(void) {
#ifdef __arm__
    g_baremetal_semihosting = 1; /* print and exit through the emulator */
#endif
    for (int i = 0; i < 400; i++) {
        u64 a = pick(i), b = pick(i + 1);
        unsigned ua = (unsigned)a, ub = (unsigned)b;
        int sa = (int)ua, sb = (int)ub, s = (int)(next() % 64);
        long long la = (long long)a, lb = (long long)b;
        if (ub) { mix(ua / ub); mix(ua % ub); }
        if (sb && !(sb == -1 && ua == 0x80000000u)) { mix((unsigned)(sa / sb)); mix((unsigned)(sa % sb)); }
        if (b) { mix(a / b); mix(a % b); }
        if (b && !(lb == -1 && a == 0x8000000000000000ull)) { mix((u64)(la / lb)); mix((u64)(la % lb)); }
        mix(a * b);
        mix(a << s); mix(a >> s); mix((u64)(la >> s));
    }
    char out[17];
    u64 h = hv;
    for (int i = 0; i < 16; i++) out[i] = "0123456789abcdef"[(h >> (60 - 4 * i)) & 15];
    out[16] = '\n';
    write(1, out, 17);
    return 42;
}
