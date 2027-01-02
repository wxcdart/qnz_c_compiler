#include <pthread.h>
#include <stdint.h>

typedef int (*IntCb)(int);
typedef struct { long a, b; } Pair16;
typedef struct { long a, b, c, d; } Quad32;
typedef Quad32 (*BigCb)(int, int, int, int, int, int, int, double, double);

/* 1. Multi-body owner + repeated address-taking in loop. */
static int multi_body(int x, int depth) {
    int s = x;
    int f1(int k) { s += k; return s; }
    int f2(int k) { s -= k; return s * 2; }
    IntCb p1 = f1;
    for (int i = 0; i < 20; i++) {
        if (f1 != p1) return -1;
    }
    IntCb p2 = 0;
    if (depth & 1) p2 = f2;
    int r = p1(3);
    if (p2) r += p2(1);
    if (depth > 0) r += multi_body(x + 1, depth - 1);
    r += p1(1);
    return r;
}

/* 2. Nested inside nested: outer -> mid -> leaf. */
static int nested_in_nested(int base) {
    int a = base;
    int mid(int m) {
        int b = m + 1;
        int leaf(int z) { return a + b + z; }
        IntCb lp = leaf;
        return lp(10);
    }
    IntCb mp = mid;
    return mp(5);
}

/* 3. Owners returning double / Pair16 / Quad32 (sret) while retiring pool cell. */
static double owner_ret_double(double d) {
    double acc = d;
    int bump(int k) { acc += (double)k; return (int)acc; }
    IntCb p = bump;
    p(3);
    return acc + 0.5;
}

static Pair16 owner_ret_pair16(long x, long y) {
    long a = x, b = y;
    int bump(int k) { a += k; b -= k; return 0; }
    IntCb p = bump;
    p(4);
    Pair16 r = { a, b };
    return r;
}

static Quad32 owner_ret_quad32(long x) {
    long a = x;
    int bump(int k) { a += k; return 0; }
    IntCb p = bump;
    p(7);
    Quad32 r = { a, a + 1, a + 2, a + 3 };
    return r;
}

/* 4. Callback with scalar/double captures + stack args + sret return. */
static Quad32 big_cb_owner(long seed, double dseed) {
    long cap_i = seed;
    double cap_d = dseed;
    Quad32 cb(int a1, int a2, int a3, int a4, int a5, int a6, int a7,
              double f1, double f2) {
        cap_i += a1 + a2 + a3 + a4 + a5 + a6 + a7;
        cap_d += f1 + f2;
        Quad32 q = { cap_i, (long)(cap_d * 10.0), a7, a6 };
        return q;
    }
    BigCb p = cb;
    return p(1, 2, 3, 4, 5, 6, 7, 1.5, 2.5);
}

/* 5. Multi-thread contention: 8 threads competing simultaneously across 50 rounds. */
static pthread_barrier_t b8;

static int mt_owner(int id) {
    int v = id * 100;
    int fn(int k) { v += k; return v; }
    IntCb p = fn;
    pthread_barrier_wait(&b8);
    int r = p(id);
    pthread_barrier_wait(&b8);
    return r;
}

static void *mt_worker(void *arg) {
    int id = (int)(intptr_t)arg;
    for (int round = 0; round < 50; round++) {
        if (mt_owner(id) != id * 101) return (void *)1;
    }
    return (void *)0;
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) return multi_body(10, 8); /* 9 live f1 bindings -> SIGILL */
    for (int i = 0; i < 16; i++) {
        if (multi_body(10, 7) <= 0) return 1;
    }
    if (nested_in_nested(100) != 116) return 2;
    for (int i = 0; i < 16; i++) {
        if (owner_ret_double(2.0) != 5.5) return 3;
        Pair16 p = owner_ret_pair16(10, 20);
        if (p.a != 14 || p.b != 16) return 4;
        Quad32 q = owner_ret_quad32(100);
        if (q.a != 107 || q.b != 108 || q.c != 109 || q.d != 110) return 5;
        Quad32 bq = big_cb_owner(10, 0.5);
        if (bq.a != 38 || bq.b != 45 || bq.c != 7 || bq.d != 6) return 6;
    }
    pthread_barrier_init(&b8, 0, 8);
    pthread_t th[8];
    for (int i = 0; i < 8; i++)
        pthread_create(&th[i], 0, mt_worker, (void *)(intptr_t)(i + 1));
    for (int i = 0; i < 8; i++) {
        void *res = 0;
        pthread_join(th[i], &res);
        if (res != 0) return 7;
    }
    pthread_barrier_destroy(&b8);
    return 0;
}
