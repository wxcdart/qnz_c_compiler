/* Union designated-initializer member switch (Sprint 932).
 * C11 6.7.9p19: when an initializer names a different member of a
 * union than the one currently being initialized, the union is
 * reinitialized, so subobjects the new member does not explicitly
 * initialize read as zero rather than keeping the old member's bytes.
 * Both brace-init walkers (AST stamps for locals, buffer writes for
 * file-scope/static) placed every leaf at its offset with no
 * active-member tracking, so {.x=10,.y=20,.arr[0]=99} left arr[1]=20.
 * Same-member redesignation and full overwrite are clean controls. */
#include <stdio.h>
#include <string.h>

typedef struct { union { struct { int x; int y; }; int arr[2]; }; } AnonU;
union Named { struct { int x; int y; } s; int arr[2]; };
struct Outer { union { struct { int x; int y; }; int arr[2]; } u; int z; };
struct NamedOuter { union Named u; int z; };

static AnonU file_u = { .x = 10, .y = 20, .arr[0] = 99 };
static int target = 42;
static union { void *p; int arr[2]; } file_ptr = { .p = &target, .arr[0] = 7 };
static union { char str[8]; long q; } file_str = { .q = -1, .str = "hi" };

static union Named make_switched(void)
{
    return (union Named){ .s.x = 10, .s.y = 20, .arr[0] = 99 };
}

int main(void)
{
    int ok = 1;

    AnonU u = { .x = 10, .y = 20, .arr[0] = 99 };
    ok &= u.arr[0] == 99 && u.arr[1] == 0;
    union Named n = { .s.x = 10, .s.y = 20, .arr[0] = 99 };
    ok &= n.arr[0] == 99 && n.arr[1] == 0;
    AnonU r = { .arr[0] = 10, .arr[1] = 20, .x = 99 };
    ok &= r.x == 99 && r.y == 0;
    ok &= file_u.arr[0] == 99 && file_u.arr[1] == 0;
    ok &= file_ptr.arr[0] == 7 && file_ptr.arr[1] == 0;
    ok &= strcmp(file_str.str, "hi") == 0 && file_str.str[7] == 0;
    struct Outer o = { .u.x = 10, .u.y = 20, .u.arr[0] = 99, .z = 7 };
    ok &= o.u.arr[0] == 99 && o.u.arr[1] == 0 && o.z == 7;
    union { long long q; int arr[2]; } w = { .q = -1, .arr[0] = 99 };
    ok &= w.arr[0] == 99 && w.arr[1] == 0;
    union { int arr[2]; char c[8]; } t = { .arr[0] = -1, .arr[1] = -1, .c[0] = 1 };
    ok &= t.c[0] == 1 && t.c[1] == 0 && t.c[4] == 0 && t.c[7] == 0;
    AnonU same = { .x = 10, .y = 20, .x = 99 };
    ok &= same.x == 99 && same.y == 20;
    AnonU back = { .x = 10, .y = 20, .arr[0] = 99, .x = 5 };
    ok &= back.x == 5 && back.y == 0;
    static AnonU sl = { .x = 10, .y = 20, .arr[0] = 99 };
    ok &= sl.arr[0] == 99 && sl.arr[1] == 0;
    AnonU full = { .x = 10, .y = 20, .arr = { 99, 88 } };
    ok &= full.arr[0] == 99 && full.arr[1] == 88;
    union { struct { int x; int y; int z; }; int arr[3]; } p3 =
        { .x = 1, .y = 2, .z = 3, .arr[2] = 99 };
    ok &= p3.arr[0] == 0 && p3.arr[1] == 0 && p3.arr[2] == 99;

    /* Sub-list forms: the member named by the sub-list, a whole-union
     * sub-list, and an empty sub-list all reinitialize on switch. */
    struct Outer a = { .u = { .x = 10, .y = 20 }, .u.arr[0] = 99, .z = 7 };
    ok &= a.u.arr[0] == 99 && a.u.arr[1] == 0 && a.z == 7;
    struct Outer b = { .u = { .x = 10, .y = 20 }, .u.x = 5 };
    ok &= b.u.x == 5 && b.u.y == 20;
    struct Outer c = { .u.arr = { 1, 2 }, .u.x = 5 };
    ok &= c.u.x == 5 && c.u.y == 0;
    struct Outer g = { .u.x = 10, .u.y = 20, .u = { .arr[0] = 99 } };
    ok &= g.u.arr[0] == 99 && g.u.arr[1] == 0;
    struct NamedOuter e = { .u.s.x = 10, .u.s.y = 20, .u = {} };
    ok &= e.u.s.x == 0 && e.u.s.y == 0;
    union Named sub = { .s = { 10, 20 }, .arr[1] = 99 };
    ok &= sub.arr[0] == 0 && sub.arr[1] == 99;
    union Named sub2 = { .arr = { 1, 2 }, .s = { .y = 3 } };
    ok &= sub2.s.x == 0 && sub2.s.y == 3;

    /* Positional elements initialize the first member; a later
     * designator naming another member switches. */
    union Named pos = { 10, 20 };
    ok &= pos.s.x == 10 && pos.s.y == 20;
    union Named pos2 = { 10, .arr[0] = 99 };
    ok &= pos2.arr[0] == 99 && pos2.arr[1] == 0;
    union Named pos3 = { 10, 20, .arr[0] = 99 };
    ok &= pos3.arr[0] == 99 && pos3.arr[1] == 0;

    /* Elided scalar into a union member and whole-union copy. */
    struct NamedOuter el = { .u = 10, .u.s.y = 20 };
    ok &= el.u.s.x == 10 && el.u.s.y == 20;
    struct NamedOuter el2 = { .u.arr = { 1, 2 }, .u = 10 };
    ok &= el2.u.s.x == 10 && el2.u.s.y == 0;
    union Named other = { { 10, 20 } };
    struct NamedOuter cp = { .u = other, .u.s.x = 5 };
    ok &= cp.u.s.x == 5 && cp.u.s.y == 0;

    /* Anonymous unions nested in structs, and unions inside unions:
     * only the switched union reinitializes, siblings keep values. */
    struct { union { int a; long b; }; int c; } j = { .a = 5, .c = 7, .b = 9 };
    ok &= j.b == 9 && j.c == 7;
    struct { struct { union { int a; int b; }; int c; }; int d; } k =
        { .a = 5, .c = 7, .b = 9, .d = 1 };
    ok &= k.b == 9 && k.c == 7 && k.d == 1;
    union { struct { union { int a; int b; }; int x; } s; int arr[2]; } l =
        { .s.a = 5, .s.x = 7, .s.b = 9 };
    ok &= l.s.b == 9 && l.s.x == 7;
    union { struct { union { int a; int b; }; int x; } s; int arr[2]; } m =
        { .s.a = 5, .s.x = 7, .arr[0] = 9 };
    ok &= m.arr[0] == 9 && m.arr[1] == 0;

    /* Arrays of unions, compound literals, ranges, bit-fields. */
    union Named arr2[2] = { { .s.x = 1, .s.y = 2, .arr[0] = 9 },
                            { .arr[0] = 3, .arr[1] = 4, .s.y = 8 } };
    ok &= arr2[0].arr[0] == 9 && arr2[0].arr[1] == 0;
    ok &= arr2[1].s.x == 0 && arr2[1].s.y == 8;
    union Named made = make_switched();
    ok &= made.arr[0] == 99 && made.arr[1] == 0;
    union Named ra[2] = { [0 ... 1] = { .s.x = 1, .s.y = 2, .arr[0] = 9 } };
    ok &= ra[0].arr[0] == 9 && ra[0].arr[1] == 0;
    ok &= ra[1].arr[0] == 9 && ra[1].arr[1] == 0;
    union { unsigned w; struct { unsigned bf : 20; unsigned hi : 12; } s; } bf =
        { .w = 0xFFFFFFFFu, .s.bf = 5 };
    ok &= bf.s.bf == 5 && bf.s.hi == 0;
    union { double d; int arr[2]; } fd = { .d = 1.5, .arr[0] = 3 };
    ok &= fd.arr[0] == 3 && fd.arr[1] == 0;

    printf(ok ? "union designated member switch ok\n" : "FAIL\n");
    return ok ? 0 : 1;
}
