struct table {
    int (*callbacks[16])(void);
    unsigned limits[16];
};

static int callback(void) { return 1; }

static __attribute__((noinline)) void setup(struct table *t) {
    for (int i = 0; i < 16; ++i) {
        t->callbacks[i] = callback;
        t->limits[i] = 0;
    }
}

static __attribute__((noinline)) void fill_supported(unsigned *limits) {
    for (int i = 0; i < 16; ++i) limits[i] = 7;
}

int main(void) {
    struct table t = {0};
    fill_supported(t.limits);
    for (int i = 0; i < 16; ++i) if (t.limits[i] != 7) return 32 + i;
    setup(&t);
    for (int i = 0; i < 16; ++i)
        if (t.callbacks[i] != callback || t.limits[i] != 0) return i + 1;
    return 0;
}
