typedef int (*Callback)(void);
int main(int argc, char **argv) {
    (void)argv;
    __label__ out;
    int captured = argc;
    int nested(void) {
        if (captured < 0) goto out;
        return captured;
    }
    Callback cb = nested;
    return cb();
out:
    return 1;
}
