typedef void MarkFn(int);

static int g_acc = 0;

static void add_mark(int x) {
    g_acc += x;
}

static inline void call_mark(MarkFn *mark_func, int v) {
    mark_func(v);
}

int main(void) {
    call_mark(add_mark, 7);
    call_mark(add_mark, 5);
    return (g_acc == 12) ? 0 : 1;
}
