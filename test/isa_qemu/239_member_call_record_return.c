// Calls whose callee is a general expression (member, table entry, call
// result) return records the same way a direct call does.
extern int printf(const char *, ...);

typedef struct { float x, y, z; } F3;
typedef struct { double x, y; } D2;
typedef struct { float f; int i; } FI;
typedef struct { float f; } F1;
typedef struct { int a, b, c; } I3;

static F3 r_f3(int i) { F3 v = {i, i + 1, i + 2}; return v; }
static D2 r_d2(int i) { D2 v = {i, i + 1}; return v; }
static FI r_fi(int i) { FI v = {i, i + 1}; return v; }
static F1 r_f1(int i) { F1 v = {i}; return v; }
static I3 r_i3(int i) { I3 v = {i, i + 1, i + 2}; return v; }

struct ops {
    F3 (*f3)(int);
    D2 (*d2)(int);
    FI (*fi)(int);
    F1 (*f1)(int);
    I3 (*i3)(int);
};
static struct ops fixed = {r_f3, r_d2, r_fi, r_f1, r_i3};
typedef D2 (*D2Fn)(int);
static D2Fn get(void) { return r_d2; }

static void show(struct ops *p) {
    F3 a = p->f3(1);
    D2 b = p->d2(2);
    FI c = p->fi(3);
    F1 d = p->f1(4);
    I3 e = p->i3(5);
    printf("%d %d %d %d %d %d %d %d %d\n", (int)a.x, (int)a.z, (int)b.x, (int)b.y,
           (int)c.f, c.i, (int)d.f, e.a, e.c);
}

int main(void) {
    volatile int one = 1;
    D2Fn table[2] = {r_d2, r_d2};
    show(&fixed);
    D2 t = table[one](6), g = get()(8);
    printf("%d %d %d %d\n", (int)t.x, (int)t.y, (int)g.x, (int)g.y);
    printf("%d %d\n", (int)fixed.d2(9).y, (int)fixed.fi(10).f);
    return 0;
}
