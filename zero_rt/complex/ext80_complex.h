#ifndef ZERO_RT_EXT80_COMPLEX_H
#define ZERO_RT_EXT80_COMPLEX_H

/* The x86-64 SysV compiler and runtime share the 16-byte ext80 object.
 * Pass object addresses, so only the integer ABI is used for this helper.
 * The host and self-built archive use the same scaled division. */
#if defined(__x86_64__) && __LDBL_MANT_DIG__ == 64

static void zrt_ext80_div(long double a, long double b, long double c, long double d,
                          long double *real_out, long double *imag_out) {
    const long double max_limit = LDBL_MAX * 0.5L;
    const long double min_normal = LDBL_MIN;
    const long double eps = LDBL_EPSILON;
    const long double scale_up = 1.0L / LDBL_EPSILON;
    const long double safe_max = max_limit * eps;

    long double abs_c = __builtin_fabsl(c);
    long double abs_d = __builtin_fabsl(d);
    long double real_part, imag_part;

    if (abs_c < abs_d) {
        if (abs_d >= max_limit) {
            a = a * 0.5L;
            b = b * 0.5L;
            c = c * 0.5L;
            d = d * 0.5L;
        }
        if (abs_d < eps) {
            a = a * scale_up;
            b = b * scale_up;
            c = c * scale_up;
            d = d * scale_up;
        } else {
            long double abs_a = __builtin_fabsl(a);
            long double abs_b = __builtin_fabsl(b);
            if (((abs_a < min_normal) && (abs_b < safe_max) && (abs_d < safe_max)) ||
                ((abs_b < min_normal) && (abs_a < safe_max) && (abs_d < safe_max))) {
                a = a * scale_up;
                b = b * scale_up;
                c = c * scale_up;
                d = d * scale_up;
            }
        }
        long double ratio = c / d;
        long double denom = c * ratio + d;
        if (__builtin_fabsl(ratio) > min_normal) {
            real_part = (a * ratio + b) / denom;
            imag_part = (b * ratio - a) / denom;
        } else {
            real_part = (c * (a / d) + b) / denom;
            imag_part = (c * (b / d) - a) / denom;
        }
    } else {
        if (abs_c >= max_limit) {
            a = a * 0.5L;
            b = b * 0.5L;
            c = c * 0.5L;
            d = d * 0.5L;
        }
        if (abs_c < eps) {
            a = a * scale_up;
            b = b * scale_up;
            c = c * scale_up;
            d = d * scale_up;
        } else {
            long double abs_a = __builtin_fabsl(a);
            long double abs_b = __builtin_fabsl(b);
            if (((abs_a < min_normal) && (abs_b < safe_max) && (abs_c < safe_max)) ||
                ((abs_b < min_normal) && (abs_a < safe_max) && (abs_c < safe_max))) {
                a = a * scale_up;
                b = b * scale_up;
                c = c * scale_up;
                d = d * scale_up;
            }
        }
        long double ratio = d / c;
        long double denom = d * ratio + c;
        if (__builtin_fabsl(ratio) > min_normal) {
            real_part = (b * ratio + a) / denom;
            imag_part = (b - a * ratio) / denom;
        } else {
            real_part = (a + d * (b / c)) / denom;
            imag_part = (b - d * (a / c)) / denom;
        }
    }

    /* ISO C99 Annex G.5.1 NaN / Inf exceptional recovery */
    if (__builtin_isnan(real_part) && __builtin_isnan(imag_part)) {
        if (c == 0.0L && d == 0.0L && (!__builtin_isnan(a) || !__builtin_isnan(b))) {
            real_part = __builtin_copysignl(__builtin_huge_vall(), c) * a;
            imag_part = __builtin_copysignl(__builtin_huge_vall(), c) * b;
        } else if ((__builtin_isinf(a) || __builtin_isinf(b)) &&
                   __builtin_isfinite(c) && __builtin_isfinite(d)) {
            long double inf_a = __builtin_copysignl(__builtin_isinf(a) ? 1.0L : 0.0L, a);
            long double inf_b = __builtin_copysignl(__builtin_isinf(b) ? 1.0L : 0.0L, b);
            real_part = __builtin_huge_vall() * (inf_a * c + inf_b * d);
            imag_part = __builtin_huge_vall() * (inf_b * c - inf_a * d);
        } else if ((__builtin_isinf(c) || __builtin_isinf(d)) &&
                   __builtin_isfinite(a) && __builtin_isfinite(b)) {
            long double inf_c = __builtin_copysignl(__builtin_isinf(c) ? 1.0L : 0.0L, c);
            long double inf_d = __builtin_copysignl(__builtin_isinf(d) ? 1.0L : 0.0L, d);
            real_part = 0.0L * (a * inf_c + b * inf_d);
            imag_part = 0.0L * (b * inf_c - a * inf_d);
        }
    }

    *real_out = real_part;
    *imag_out = imag_part;
}

static long double zrt_ext80_inf_part(long double x) {
    return __builtin_copysignl(__builtin_isinf(x) ? 1.0L : 0.0L, x);
}

static long double zrt_ext80_nan_to_zero(long double x) {
    return __builtin_isnan(x) ? __builtin_copysignl(0.0L, x) : x;
}

static void zrt_ext80_mul(long double a, long double b, long double c, long double d,
                          long double *real_out, long double *imag_out) {
    long double ac = a * c, bd = b * d, ad = a * d, bc = b * c;
    long double real = ac - bd, imag = ad + bc;
    if (__builtin_isnan(real) && __builtin_isnan(imag)) {
        int recover = 0;
        if (__builtin_isinf(a) || __builtin_isinf(b)) {
            a = zrt_ext80_inf_part(a);
            b = zrt_ext80_inf_part(b);
            c = zrt_ext80_nan_to_zero(c);
            d = zrt_ext80_nan_to_zero(d);
            recover = 1;
        }
        if (__builtin_isinf(c) || __builtin_isinf(d)) {
            c = zrt_ext80_inf_part(c);
            d = zrt_ext80_inf_part(d);
            a = zrt_ext80_nan_to_zero(a);
            b = zrt_ext80_nan_to_zero(b);
            recover = 1;
        }
        if (!recover && (__builtin_isinf(ac) || __builtin_isinf(bd) ||
                         __builtin_isinf(ad) || __builtin_isinf(bc))) {
            a = zrt_ext80_nan_to_zero(a);
            b = zrt_ext80_nan_to_zero(b);
            c = zrt_ext80_nan_to_zero(c);
            d = zrt_ext80_nan_to_zero(d);
            recover = 1;
        }
        if (recover) {
            real = __builtin_huge_vall() * (a * c - b * d);
            imag = __builtin_huge_vall() * (a * d + b * c);
        }
    }
    *real_out = real;
    *imag_out = imag;
}

void zc_ext80_complex_product(long double *out, const long double *a,
                              const long double *b, int division) {
    if (division) zrt_ext80_div(a[0], a[1], b[0], b[1], &out[0], &out[1]);
    else zrt_ext80_mul(a[0], a[1], b[0], b[1], &out[0], &out[1]);
}

#endif
#endif
