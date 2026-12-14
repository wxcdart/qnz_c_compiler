/* Sprint 539: atomic compound assignment is a hardware RMW.
 * Pre-539 only a local _Atomic ident with +=/-= used a fetch-op; global,
 * member, deref, *=, &=, float and friends were plain load/compute/store
 * and lost updates under contention (8 threads x 200k global += landed
 * near 0.89M of 1.6M). The contention counts below are exact only if
 * every compound op is atomic; the value shapes pin single-thread
 * semantics across widths, signs, float/double, pointer scaling and
 * narrow types. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>

static _Atomic long long counter = 0;
static _Atomic double dsum = 0.0;
struct Holder { _Atomic int x; _Atomic unsigned char b; };
static struct Holder holder = {0, 0};

static void *add_work(void *arg) {
    (void)arg;
    for (int i = 0; i < 200000; i++) counter += 1;
    return 0;
}
static void *mul_work(void *arg) {
    (void)arg;
    for (int i = 0; i < 50000; i++) {
        holder.x += 1;
        holder.b |= 1;
        dsum += 0.5;
    }
    return 0;
}

int main(void) {
    int ok = 1;

    /* Value shapes (gcc-oracle semantics). */
    _Atomic int a = 10; a *= 3; a |= 8; a <<= 1;      /* 60 */
    _Atomic int b = 100; b /= 7; b %= 5;              /* 4 */
    _Atomic unsigned u = 0xF0u; u &= 0x3Cu; u ^= 0xFFu; /* 0xCF */
    _Atomic short sh = 30000; sh += 10000;            /* wraps to -25536 */
    _Atomic unsigned char uc = 200; uc += 100;        /* 44 */
    _Atomic _Bool bl = 0; bl |= 1; bl &= 1;           /* 1 */
    _Atomic float f = 1.5f; f *= 4.0f; f -= 1.0f;    /* 5 */
    _Atomic double d = 2.5; d /= 0.5; d += 1;         /* 6 */
    int arr[8] = {0};
    _Atomic int *pp = (_Atomic int *)arr;
    pp += 3;                                          /* pointer scale */
    _Atomic int *pq = pp; *pq += 41; *pq *= 2;        /* arr[3] = 82 */
    /* Float atomic builtins bitcast through the integer ops
     * (pre-539 they exchanged integer-register garbage). musl's
     * <stdatomic.h> generic selection rejects _Atomic double, so
     * the host-compiled make-test binary skips these shapes; the
     * zerocc sweep (test-opt) and glibc gcc exercise them. */
#if defined(__zerocc__) || defined(__GLIBC__)
    _Atomic double bd = 1.5;
    double bold = atomic_exchange((double *)&bd, 2.5);
    atomic_store((double *)&bd, 3.5);
    double bexp = 3.5;
    int bok = atomic_compare_exchange_strong((double *)&bd, &bexp, 4.5);
    ok &= bold == 1.5 && bok == 1 && bexp == 3.5 &&
          atomic_load((double *)&bd) == 4.5;
#endif
    long long expr = (counter += 5);                  /* result value */
    ok &= (int)a == 60 && (int)b == 4 && (unsigned)u == 0xCFu &&
          (short)sh == -25536 && (unsigned char)uc == 44 && (int)bl == 1 &&
          (float)f == 5.0f && (double)d == 6.0 && arr[3] == 82 &&
          pp == (_Atomic int *)&arr[3] && expr == 5;
    counter = 0;

    /* Contention: exact totals only with real RMW. */
    pthread_t t[8];
    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, add_work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    ok &= counter == 1600000;

    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, mul_work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    ok &= holder.x == 400000 && holder.b == 1 && (double)dsum == 200000.0;

    printf("a=%d b=%d u=%x sh=%d uc=%d f=%.1f d=%.1f counter=%lld "
           "hx=%d dsum=%.1f ok=%d\n",
           (int)a, (int)b, (unsigned)u, (short)sh, (unsigned char)uc,
           (float)f, (double)d, (long long)counter, (int)holder.x,
           (double)dsum, ok);
    return ok ? 0 : 1;
}
