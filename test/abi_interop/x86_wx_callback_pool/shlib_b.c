typedef int (*Cb)(int);
int gcc_shlib_call(Cb f, int v);

int fb(int x) {
    int inner(int y) { return x * 10 + y; }
    return gcc_shlib_call(inner, 3);
}
