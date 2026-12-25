/* Records and vectors defined in another translation unit, used by value:
 * arguments, initializer lists and the value of an assignment to them. */
typedef struct { int m[2]; } Pair;
typedef struct { short m[3]; } Odd;
typedef struct { int m[6]; } Wide;
typedef int V4 __attribute__((vector_size(16)));

extern Pair ga, ha;
extern Odd gs, hs;
extern Wide gw, hw;
extern V4 v4;

static int pair(Pair p) { return p.m[0] * 10 + p.m[1]; }
static int odd(Odd s) { return s.m[0] * 100 + s.m[1] * 10 + s.m[2]; }
static int wide(Wide w) { return w.m[0] * 10 + w.m[5]; }
static int vec(V4 v) { return v[0] * 10 + v[3]; }

int main(void)
{
    if (pair(ha) != 12 || odd(hs) != 345 || wide(hw) != 16 || vec(v4) != 14) return 1;

    Pair a[] = {ha, ha, ha};
    if (sizeof a / sizeof a[0] != 3 || pair(a[1]) != 12 || pair(a[2]) != 12) return 2;
    struct { int tag; Odd s; } box = {7, hs};
    if (box.tag != 7 || odd(box.s) != 345) return 3;
    V4 vs[2] = {v4, v4};
    if (vec(vs[1]) != 14) return 4;

    Pair b = (ga = ha);
    if (pair(b) != 12 || pair(ga) != 12) return 5;
    Odd s = (gs = hs);
    if (odd(s) != 345 || odd(gs) != 345) return 6;
    Wide w = (gw = hw);
    if (wide(w) != 16 || wide(gw) != 16) return 7;
    if (pair(ga = (Pair){{5, 6}}) != 56 || pair(ga) != 56) return 8;
    return 0;
}
