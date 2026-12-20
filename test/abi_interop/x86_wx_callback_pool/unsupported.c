/* Taking a capturing callback address must not fall back in unsupported modes. */
typedef int (*Callback)(void);
int gcc_call_for_scope_test(Callback fn) { return fn(); }
int main(int argc, char **argv) {
    (void)argv;
    int captured = argc;
    int nested(void) { return captured; }
    return gcc_call_for_scope_test(nested);
}
