#include <stdio.h>

/* Sprint 840: nested casts, multiple grouping parentheses, array
 * members, and -1 offsets in static brace/scalar initializers.
 * A trailing +/- scales by its left operand's type:
 *   (char *)((&arr[2]) - 1)   subtracts in int units (cast after)
 *   (char *)(int *)(&arr[2]) - 1  in char units (outermost cast)
 *   (int *)(char *)(&arr[2]) - 1  in int units (outermost cast)
 *   ((char *)(&arr[2])) - 1   in char units (cast in closed group)
 * The brace walker previously scaled by the last cast seen, and the
 * scalar constant-pointer evaluator could not parse nested casts or
 * grouping around the address at all.  Function-pointer slots with
 * grouping (`{(&f)}`, `= ((&f))`) held zero. */
static int arr[8] = {10, 11, 12, 13, 14, 15, 16, 17};
static short sarr[6] = {20, 21, 22, 23, 24, 25};

struct S {
    int pad;
    int a[4];
    short b[4];
};
static struct S s = {7, {30, 31, 32, 33}, {40, 41, 42, 43}};

static int *p[] = {
    (&arr[2]) - 1,              /* &arr[1] */
    ((&arr[2])) - 1,            /* &arr[1] */
    (((&arr[3]))) - 2,          /* &arr[1] */
    (int *)((&arr[2]) - 1),     /* &arr[1] */
    (int *)((char *)(&arr[2]) - 1) + 1, /* byte-1 then int+1: arr+8-1+4 */
    ((&arr[2]) - 1) + 2,        /* &arr[3] */
    &s.a[2] - 1,                /* &s.a[1] */
    ((&s.a[3])) - 1,            /* &s.a[2] */
    (int *)((&s.a[2]) - 1),     /* &s.a[1] */
};
static char *q[] = {
    (char *)((&arr[2]) - 1),    /* (char *)&arr[1] */
    ((char *)(&arr[2])) - 1,    /* (char *)&arr[2] - 1 */
    (char *)(int *)(&arr[2]) - 1,
    (char *)((&s.a[2]) - 1),    /* (char *)&s.a[1] */
    ((&"abcdef"[3]) - 1),       /* "cdef" */
    (char *)((&"abcdef"[3]) - 1),
};
static short *r[] = {
    (&sarr[2]) - 1,             /* &sarr[1] */
    (short *)((char *)(&sarr[2]) - 2), /* &sarr[1] */
    &s.b[3] - 1,                /* &s.b[2] */
    ((&s.b[2])) - 1,            /* &s.b[1] */
};

static int *scalar_a = (int *)(char *)((&arr[2]) - 1);
static int *scalar_b = (int *)(char *)(&arr[2]) - 1;
static int *scalar_c = ((&arr[2])) - 1;
static int *scalar_d = &s.a[2] - 1;
static int *scalar_e = ((&s.a[3])) - 1;
static char *scalar_q = (char *)(int *)(&arr[2]) - 1;

static int f(void) { return 42; }
static int (*fp[])(void) = {(&f), ((&f)), (int (*)(void))(&f), &f, f};
static int (*scalar_fp)(void) = ((&f));
static int (*scalar_fp2)(void) = (f);

struct H { int *p; char *q; };
static struct H h = {(int *)(char *)((&arr[2]) - 1), (char *)(int *)(&arr[2]) - 1};

int main(void) {
    static int *lp[] = {(int *)(char *)((&arr[3]) - 1), ((&arr[3])) - 1,
                        (int *)(char *)(&arr[3]) - 1};
    int fails = 0;
    if (p[0] != &arr[1] || *p[0] != 11) fails++;
    if (p[1] != &arr[1]) fails++;
    if (p[2] != &arr[1]) fails++;
    if (p[3] != &arr[1]) fails++;
    if ((char *)p[4] != (char *)&arr[2] + 3) fails++;
    if (p[5] != &arr[3] || *p[5] != 13) fails++;
    if (p[6] != &s.a[1] || *p[6] != 31) fails++;
    if (p[7] != &s.a[2] || *p[7] != 32) fails++;
    if (p[8] != &s.a[1]) fails++;
    if (q[0] != (char *)&arr[1]) fails++;
    if (q[1] != (char *)&arr[2] - 1) fails++;
    if (q[2] != (char *)&arr[2] - 1) fails++;
    if (q[3] != (char *)&s.a[1]) fails++;
    if (q[4][0] != 'c' || q[4][1] != 'd') fails++;
    if (q[5][0] != 'c' || q[5][1] != 'd') fails++;
    if (r[0] != &sarr[1] || *r[0] != 21) fails++;
    if (r[1] != &sarr[1]) fails++;
    if (r[2] != &s.b[2] || *r[2] != 42) fails++;
    if (r[3] != &s.b[1] || *r[3] != 41) fails++;
    if (scalar_a != &arr[1]) fails++;
    if (scalar_b != &arr[1]) fails++;
    if (scalar_c != &arr[1]) fails++;
    if (scalar_d != &s.a[1]) fails++;
    if (scalar_e != &s.a[2]) fails++;
    if (scalar_q != (char *)&arr[2] - 1) fails++;
    if (fp[0]() != 42 || fp[1]() != 42 || fp[2]() != 42) fails++;
    if (fp[3]() != 42 || fp[4]() != 42) fails++;
    if (scalar_fp() != 42 || scalar_fp2() != 42) fails++;
    if (h.p != &arr[1] || h.q != (char *)&arr[2] - 1) fails++;
    if (lp[0] != &arr[2] || lp[1] != &arr[2] || lp[2] != &arr[2]) fails++;
    printf("fails=%d\n", fails);
    return fails != 0;
}
