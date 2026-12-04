/* decimal_literal.h — decimal floating literal text -> IEEE 754 BID
 * pattern for _Decimal32/64/128, computed at scan time (the token's
 * source pointer is not stable across tokenization, same constraint
 * as quad_literal.h).
 *
 * The conversion is exact decimal work: the literal's digit string is
 * the coefficient as written (cohort preserved), rounded once to the
 * width's p digits (round-half-even on the dropped decimal digits),
 * then range-adjusted: exponents above the width's max coefficient
 * exponent pad the coefficient with zeros (or overflow to Inf), and
 * exponents below etiny drop digits with rounding.
 */
#ifndef ZERO_CC_PARSER_DECIMAL_LITERAL_H
#define ZERO_CC_PARSER_DECIMAL_LITERAL_H

#include <stdint.h>
#include <string.h>

typedef struct {
    int p;        /* 7 / 16 / 34 */
    int bias;     /* 101 / 398 / 6176 */
    int emaxc;    /* max coefficient exponent: 90 / 369 / 6111 */
    int etiny;    /* min coefficient exponent: -101 / -398 / -6176 */
} ZcBidFmt;

static inline ZcBidFmt zc_bid_fmt(int width) {
    ZcBidFmt f;
    if (width == 32) { f.p = 7; f.bias = 101; f.emaxc = 90; f.etiny = -101; }
    else if (width == 64) { f.p = 16; f.bias = 398; f.emaxc = 369; f.etiny = -398; }
    else { f.p = 34; f.bias = 6176; f.emaxc = 6111; f.etiny = -6176; }
    return f;
}

/* Encode a canonical (coef < 10^p, etiny <= exp <= emaxc) value. */
static inline void zc_bid_encode(int width, int sign, unsigned __int128 coef,
                                 int exp, uint64_t *out_lo, uint64_t *out_hi) {
    ZcBidFmt f = zc_bid_fmt(width);
    uint64_t e = (uint64_t)(exp + f.bias);
    *out_lo = 0;
    *out_hi = 0;
    if (width == 32) {
        uint32_t s = (uint32_t)sign << 31;
        uint32_t b;
        if (coef < (unsigned __int128)(1u << 23))
            b = s | ((uint32_t)e << 23) | (uint32_t)coef;
        else
            b = s | 0x60000000u | ((uint32_t)e << 21) |
                (uint32_t)(coef - (unsigned __int128)(1u << 23));
        *out_lo = b;
    } else if (width == 64) {
        uint64_t s = (uint64_t)sign << 63;
        if (coef < ((unsigned __int128)1 << 53))
            *out_lo = s | (e << 53) | (uint64_t)coef;
        else
            *out_lo = s | 0x6000000000000000ULL | (e << 51) |
                      (uint64_t)(coef - ((unsigned __int128)1 << 53));
    } else {
        uint64_t s = (uint64_t)sign << 63;
        if (coef < (((unsigned __int128)1) << 113)) {
            *out_hi = s | (e << 49) | (uint64_t)(coef >> 64);
            *out_lo = (uint64_t)coef;
        } else {
            unsigned __int128 cont = coef - (((unsigned __int128)1) << 113);
            *out_hi = s | 0x6000000000000000ULL | (e << 47) | (uint64_t)(cont >> 64);
            *out_lo = (uint64_t)cont;
        }
    }
}

static inline void zc_bid_inf(int width, int sign, uint64_t *out_lo, uint64_t *out_hi) {
    *out_lo = 0;
    *out_hi = 0;
    if (width == 32) *out_lo = ((uint64_t)(uint32_t)sign << 31) | 0x78000000u;
    else if (width == 64) *out_lo = ((uint64_t)sign << 63) | 0x7800000000000000ULL;
    else *out_hi = ((uint64_t)sign << 63) | 0x7800000000000000ULL;
}

/* Convert literal text (no suffix, no sign) to a BID pattern.
 * width is 32, 64 or 128. */
static inline void zc_bid_from_literal(const char *text, size_t len, int width,
                                       uint64_t *out_lo, uint64_t *out_hi) {
    ZcBidFmt f = zc_bid_fmt(width);
    /* Collect up to 40 significant digits (p max 34 + rounding slack);
     * digits beyond that fold into a sticky flag and the exponent. */
    char dig[40];
    int nd = 0, sticky = 0;
    long exp10 = 0;
    long frac = 0;
    int seen_digit = 0, seen_point = 0;
    size_t i = 0;
    for (; i < len; i++) {
        char ch = text[i];
        if (ch == '\'') continue;
        if (ch == '.') { seen_point = 1; continue; }
        if (ch == 'e' || ch == 'E') { i++; break; }
        if (ch >= '0' && ch <= '9') {
            seen_digit = 1;
            if (seen_point) frac++;
            if (ch == '0' && nd == 0) {
                /* leading zero: contributes only through frac/exp */
                if (seen_point) { /* counted in frac above */ }
                continue;
            }
            if (nd < 40) dig[nd++] = ch;
            else { if (ch != '0') sticky = 1; exp10++; }
            continue;
        }
        break;
    }
    /* Exponent part. */
    long eval = 0;
    int esign = 1;
    if (i < len && (text[i - 1] == 'e' || text[i - 1] == 'E')) {
        if (i < len && (text[i] == '+' || text[i] == '-')) {
            if (text[i] == '-') esign = -1;
            i++;
        }
        for (; i < len; i++) {
            if (text[i] >= '0' && text[i] <= '9') {
                eval = eval * 10 + (text[i] - '0');
                if (eval > 100000) eval = 100000;
            }
        }
    }
    exp10 += esign * eval - frac;
    *out_lo = 0;
    *out_hi = 0;
    if (!seen_digit || nd == 0) {
        /* Zero: cohort exponent is the written scale, clamped. */
        long e = exp10;
        if (e < f.etiny) e = f.etiny;
        if (e > f.emaxc) e = f.emaxc;
        zc_bid_encode(width, 0, 0, (int)e, out_lo, out_hi);
        return;
    }
    long exp = exp10 + (0); /* coefficient exponent for dig[0..nd) */
    /* dig holds the coefficient digits; the trailing digits beyond
     * the kept 40 already bumped exp10 per extra digit above. But the
     * exponent of the digit string as collected: value = D * 10^exp
     * where D is the integer of dig[]. Account: digits skipped as
     * leading zeros after the point reduced the value via frac
     * (already in exp10); digits beyond 40 added +1 each (above). */
    exp = exp10;
    /* Round to p digits. */
    if (nd > f.p) {
        int drop = nd - f.p;
        int top = dig[f.p] - '0';
        int rest = sticky;
        for (int k = f.p + 1; k < nd; k++) if (dig[k] != '0') rest = 1;
        nd = f.p;
        exp += drop;
        int odd = (dig[nd - 1] - '0') & 1;
        if (top > 5 || (top == 5 && (rest || odd))) {
            int k = nd - 1;
            while (k >= 0 && dig[k] == '9') { dig[k] = '0'; k--; }
            if (k < 0) { dig[0] = '1'; exp += 1; }
            else dig[k] += 1;
        }
    }
    /* Range: pad toward emaxc, drop toward etiny. */
    if (exp > f.emaxc) {
        long pad = exp - f.emaxc;
        if (nd + pad > f.p) { zc_bid_inf(width, 0, out_lo, out_hi); return; }
        for (long k = 0; k < pad; k++) dig[nd++] = '0';
        exp = f.emaxc;
    } else if (exp < f.etiny) {
        long drop = f.etiny - exp;
        if (drop > nd) {
            zc_bid_encode(width, 0, 0, f.etiny, out_lo, out_hi);
            return;
        }
        /* Drop `drop` digits with rounding (drop == nd keeps 0 digits
         * unless rounding resurrects a 1). */
        int keep = (int)(nd - drop);
        int top = keep >= 0 ? (dig[keep] - '0') : 0;
        int rest = 0;
        for (int k = keep + 1; k < nd; k++) if (dig[k] != '0') rest = 1;
        if (keep == 0) {
            if (top > 5 || (top == 5 && rest)) {
                zc_bid_encode(width, 0, 1, f.etiny, out_lo, out_hi);
                return;
            }
            zc_bid_encode(width, 0, 0, f.etiny, out_lo, out_hi);
            return;
        }
        int odd = (dig[keep - 1] - '0') & 1;
        nd = keep;
        exp = f.etiny;
        if (top > 5 || (top == 5 && (rest || odd))) {
            int k = nd - 1;
            while (k >= 0 && dig[k] == '9') { dig[k] = '0'; k--; }
            if (k < 0) {
                /* Rounded up out of the subnormal range: 10^(p-1)... no:
                 * coefficient became 10^keep, renormalize to a 1 at
                 * exp+1 — still <= emaxc here since exp == etiny. */
                dig[0] = '1';
                nd = 1;
                exp = f.etiny + keep;
            } else dig[k] += 1;
        }
    }
    unsigned __int128 coef = 0;
    for (int k = 0; k < nd; k++) coef = coef * 10 + (unsigned)(dig[k] - '0');
    zc_bid_encode(width, 0, coef, (int)exp, out_lo, out_hi);
}

#endif /* ZERO_CC_PARSER_DECIMAL_LITERAL_H */
