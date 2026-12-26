/* A nested function reads its enclosing frame: no tail call may drop that
 * frame, a second nested function belongs to the same parent as the first,
 * and a callback passed on from a nested function keeps its captures. */
int printf(const char *, ...);

static int drv(int (*f)(int)) {
    volatile int scratch[40];
    for (int i = 0; i < 40; i++) scratch[i] = -1;
    return f(2) + scratch[5] + 1;
}

static int tail_address(void) {
    int base = 1000;
    int m(int w) { return w + base; }
    return drv(m);
}

static int tail_direct(void) {
    int k = 9;
    int n(int w) {
        volatile int s[40];
        for (int i = 0; i < 40; i++) s[i] = -1;
        return w + k;
    }
    return n(1);
}

static int top(int a) {
    int n(int w) { return w + a; }
    int m(int w) { return w * a; }
    return drv(n) * 100000 + drv(&m);
}

static void same_names(void) {
    int a = 5;
    int n(int w) { return w * a + 7; }
    int m(int w) { return w - a; }
    printf("%d %d %d %d\n", drv(n), drv(&m), n(1), drv(*&m));
}

static int from_sibling(void) {
    int k = 3;
    int n(int w) { return w + k; }
    int call(int w) { return drv(n) + w; }
    return call(1);
}

static int two_deep(void) {
    int k = 3;
    int n(int w) { return w + k; }
    int call(int w) {
        int deeper(int z) { return n(z) + k; }
        return deeper(w);
    }
    return call(1);
}

int main(void) {
    printf("%d %d %d\n", tail_address(), tail_direct(), top(1000));
    same_names();
    printf("%d %d %d\n", from_sibling(), two_deep(), top(10));
    return 0;
}
