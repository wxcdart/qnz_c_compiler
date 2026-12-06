/* Regression: with -flto, a function that has a goto label crashed the compiler
 * (heap use after free in zero_cc_lower_ast). The label names were recorded as
 * pointers into the semantic tmp arena, which is destroyed after the first LTO
 * phase, and the deferred lowering compared against them later. Valid at
 * -O0..-O3 with or without -flto. argc is 1 without arguments, so the goto is
 * taken and main returns 0. */
static int pick(int x) {
    if (x) goto done;
    return 1;
done:
    return 2;
}

int main(int argc, char **argv) {
    (void)argv;
    if (pick(argc) != 2) return 1;
    if (argc > 5) goto out;
    return 0;
out:
    return 3;
}
