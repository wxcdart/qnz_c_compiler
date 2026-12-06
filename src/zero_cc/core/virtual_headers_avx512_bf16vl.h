#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_AVX512_BF16VL_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_AVX512_BF16VL_H

/* AVX512-BF16 128/256-bit intrinsics and the 512-bit cvtpbh_ps as portable C,
   plus the scalar _mm_cvtsbh_ss / _mm_cvtness_sbh (Sprint 345). */
#define ZC_AVX512_BF16VL_SRC \
            "typedef short __zc_v8bh __attribute__((__vector_size__(16)));\n" \
            "typedef float __zc_v4sf __attribute__((__vector_size__(16)));\n" \
            "typedef float __zc_v8sf __attribute__((__vector_size__(32)));\n" \
            "typedef float __zc_v16sf2 __attribute__((__vector_size__(64)));\n" \
            "#if !defined(__AVX512BF16__) || defined(__ZEROCC__)\n" \
            "typedef short __m128bh __attribute__((__vector_size__(16)));\n" \
            "#endif\n" \
            "static inline float __zc_vl_b2f(short __h) { union { unsigned int u; float f; } __x; __x.u = ((unsigned int)(unsigned short)__h) << 16; return __x.f; }\n" \
            "static inline short __zc_vl_f2b(float __f) { union { unsigned int u; float f; } __x; __x.f = __f; unsigned int __u = __x.u; if ((__u & 0x7fffffffu) > 0x7f800000u) return (short)((__u >> 16) | 0x40); return (short)((__u + 0x7fffu + ((__u >> 16) & 1)) >> 16); }\n" \
            "static inline float _mm_cvtsbh_ss(__bf16 __a) { unsigned short __b; __builtin_memcpy(&__b, &__a, 2); return __zc_vl_b2f((short)__b); }\n" \
            "static inline __bf16 _mm_cvtness_sbh(float __a) { unsigned short __b = (unsigned short)__zc_vl_f2b(__a); __bf16 __r; __builtin_memcpy(&__r, &__b, 2); return __r; }\n" \
            "static inline __m128bh _mm_cvtneps_pbh(__m128 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 4; i++) __r[i] = __zc_vl_f2b(__a[i]); return __r; }\n" \
            "static inline __m128bh _mm_mask_cvtneps_pbh(__m128bh __s, __mmask8 __k, __m128 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 4; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_f2b(__a[i]) : __s[i]; return __r; }\n" \
            "static inline __m128bh _mm_maskz_cvtneps_pbh(__mmask8 __k, __m128 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 4; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_f2b(__a[i]) : 0; return __r; }\n" \
            "static inline __m128bh _mm256_cvtneps_pbh(__m256 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 8; i++) __r[i] = __zc_vl_f2b(__a[i]); return __r; }\n" \
            "static inline __m128bh _mm256_mask_cvtneps_pbh(__m128bh __s, __mmask8 __k, __m256 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 8; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_f2b(__a[i]) : __s[i]; return __r; }\n" \
            "static inline __m128bh _mm256_maskz_cvtneps_pbh(__mmask8 __k, __m256 __a) { __m128bh __r = (__m128bh){0}; for (int i = 0; i < 8; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_f2b(__a[i]) : 0; return __r; }\n" \
            "static inline __m128bh _mm_cvtne2ps_pbh(__m128 __a, __m128 __b) { __m128bh __r; for (int i = 0; i < 4; i++) { __r[i] = __zc_vl_f2b(__b[i]); __r[4 + i] = __zc_vl_f2b(__a[i]); } return __r; }\n" \
            "static inline __m128bh _mm_mask_cvtne2ps_pbh(__m128bh __s, __mmask8 __k, __m128 __a, __m128 __b) { __m128bh __r = _mm_cvtne2ps_pbh(__a, __b); for (int i = 0; i < 8; i++) if (!((__k >> i) & 1)) __r[i] = __s[i]; return __r; }\n" \
            "static inline __m128bh _mm_maskz_cvtne2ps_pbh(__mmask8 __k, __m128 __a, __m128 __b) { __m128bh __r = _mm_cvtne2ps_pbh(__a, __b); for (int i = 0; i < 8; i++) if (!((__k >> i) & 1)) __r[i] = 0; return __r; }\n" \
            "static inline __m256bh _mm256_cvtne2ps_pbh(__m256 __a, __m256 __b) { __m256bh __r; for (int i = 0; i < 8; i++) { __r[i] = __zc_vl_f2b(__b[i]); __r[8 + i] = __zc_vl_f2b(__a[i]); } return __r; }\n" \
            "static inline __m256bh _mm256_mask_cvtne2ps_pbh(__m256bh __s, __mmask16 __k, __m256 __a, __m256 __b) { __m256bh __r = _mm256_cvtne2ps_pbh(__a, __b); for (int i = 0; i < 16; i++) if (!((__k >> i) & 1)) __r[i] = __s[i]; return __r; }\n" \
            "static inline __m256bh _mm256_maskz_cvtne2ps_pbh(__mmask16 __k, __m256 __a, __m256 __b) { __m256bh __r = _mm256_cvtne2ps_pbh(__a, __b); for (int i = 0; i < 16; i++) if (!((__k >> i) & 1)) __r[i] = 0; return __r; }\n" \
            "static inline __m128 _mm_dpbf16_ps(__m128 __s, __m128bh __a, __m128bh __b) { __m128 __r = __s; for (int i = 0; i < 4; i++) { __r[i] += __zc_vl_b2f(__a[2 * i + 1]) * __zc_vl_b2f(__b[2 * i + 1]); __r[i] += __zc_vl_b2f(__a[2 * i]) * __zc_vl_b2f(__b[2 * i]); } return __r; }\n" \
            "static inline __m128 _mm_mask_dpbf16_ps(__m128 __s, __mmask8 __k, __m128bh __a, __m128bh __b) { __m128 __r = _mm_dpbf16_ps(__s, __a, __b); for (int i = 0; i < 4; i++) if (!((__k >> i) & 1)) __r[i] = __s[i]; return __r; }\n" \
            "static inline __m128 _mm_maskz_dpbf16_ps(__mmask8 __k, __m128 __s, __m128bh __a, __m128bh __b) { __m128 __r = _mm_dpbf16_ps(__s, __a, __b); for (int i = 0; i < 4; i++) if (!((__k >> i) & 1)) __r[i] = 0; return __r; }\n" \
            "static inline __m256 _mm256_dpbf16_ps(__m256 __s, __m256bh __a, __m256bh __b) { __m256 __r = __s; for (int i = 0; i < 8; i++) { __r[i] += __zc_vl_b2f(__a[2 * i + 1]) * __zc_vl_b2f(__b[2 * i + 1]); __r[i] += __zc_vl_b2f(__a[2 * i]) * __zc_vl_b2f(__b[2 * i]); } return __r; }\n" \
            "static inline __m256 _mm256_mask_dpbf16_ps(__m256 __s, __mmask8 __k, __m256bh __a, __m256bh __b) { __m256 __r = _mm256_dpbf16_ps(__s, __a, __b); for (int i = 0; i < 8; i++) if (!((__k >> i) & 1)) __r[i] = __s[i]; return __r; }\n" \
            "static inline __m256 _mm256_maskz_dpbf16_ps(__mmask8 __k, __m256 __s, __m256bh __a, __m256bh __b) { __m256 __r = _mm256_dpbf16_ps(__s, __a, __b); for (int i = 0; i < 8; i++) if (!((__k >> i) & 1)) __r[i] = 0; return __r; }\n" \
            "static inline __m128 _mm_cvtpbh_ps(__m128bh __a) { __m128 __r; for (int i = 0; i < 4; i++) __r[i] = __zc_vl_b2f(__a[i]); return __r; }\n" \
            "static inline __m128 _mm_mask_cvtpbh_ps(__m128 __s, __mmask8 __k, __m128bh __a) { __m128 __r; for (int i = 0; i < 4; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : __s[i]; return __r; }\n" \
            "static inline __m128 _mm_maskz_cvtpbh_ps(__mmask8 __k, __m128bh __a) { __m128 __r; for (int i = 0; i < 4; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : 0.0f; return __r; }\n" \
            "static inline __m256 _mm256_cvtpbh_ps(__m128bh __a) { __m256 __r; for (int i = 0; i < 8; i++) __r[i] = __zc_vl_b2f(__a[i]); return __r; }\n" \
            "static inline __m256 _mm256_mask_cvtpbh_ps(__m256 __s, __mmask8 __k, __m128bh __a) { __m256 __r; for (int i = 0; i < 8; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : __s[i]; return __r; }\n" \
            "static inline __m256 _mm256_maskz_cvtpbh_ps(__mmask8 __k, __m128bh __a) { __m256 __r; for (int i = 0; i < 8; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : 0.0f; return __r; }\n" \
            "static inline __m512 _mm512_cvtpbh_ps(__m256bh __a) { __m512 __r; for (int i = 0; i < 16; i++) __r[i] = __zc_vl_b2f(__a[i]); return __r; }\n" \
            "static inline __m512 _mm512_mask_cvtpbh_ps(__m512 __s, __mmask16 __k, __m256bh __a) { __m512 __r; for (int i = 0; i < 16; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : __s[i]; return __r; }\n" \
            "static inline __m512 _mm512_maskz_cvtpbh_ps(__mmask16 __k, __m256bh __a) { __m512 __r; for (int i = 0; i < 16; i++) __r[i] = ((__k >> i) & 1) ? __zc_vl_b2f(__a[i]) : 0.0f; return __r; }\n"

#endif
