/* Sprint 1000: local _Atomic long long on ILP32 was parsed as 32-bit
 * `long` (specifier sequence after _Atomic unconsumed) and inc/dec
 * used width-8 OP_ATOMIC_XADD with no pair result (rv32 SIGILL). */
#include <stdio.h>
#include <pthread.h>

typedef long long ll;
typedef unsigned long long u64;

static _Atomic ll g;
static _Atomic u64 gu;
static ll raw;
static struct { int pad; _Atomic ll m; _Atomic ll a[2]; } s;
static _Atomic ll counter;

static void show(const char *t, ll v) { printf("%s %llx\n", t, (u64)v); }

static void builtins(void) {
    ll big = 0x100000000LL, exp, des, out;
    show("store", (__atomic_store_n(&raw, big * 3 + 7, 5), raw));
    show("load", __atomic_load_n(&raw, 5));
    show("xchg", __atomic_exchange_n(&raw, 0xffffffffLL, 5));
    show("fadd", __atomic_fetch_add(&raw, 1, 5));
    show("addf", __atomic_add_fetch(&raw, big, 5));
    show("fsub", __atomic_fetch_sub(&raw, 1, 5));
    show("subf", __atomic_sub_fetch(&raw, -1, 5));
    show("for", __atomic_fetch_or(&raw, 0xf0000000fLL, 5));
    show("andf", __atomic_and_fetch(&raw, ~1LL, 5));
    show("xorf", __atomic_xor_fetch(&raw, big * 9, 5));
#if !(defined(__riscv) && __riscv_xlen == 32)
    show("sfa", __sync_fetch_and_add(&raw, -5));
    show("val", __sync_val_compare_and_swap(&raw, raw, big + 1));
    show("val2", __sync_val_compare_and_swap(&raw, 5, 6));
    printf("bool %d %d\n", __sync_bool_compare_and_swap(&raw, big + 1, big * 2),
           __sync_bool_compare_and_swap(&raw, 1, 2));
#endif
    exp = big * 2;
    printf("cas %d", __atomic_compare_exchange_n(&raw, &exp, big * 4, 0, 5, 5));
    printf(" %llx %llx\n", (u64)exp, (u64)raw);
    exp = 3;
    printf("cas %d", __atomic_compare_exchange_n(&raw, &exp, 9, 0, 5, 5));
    printf(" %llx %llx\n", (u64)exp, (u64)raw);
    des = -2;
    __atomic_store(&raw, &des, 5);
    __atomic_load(&raw, &out, 5);
    show("gen", out);
    des = big - 1;
    __atomic_exchange(&raw, &des, &out, 5);
    show("genx", out);
    exp = big - 1;
    des = 77;
    printf("gcas %d", __atomic_compare_exchange(&raw, &exp, &des, 0, 5, 5));
    show("", raw);
#if !(defined(__riscv) && __riscv_xlen == 32)
    __sync_lock_release(&raw);
    show("rel", raw);
#endif
}

static void compound(void) {
    int i = 1;
    g = 0xfffffffeLL;
    show("pre", ++g);
    show("post", g++);
    show("now", g);
    show("dec", --g);
    show("pdec", g--);
    g += -3; show("add", g);
    g -= 0x200000000LL; show("sub", g);
    g *= 3; show("mul", g);
    g /= -7; show("div", g);
    g %= 1000003; show("mod", g);
    g <<= 40; show("shl", g);
    g >>= 3; show("sar", g);
    g &= 0xffff0000ffffLL; show("and", g);
    g |= 5u; show("or", g);
    g ^= -1; show("xor", g);
    gu = ~0ULL; gu /= 3u; show("udiv", gu);
    gu %= 0x100000001ULL; show("umod", gu);
    gu = 1ULL << 63; gu >>= 62; show("shr", gu);
    s.m = 0xffffffffLL; s.m++; show("mem", s.m);
    s.a[i++] += 0x123456789LL; show("arr", s.a[1]);
    { _Atomic ll loc = -1; _Atomic ll *p = &loc; (*p)++; ++loc; show("loc", loc); }
}

static void *work(void *p) {
    for (int i = 0; i < 20000; i++) {
        counter++;
        counter += 0x100000000LL;
        __atomic_fetch_add(&raw, 0x100000001LL, 5);
    }
    return p;
}

static int atomic64(void) {
    builtins();
    compound();
    pthread_t a, b, c;
    pthread_create(&a, 0, work, 0);
    pthread_create(&b, 0, work, 0);
    pthread_create(&c, 0, work, 0);
    pthread_join(a, 0); pthread_join(b, 0); pthread_join(c, 0);
    show("counter", counter);
    show("raw", raw);
    return 0;
}

_Atomic long long gall = (1LL<<60)+3;
int main(void){
  _Atomic long long a = (1LL<<60)+3;
  printf("init %lld\n",(long long)a);
  a += 1; printf("pluseq %lld\n",(long long)a);
  a++; printf("inc %lld\n",(long long)a);
  long long old = a++;
  printf("postinc old %lld now %lld\n",old,(long long)a);
  a = 5; printf("assign %lld\n",(long long)a);
  _Atomic unsigned long long u = 0xdeadbeefcafeULL;
  u += 1; printf("ull %llx\n",(unsigned long long)u);
  _Atomic(long long) p = (1LL<<60)+9;
  printf("paren %lld\n",(long long)p);
  gall += 1; printf("global %lld\n",(long long)gall);
  return atomic64();
}
