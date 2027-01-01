/* Sprint 1591: AES-NI / PCLMULQDQ intrinsics known-answer test.
 * Expected values computed with GCC -maes -mpclmul on the same inputs.
 * Host-gcc builds without -maes skip the body; zerocc x86-64 runs it
 * (the virtual immintrin header declares the forms unconditionally,
 * -maes/-mpclmul gate only the __AES__/__PCLMUL__ macros). */
#include <immintrin.h>
#include <stdint.h>

#if defined(__x86_64__) && (defined(__AES__) || defined(__zerocc__))

static int check(const char *name, __m128i v, uint64_t lo, uint64_t hi) {
    uint64_t x[2];
    (void)name;
    _mm_storeu_si128((__m128i *)x, v);
    return x[0] == lo && x[1] == hi;
}

int main(void) {
    __m128i a = _mm_set_epi64x(0x0f0e0d0c0b0a0908LL, 0x0706050403020100LL);
    __m128i b = _mm_set_epi64x(0x1f1e1d1c1b1a1918LL, 0x1716151413121110LL);
    int fails = 0;
    fails += !check("enc", _mm_aesenc_si128(a, b),
                    0x46257838564e7b7aULL, 0x433f813b7a47c0a8ULL);
    fails += !check("enclast", _mm_aesenclast_si128(a, b),
                    0x6cbd14e665757a73ULL, 0x347161e2de6dce28ULL);
    fails += !check("dec", _mm_aesdec_si128(a, b),
                    0x793f0c3a0f84b203ULL, 0x4e85a0daa9e8560fULL);
    fails += !check("declast", _mm_aesdeclast_si128(a, b),
                    0x89c11c242bb1e242ULL, 0xcabb5d9de0702fa7ULL);
    fails += !check("imc", _mm_aesimc_si128(a),
                    0x090c0b0e0d080f0aULL, 0x0104030605000702ULL);
    fails += !check("keygen01", _mm_aeskeygenassist_si128(a, 0x01),
                    0xf2c56f6ac56f6bf2ULL, 0xfe76abd676abd7feULL);
    fails += !check("keygen80", _mm_aeskeygenassist_si128(a, 0x80),
                    0xf2c56febc56f6bf2ULL, 0xfe76ab5776abd7feULL);
    fails += !check("clmul00", _mm_clmulepi64_si128(a, b, 0x00),
                    0x0075104400311000ULL, 0x0065105400211010ULL);
    fails += !check("clmul11", _mm_clmulepi64_si128(a, b, 0x11),
                    0x00b5108400f110c0ULL, 0x00a5109400e110d0ULL);
    fails += !check("clmul01", _mm_clmulepi64_si128(a, b, 0x01),
                    0x00cd18e400a91880ULL, 0x00dd18f400b91890ULL);
    fails += !check("clmul10", _mm_clmulepi64_si128(a, b, 0x10),
                    0x004d186400291800ULL, 0x005d187400391810ULL);
    /* Chained rounds: destination aliasing both sources. */
    __m128i x = a;
    x = _mm_aesenc_si128(x, b);
    x = _mm_aesenc_si128(b, x);
    fails += !check("chain", x, 0x0f68dabf73d93e7cULL, 0x7c45646d00cc8e27ULL);
    return fails;
}

#else
int main(void) { return 0; }
#endif
