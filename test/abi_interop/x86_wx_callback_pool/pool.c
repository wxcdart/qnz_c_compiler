typedef int (*Callback)(int);
int gcc_invoke(Callback, int);
int gcc_exchange_callback(int, Callback);
int gcc_two_threads(void);

/* Each recursive activation must retain a distinct callback value. */
static int binding(int value, Callback outer, int depth) {
    int cell = value;
    int inner(int add) { cell += add; return cell; }
    Callback self = inner;
    if (self != &inner || self == outer) return 1000;
    if (depth) {
        int result = binding(value + 1, self, depth - 1);
        int expected = depth == 1 ? value : value + 1;
        return result + (gcc_invoke(self, 1) == expected ? 0 : 1000);
    }
    if (outer && gcc_invoke(outer, -1) != value - 2) return 1001;
    return gcc_invoke(self, 0);
}

int gcc_pool_owner(int idx) {
    int add = 10 * (idx + 1);
    int handler(int n) { return add + n; }
    return gcc_exchange_callback(idx, handler);
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) return binding(1, (Callback)0, 8); /* Nine live bindings. Must trap. */
    for (int i = 0; i < 64; ++i) {
        if (binding(1, (Callback)0, 0) != 1) return 1;
        /* Eight slots must fit, and all must be reusable after return. */
        if (binding(1, (Callback)0, 7) != 8) return 2;
    }
    if (!gcc_two_threads()) return 3;
    return 0;
}
