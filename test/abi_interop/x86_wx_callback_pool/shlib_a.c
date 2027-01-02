typedef int (*Cb)(int);
int gcc_shlib_call(Cb f, int v);

/* Same function-index layout as shlib_b.c so both generate __zf2_inner and
 * __zf2_inner_tramp; internal linkage prevents collision and interposition. */
int fa(int x) {
    int inner(int y) { return x + y; }
    return gcc_shlib_call(inner, 3);
}

int fa_rec(int v, Cb outer, int d) {
    int cell = v;
    int inner(int a) { cell += a; return cell; }
    Cb self = inner;
    if (self != &inner || self == outer) return 1000;
    if (d) {
        int r = fa_rec(v + 1, self, d - 1);
        int exp = d == 1 ? v : v + 1;
        return r + (gcc_shlib_call(self, 1) == exp ? 0 : 1000);
    }
    if (outer && gcc_shlib_call(outer, -1) != v - 2) return 1001;
    return gcc_shlib_call(self, 0);
}
