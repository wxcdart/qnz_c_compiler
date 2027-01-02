/* Divide, modulo, long multiply and 64-bit shifts go through libgcc. */
static volatile int sv[] = {0, 1, -1, 7, -7, 100000, -100000, 2147483647, -2147483647 - 1, 12345678};
static volatile unsigned long long wv[] = {0, 1, 3, 0xFFFFFFFFull, 0x100000000ull, 0x123456789ABCDEFull, ~0ull};

static unsigned mix(unsigned h, unsigned long long v) {
    return ((h << 7 | h >> 25) ^ (unsigned)v) + (unsigned)(v >> 32);
}

int main(void) {
    unsigned h = 1;
    for (int i = 0; i < 10; i++)
        for (int j = 1; j < 10; j++) {
            int a = sv[i], b = sv[j];
            if (!(b == -1 && a == -2147483647 - 1)) h = mix(h, (unsigned)(a / b) ^ ((unsigned)(a % b) << 3));
            unsigned ua = (unsigned)a, ub = (unsigned)b;
            h = mix(h, ua / ub + ua % ub * 5);
            h = mix(h, (unsigned long long)((long long)a * b));
            h = mix(h, (unsigned long long)ua * ub);
        }
    for (int i = 0; i < 7; i++)
        for (int j = 1; j < 7; j++) {
            unsigned long long a = wv[i], b = wv[j];
            h = mix(h, a * b);
            h = mix(h, a / b);
            h = mix(h, a % b);
            h = mix(h, (unsigned long long)((long long)a / ((long long)b == -1 ? 3 : (long long)b)));
            h = mix(h, (unsigned long long)((long long)a % ((long long)b == -1 ? 3 : (long long)b)));
        }
    for (int i = 1; i < 10; i++) { /* bit builtins */
        unsigned v = (unsigned)sv[i];
        h = mix(h, (unsigned)(__builtin_clz(v) | __builtin_ctz(v) << 8 | __builtin_popcount(v) << 16));
        int product;
        h = mix(h, (unsigned)__builtin_mul_overflow(sv[i], 46341, &product));
    }
    static int flag; /* load and store barriers (DMB) */
    for (int i = 0; i < 7; i++) {
        long long n = (long long)wv[i];
        h = mix(h, (unsigned long long)-n); /* 64-bit negation (RSC) */
        flag = (int)h;
        __sync_synchronize();
        h += (unsigned)__atomic_load_n(&flag, __ATOMIC_ACQUIRE);
    }
    for (int s = 0; s < 64; s++) {
        h = mix(h, wv[5] << s);
        h = mix(h, wv[5] >> s);
        h = mix(h, (unsigned long long)((long long)wv[6] >> s));
    }
    return (int)((h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24)) & 255);
}
