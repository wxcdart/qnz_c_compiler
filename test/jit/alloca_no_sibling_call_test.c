/* Regression: a function that calls alloca grew its frame dynamically, so
 * it must not turn `return callee(p)` into a sibling tail jump. The jump
 * dropped the caller's frame and made __builtin_return_address(1) in the
 * callee read the wrong frame (execute/20010122-1, O1+). */
#define NOINLINE __attribute__((noinline))

void *NOINLINE leaf_ra0(void) { return __builtin_return_address(0); }
void *NOINLINE callee_ra1(char *p) { (void)p; return __builtin_return_address(1); }

void *NOINLINE via_alloca(void) {
    char *save = (char *)__builtin_alloca(4);
    return callee_ra1(save);
}

void *(*volatile fp_leaf)(void) = leaf_ra0;
void *(*volatile fp_via)(void) = via_alloca;

void *NOINLINE call_leaf(void) { void *r = fp_leaf(); return r; }
void *NOINLINE call_via(void) { void *r = fp_via(); return r; }

int main(void) {
    /* Both return addresses point into the same kind of call site in
     * call_*; they differ by function, so check against a per-site
     * second read instead: the two calls from one site must agree. */
    void *a = call_via();
    void *b = call_via();
    if (a != b) return 1;
    /* The level-1 address must lie inside call_via, not main. */
    char *lo = (char *)call_via, *hi = (char *)call_leaf;
    char *x = (char *)a;
    if (lo < hi) { if (!(x > lo && x < hi)) return 2; }
    else { if (!(x > lo)) return 2; }
    return 0;
}
