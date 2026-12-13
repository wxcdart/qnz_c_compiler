/* Sprint 531: array-member family. A typedef'd array used as a struct
 * member was stamped TYPE_STRUCT, so brace init treated it as one
 * scalar leaf ({{3,4},6} read 3 0 4); `typedef long double` was never
 * registered as long double at all (sizeof 8); __float128 array-member
 * elements lost their flavor flag (stride-8 reads, double-encoded
 * globals); a 2-D long-double array member's local initializer stored
 * through the integer path (all zeros); an array of function pointers
 * as a member lost the element's func-ptr type. Self-checking. */
#include <stdio.h>
#include <string.h>

typedef int I2[2];
typedef I2 I2b;
typedef double D2[2];
typedef long double LD2[2];
typedef long double LDT;
typedef double long DL;
struct Pt { int v; int w; };
typedef struct Pt Pt2[2];
struct BoolArr { _Bool a[2]; int x; };
typedef __float128 Q2[2];

struct TDI { I2 a; int x; };
struct TDC { I2b a; int x; };
struct TDD { D2 a; int x; };
struct TDA { LD2 a; int x; };
struct TDQ { Q2 a; int x; };
struct TDT { I2 a, b; int x; };
struct TDV { const I2 a; int x; };
union UDI { I2 a; long l; };
struct F128 { __float128 a[2]; int x; };
struct TwoD { long double a[2][2]; int x; };
struct TwoQ { __float128 a[2][2]; int x; };
struct H { int (*fp[2])(void); int x; };
struct P { int *a[2][3]; int x; };

static int one(void) { return 1; }
static int two(void) { return 2; }

static struct TDI g_tdi = {{3, 4}, 6};
static struct F128 g_f128 = {{3.5Q, 4.5Q}, 5};
static struct TwoD g_twod = {{{1.5L, 2.5L}, {3.5L, 4.5L}}, 8};
static struct H g_h = {{one, two}, 9};

static int fails;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main(void) {
    CHECK(sizeof(LDT) == 16);
    CHECK(sizeof(LD2) == 32);
    CHECK(sizeof(struct TDA) == 48);
    CHECK(sizeof(struct TDI) == 12);

    struct TDI i = {{3, 4}, 6};
    CHECK(i.a[0] == 3 && i.a[1] == 4 && i.x == 6);
    CHECK(g_tdi.a[0] == 3 && g_tdi.a[1] == 4 && g_tdi.x == 6);
    struct TDC c = {{3, 4}, 6};
    CHECK(c.a[0] == 3 && c.a[1] == 4 && c.x == 6);
    struct TDD d = {{1.25, 2.25}, 6};
    CHECK(d.a[0] == 1.25 && d.a[1] == 2.25 && d.x == 6);
    struct TDA t = {{1.25L, 2.25L}, 6};
    CHECK(t.a[0] == 1.25L && t.a[1] == 2.25L && t.x == 6);
    struct TDA t2;
    t2.a[0] = 5.5L; t2.a[1] = 6.5L; t2.x = 3;
    CHECK(t2.a[0] == 5.5L && t2.a[1] == 6.5L && t2.x == 3);
    struct TDQ q = {{3.5Q, 4.5Q}, 5};
    CHECK((double)q.a[0] == 3.5 && (double)q.a[1] == 4.5 && q.x == 5);
    struct TDT tt = {{1, 2}, {3, 4}, 5};
    CHECK(tt.a[0] == 1 && tt.a[1] == 2 && tt.b[0] == 3 && tt.b[1] == 4 && tt.x == 5);
    struct TDV v = {{3, 4}, 6};
    CHECK(v.a[0] == 3 && v.a[1] == 4 && v.x == 6);
    union UDI u = {{11, 22}};
    CHECK(u.a[0] == 11 && u.a[1] == 22);

    struct F128 f = {{3.5Q, 4.5Q}, 5};
    CHECK((double)f.a[0] == 3.5 && (double)f.a[1] == 4.5 && f.x == 5);
    CHECK((double)g_f128.a[0] == 3.5 && (double)g_f128.a[1] == 4.5 && g_f128.x == 5);
    /* Raw representation: element stride is 16, not 8. */
    CHECK((char *)&f.a[1] - (char *)&f.a[0] == 16);
    __float128 ref[2] = {3.5Q, 4.5Q};
    CHECK(memcmp(f.a, ref, sizeof ref) == 0);
    CHECK(memcmp(g_f128.a, ref, sizeof ref) == 0);
    struct F128 f2;
    f2.a[0] = 3.5Q; f2.a[1] = 4.5Q; f2.x = 5;
    CHECK(memcmp(f2.a, ref, sizeof ref) == 0 && f2.x == 5);

    struct TwoD w = {{{1.5L, 2.5L}, {3.5L, 4.5L}}, 8};
    CHECK(w.a[0][0] == 1.5L && w.a[0][1] == 2.5L &&
          w.a[1][0] == 3.5L && w.a[1][1] == 4.5L && w.x == 8);
    CHECK(g_twod.a[0][0] == 1.5L && g_twod.a[1][1] == 4.5L && g_twod.x == 8);
    struct TwoQ wq = {{{1.5Q, 2.5Q}, {3.5Q, 4.5Q}}, 8};
    CHECK((double)wq.a[0][0] == 1.5 && (double)wq.a[0][1] == 2.5 &&
          (double)wq.a[1][0] == 3.5 && (double)wq.a[1][1] == 4.5 && wq.x == 8);

    struct H h = {{one, two}, 9};
    CHECK(h.fp[0]() == 1 && h.fp[1]() == 2 && h.x == 9);
    CHECK(g_h.fp[0]() == 1 && g_h.fp[1]() == 2 && g_h.x == 9);
    int va = 5, vb = 6;
    struct P p = {{{&va, &vb, &va}, {&vb, &va, &vb}}, 9};
    CHECK(*p.a[0][1] == 6 && *p.a[1][0] == 6 && p.x == 9);

    CHECK(sizeof(DL) == 16);
    Pt2 pt = {{1, 2}, {3, 4}};
    CHECK(pt[0].v == 1 && pt[0].w == 2 && pt[1].v == 3 && pt[1].w == 4);
    CHECK(sizeof pt == 16);
    struct BoolArr ba = {{0.5, 0.0}, 7};
    CHECK(ba.a[0] == 1 && ba.a[1] == 0 && ba.x == 7);
    _Bool barr[2] = {2, 256};
    CHECK(barr[0] == 1 && barr[1] == 1);

    if (!fails) printf("PASS\n");
    return fails ? 1 : 0;
}
