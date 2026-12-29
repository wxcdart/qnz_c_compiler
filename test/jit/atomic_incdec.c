/* Sprint 1396: ++/-- on every kind of _Atomic lvalue is one atomic RMW, and
 * a fetch-add or exchange leaves its source value intact. */
#include <stdio.h>
#include <pthread.h>

#define N 100000
static int fail;
#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)

_Atomic int gi, gd, gq, ar[2];
_Atomic unsigned short gs;
_Atomic long gl;
struct { _Atomic int m; _Atomic unsigned char c; } st;
unsigned u;

static void *work(void *p) {
    _Atomic int *q = &gq;
    (void)p;
    for (int i = 0; i < N; i++) {
        gi++; --gd; (*q)++; ++ar[1]; gs++; gl++; st.m++; st.c++;
        __atomic_fetch_add(&u, 1u, 5);
    }
    return 0;
}

int main(void) {
    pthread_t a, b, c;
    pthread_create(&a, 0, work, 0);
    pthread_create(&b, 0, work, 0);
    pthread_create(&c, 0, work, 0);
    pthread_join(a, 0); pthread_join(b, 0); pthread_join(c, 0);
    CHECK(gi == 3 * N && gd == -3 * N && gq == 3 * N && ar[1] == 3 * N && ar[0] == 0);
    CHECK(gs == (unsigned short)(3 * N) && gl == 3 * N && st.m == 3 * N);
    CHECK(st.c == (unsigned char)(3 * N) && u == 3 * N);

    static _Atomic signed char sc = 127;
    static _Atomic _Bool flag;
    int arr[3] = { 1, 2, 3 };
    int *_Atomic ptr = arr;
    _Atomic int local = 5;
    CHECK(local++ == 5 && ++local == 7 && local-- == 7 && --local == 5);
    CHECK(sc++ == 127 && sc == -128 && --sc == 127);
    CHECK(flag++ == 0 && flag == 1 && ++flag == 1);
    CHECK(ptr++ == arr && *ptr == 2 && ++ptr == arr + 2 && ptr-- == arr + 2);
    unsigned v = 7, sum = 0, x = 0;
    for (int i = 0; i < 4; i++) sum += __atomic_fetch_add(&x, v, 5);
    CHECK(sum == 42 && x == 28 && v == 7);
    CHECK(__atomic_exchange_n(&x, v, 5) == 28 && x == 7 && v == 7);
    if (!fail)
        puts("ok");
    return fail;
}
