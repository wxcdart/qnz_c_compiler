/* Sprint 537: GNU vector struct members. A vector member lowered as
 * a scalar load of its first word, so every consumer that expects the
 * address-form vector value (subscript, whole-vector read/assign,
 * compound assign, argument/return) dereferenced lane data and
 * segfaulted; the assignment s.v = ... itself was fine. Brace init
 * also counted a vector member as one scalar leaf ({{1,2,3,4},5}
 * stored lane 0 only and put 2 in the next member), and a whole-vector
 * initializer value (compound literal, local, member, call, binop)
 * stored address bytes. Self-checking; gcc oracle. */
#include <stdio.h>

typedef int v4si __attribute__((vector_size(16)));
typedef double v2df __attribute__((vector_size(16)));
typedef short v4hi __attribute__((vector_size(8)));
typedef int v8si __attribute__((vector_size(32)));
typedef int I2[2];
enum Big : long { BA = 1, BB = 2 };

struct S { v4si v; int x; };
struct Inner { v4si v; };
struct Outer { struct Inner in; int x; };
struct Mix {
    _Atomic int ai; _Decimal64 ad; enum Big eb; v4si v; v2df w;
    _Complex double cd; I2 arr; unsigned bf : 5; int x;
};
struct Small { v4hi h; int x; };
struct Wide { v8si v; int x; };
union U { v4si v; int a[4]; };

static struct S g_s = {(v4si){1, 2, 3, 4}, 5};
static struct S g_brace = {{1, 2, 3, 4}, 5};

static v4si mkvec(void) { return (v4si){1, 2, 3, 4}; }
static struct S mkstruct(int n) {
    struct S s; s.v = (v4si){n, n + 1, n + 2, n + 3}; s.x = n * 10;
    return s;
}
static int sumstruct(struct S s) { return s.v[0] + s.v[3] + s.x; }
static v4si getvec(struct S *p) { return p->v; }

static int fails;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)

int main(void) {
    /* Assignment + subscript read (the original segfault). */
    struct S s; s.v = (v4si){1, 2, 3, 4}; s.x = 5;
    CHECK(s.v[0] == 1 && s.v[3] == 4 && s.x == 5);
    s.v[2] = 9;
    CHECK(s.v[2] == 9);

    /* Whole-vector read, compound assign, struct copy. */
    v4si whole = s.v;
    CHECK(whole[3] == 4);
    s.v += (v4si){100, 0, 0, 0};
    CHECK(s.v[0] == 101);
    struct S copy; copy = s;
    CHECK(copy.v[0] == 101 && copy.v[3] == 4 && copy.x == 5);

    /* Pointer, nested, array-of-struct, union members. */
    struct S *p = &s;
    CHECK(p->v[3] == 4);
    p->v = (v4si){10, 20, 30, 40};
    CHECK(s.v[1] == 20);
    struct Outer o; o.in.v = (v4si){1, 2, 3, 4}; o.x = 5;
    CHECK(o.in.v[3] == 4 && o.x == 5);
    struct S arr[2]; arr[0] = mkstruct(1);
    arr[1].v = (v4si){5, 6, 7, 8}; arr[1].x = 3;
    CHECK(arr[0].v[3] == 4 && arr[1].v[0] == 5);
    union U u; u.v = (v4si){10, 20, 30, 40};
    CHECK(u.a[2] == 30);

    /* Param/return of struct and of the member itself; shuffle. */
    CHECK(sumstruct(arr[0]) == 15);
    CHECK(getvec(&arr[0])[2] == 3);
    v4si sh = __builtin_shuffle(arr[1].v, (v4si){3, 2, 1, 0});
    CHECK(sh[0] == 8 && sh[3] == 5);

    /* Brace init: braced, elided, designated, whole-vector values. */
    struct S b1 = {{1, 2, 3, 4}, 5};
    struct S b2 = {1, 2, 3, 4, 5};
    struct S b3 = {.v = {1, 2, 3, 4}, .x = 5};
    struct S b4 = {(v4si){1, 2, 3, 4}, 5};
    struct S b5 = {.v = (v4si){1, 2, 3, 4}, .x = 5};
    v4si lv = (v4si){1, 2, 3, 4};
    struct S b6 = {lv, 5};
    struct S b7 = {b6.v, 6};
    struct S b8 = {mkvec(), 7};
    struct S b9 = {lv + (v4si){10, 20, 30, 40}, 8};
    CHECK(b1.v[3] == 4 && b1.x == 5);
    CHECK(b2.v[3] == 4 && b2.x == 5);
    CHECK(b3.v[3] == 4 && b3.x == 5);
    CHECK(b4.v[0] == 1 && b4.v[3] == 4 && b4.x == 5);
    CHECK(b5.v[3] == 4 && b5.x == 5);
    CHECK(b6.v[3] == 4 && b6.x == 5);
    CHECK(b7.v[3] == 4 && b7.x == 6);
    CHECK(b8.v[3] == 4 && b8.x == 7);
    CHECK(b9.v[3] == 44 && b9.x == 8);
    CHECK(g_s.v[3] == 4 && g_s.x == 5);
    CHECK(g_brace.v[3] == 4 && g_brace.x == 5);

    /* Combined member kinds + narrower/wider vectors. */
    struct Mix m = {1, 2.5dd, BB, {1, 2, 3, 4}, {1.5, 2.5},
                    3.0 + 4.0i, {7, 8}, 17, 9};
    CHECK(m.ai == 1 && (double)m.ad == 2.5 && m.eb == BB);
    CHECK(m.v[3] == 4 && m.w[1] == 2.5);
    CHECK(__real__ m.cd == 3.0 && __imag__ m.cd == 4.0);
    CHECK(m.arr[1] == 8 && m.bf == 17 && m.x == 9);
    struct Mix m2; m2 = m; m2.v += (v4si){100, 0, 0, 0}; m2.w[1] = 9.5;
    CHECK(m2.v[0] == 101 && m2.w[1] == 9.5);
    struct Small sm; sm.h = (v4hi){1, 2, 3, 4}; sm.x = 5;
    CHECK(sm.h[3] == 4 && sm.x == 5);
    struct Wide wd; wd.v = (v8si){1, 2, 3, 4, 5, 6, 7, 8}; wd.x = 6;
    CHECK(wd.v[7] == 8 && wd.x == 6);

    if (fails == 0) printf("vector_member_test OK\n");
    return fails != 0;
}
