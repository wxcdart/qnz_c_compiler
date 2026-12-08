/* Regression test: tail-call optimization must not tear down or reuse a
 * frame when a local struct/union containing an array member decays to a
 * pointer without `&`, and static local structs containing arrays must not
 * use the frame mirror when their array member decays. */

struct S {
    int a[4];
};

union U {
    int a[4];
    long long raw[2];
};

struct Outer {
    int pad;
    struct S in;
};

__attribute__((noinline))
static int chk(const int *p, int base) {
    volatile int clobber[32];
    for (int i = 0; i < 32; i++) clobber[i] = 0x55555555;
    (void)clobber[0];
    return (p[0] == base && p[1] == base + 1 && p[2] == base + 2 && p[3] == base + 3) ? 0 : 1;
}

__attribute__((noinline))
static int sibling_struct_array(int x) {
    struct S s;
    s.a[0] = x;
    s.a[1] = x + 1;
    s.a[2] = x + 2;
    s.a[3] = x + 3;
    int *p = s.a;
    return chk(p, x);
}

__attribute__((noinline))
static int sibling_union_array(int x) {
    union U u;
    u.a[0] = x;
    u.a[1] = x + 1;
    u.a[2] = x + 2;
    u.a[3] = x + 3;
    int *p = u.a;
    return chk(p, x);
}

__attribute__((noinline))
static int sibling_nested_struct_array(int x) {
    struct Outer o;
    o.pad = 99;
    o.in.a[0] = x;
    o.in.a[1] = x + 1;
    o.in.a[2] = x + 2;
    o.in.a[3] = x + 3;
    int *p = o.in.a;
    return chk(p, x);
}

__attribute__((noinline))
static int sibling_param_struct_array(struct S p) {
    int *q = p.a;
    return chk(q, 50);
}

__attribute__((noinline))
static int self_tail_struct_array(int n, const int *prev) {
    if (n == 0) return chk(prev, 70);
    struct S s;
    s.a[0] = 70;
    s.a[1] = 71;
    s.a[2] = 72;
    s.a[3] = 73;
    return self_tail_struct_array(n - 1, s.a);
}

int main(void) {
    if (sibling_struct_array(10) != 0) return 1;
    if (sibling_union_array(20) != 0) return 2;
    if (sibling_nested_struct_array(30) != 0) return 3;

    struct S arg = {{50, 51, 52, 53}};
    if (sibling_param_struct_array(arg) != 0) return 4;

    if (self_tail_struct_array(3, 0) != 0) return 5;

    return 0;
}
