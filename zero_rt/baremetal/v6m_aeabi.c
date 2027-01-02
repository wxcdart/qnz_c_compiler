/* Integer helpers that ARMv6-M code calls: it has no divide instruction and
 * no 64-bit multiply or shift. Everything here works on 32-bit halves, so no
 * routine turns into a call to itself. */

typedef unsigned int u32;
typedef unsigned long long u64;
typedef union { u64 v; struct { u32 lo, hi; } w; } words;

u32 __aeabi_uidiv(u32 n, u32 d) {
    u32 q = 0, r = 0;
    if (d == 0) return 0; /* __aeabi_idiv0 behavior: return zero */
    for (int i = 31; i >= 0; i--) {
        u32 carry = r >> 31;
        r = (r << 1) | ((n >> i) & 1u);
        if (carry || r >= d) { r -= d; q |= 1u << i; }
    }
    return q;
}

int __aeabi_idiv(int n, int d) {
    u32 un = n < 0 ? 0u - (u32)n : (u32)n;
    u32 ud = d < 0 ? 0u - (u32)d : (u32)d;
    u32 q = __aeabi_uidiv(un, ud);
    return (int)((n < 0) != (d < 0) ? 0u - q : q);
}

u64 __aeabi_lmul(u64 a, u64 b) {
    words x, y, r;
    x.v = a;
    y.v = b;
    u32 al = x.w.lo & 0xffffu, ah = x.w.lo >> 16;
    u32 bl = y.w.lo & 0xffffu, bh = y.w.lo >> 16;
    u32 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    u32 mid = (ll >> 16) + (lh & 0xffffu) + (hl & 0xffffu);
    r.w.lo = (mid << 16) | (ll & 0xffffu);
    r.w.hi = hh + (lh >> 16) + (hl >> 16) + (mid >> 16) + x.w.lo * y.w.hi + x.w.hi * y.w.lo;
    return r.v;
}

u64 __ashldi3(u64 a, int s) {
    words x, r;
    x.v = a;
    u32 n = (u32)s & 63u;
    if (n == 0) return a;
    if (n < 32) {
        r.w.lo = x.w.lo << n;
        r.w.hi = (x.w.hi << n) | (x.w.lo >> (32 - n));
    } else {
        r.w.lo = 0;
        r.w.hi = x.w.lo << (n - 32);
    }
    return r.v;
}

u64 __lshrdi3(u64 a, int s) {
    words x, r;
    x.v = a;
    u32 n = (u32)s & 63u;
    if (n == 0) return a;
    if (n < 32) {
        r.w.lo = (x.w.lo >> n) | (x.w.hi << (32 - n));
        r.w.hi = x.w.hi >> n;
    } else {
        r.w.lo = x.w.hi >> (n - 32);
        r.w.hi = 0;
    }
    return r.v;
}

long long __ashrdi3(long long a, int s) {
    words x, r;
    x.v = (u64)a;
    u32 n = (u32)s & 63u;
    u32 sign = 0u - (x.w.hi >> 31);
    if (n == 0) return a;
    if (n < 32) {
        r.w.lo = (x.w.lo >> n) | (x.w.hi << (32 - n));
        r.w.hi = (x.w.hi >> n) | (sign << (32 - n));
    } else {
        r.w.lo = n == 32 ? x.w.hi : (x.w.hi >> (n - 32)) | (sign << (64 - n));
        r.w.hi = sign;
    }
    return (long long)r.v;
}

static void negate(words *x) {
    x->w.lo = 0u - x->w.lo;
    x->w.hi = ~x->w.hi + (x->w.lo == 0);
}

/* Restoring division, one bit at a time. Division by zero returns zero. */
static void udivmod(const words *n, const words *d, words *q, words *r) {
    q->w.lo = q->w.hi = r->w.lo = r->w.hi = 0;
    if (!d->w.lo && !d->w.hi) return;
    for (int i = 63; i >= 0; i--) {
        u32 carry = r->w.hi >> 31;
        u32 bit = ((i >= 32 ? n->w.hi >> (i - 32) : n->w.lo >> i)) & 1u;
        r->w.hi = (r->w.hi << 1) | (r->w.lo >> 31);
        r->w.lo = (r->w.lo << 1) | bit;
        if (carry || r->w.hi > d->w.hi || (r->w.hi == d->w.hi && r->w.lo >= d->w.lo)) {
            u32 borrow = r->w.lo < d->w.lo;
            r->w.lo -= d->w.lo;
            r->w.hi -= d->w.hi + borrow;
            if (i >= 32) q->w.hi |= 1u << (i - 32);
            else q->w.lo |= 1u << i;
        }
    }
}

u64 __udivdi3(u64 a, u64 b) {
    words n, d, q, r;
    n.v = a;
    d.v = b;
    udivmod(&n, &d, &q, &r);
    return q.v;
}

u64 __umoddi3(u64 a, u64 b) {
    words n, d, q, r;
    n.v = a;
    d.v = b;
    udivmod(&n, &d, &q, &r);
    return r.v;
}

long long __divdi3(long long a, long long b) {
    words n, d, q, r;
    n.v = (u64)a;
    d.v = (u64)b;
    u32 ns = n.w.hi >> 31, ds = d.w.hi >> 31;
    if (ns) negate(&n);
    if (ds) negate(&d);
    udivmod(&n, &d, &q, &r);
    if (ns != ds) negate(&q);
    return (long long)q.v;
}

long long __moddi3(long long a, long long b) {
    words n, d, q, r;
    n.v = (u64)a;
    d.v = (u64)b;
    u32 ns = n.w.hi >> 31;
    if (ns) negate(&n);
    if (d.w.hi >> 31) negate(&d);
    udivmod(&n, &d, &q, &r);
    if (ns) negate(&r);
    return (long long)r.v;
}
