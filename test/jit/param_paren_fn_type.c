static int add_cb(int a, int b) {
    return a + b;
}

static int apply(int (cb)(int, int), int a, int b) {
    return cb(a, b);
}

int main(void) {
    return apply(add_cb, 19, 23) == 42 ? 0 : 1;
}
