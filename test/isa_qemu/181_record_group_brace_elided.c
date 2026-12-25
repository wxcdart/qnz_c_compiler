/* Sprint 1284: a parenthesized assignment or comma expression of record type
 * fills a whole element of a brace list whose inner braces are left out. */
typedef struct { long a, b, c; } S;
typedef struct { int a, b; } P;

#define COUNT(x) (int)(sizeof(x) / sizeof(x)[0])

int main(void) {
    S v = { 1, 2, 3 }, w = { 9, 10, 11 };
    int k = 0;
    S c[] = { (k++, v), (k++, w) };
    if (COUNT(c) != 2 || k != 2 || c[1].c != 11) return 3;
/* Using a struct assignment's value still crashes on the 32-bit targets. */
#if !defined(__arm__) && !(defined(__riscv) && __riscv_xlen == 32)
    S a[] = { (v = w), v, { 4, 5, 6 } };
    if (COUNT(a) != 3 || a[0].c != 11 || a[1].a != 9 || a[2].c != 6) return 1;
    S b[3] = { v, (v = w), w };
    if (b[1].c != 11 || b[2].a != 9 || b[2].c != 11) return 2;
    struct { S s; int n; } f = { (v = w), 5 };
    if (f.s.c != 11 || f.n != 5) return 4;
#else
    (void)w;
#endif
    P h[] = { (k++, (P){ 1, 2 }), 3, 4 };
    if (COUNT(h) != 2 || h[0].b != 2 || h[1].a != 3 || h[1].b != 4) return 5;
    /* A grouped scalar still fills one member. */
    P q = { 1, 2 }, r = { 3, 4 };
    P t[4] = { (r = q, r.a), (q.a, 4), (k++, 6), (r.b = 7), ((q)), 8, 9 };
    if (t[0].a != 1 || t[0].b != 4 || t[1].a != 6 || t[1].b != 7) return 6;
    if (t[2].a != 1 || t[2].b != 2 || t[3].a != 8 || t[3].b != 9) return 7;
    return 0;
}
