typedef int (*Cb)(int);

int gcc_shlib_call(Cb f, int v) { return f(v); }
int fa(int x);
int fb(int x);
int fa_rec(int v, Cb outer, int d);

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) return fa_rec(1, (Cb)0, 8); /* 9 live bindings -> SIGILL */
    if (fa(4) != 7) return 1;
    if (fb(4) != 43) return 2;
    if (fa_rec(1, (Cb)0, 7) != 8) return 3;
    return 0;
}
