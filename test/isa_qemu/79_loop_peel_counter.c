/* Sprint 617: a peeled fill must use the counter from its header test. */
static float a[64], marker;

__attribute__((noinline)) static void shifted_scale(void) {
    for (int i = 0; i < 63; i++) a[i + 1] = a[i] * 2.0f;
}

int main(void) {
    /* This seed changes the temp reuse leading into the initialization. */
    int seed[] = {0};
    marker = 1.0f + seed[0];
    for (int i = 0; i < 64; i++) a[i] = 1.0f;
    shifted_scale();
    if (a[63] != 0x1p63f || marker != 1.0f) return 10;
    return 0;
}
