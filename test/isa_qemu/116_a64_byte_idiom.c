/* Full footprints, byte values and runtime/overlap fallback for fixed idioms. */
static unsigned char src[149], dst[145];

__attribute__((noinline)) int exact_fill(int add) {
    int i;
    for (i = 0; i < 128; ++i) dst[i] = 171;
    return i + add;
}

__attribute__((noinline)) void exact_copy(void) {
    for (int i = 0; i < 128; ++i) dst[i] = src[i];
}

__attribute__((noinline)) void tail_copy(void) {
    for (int i = 0; i < 129; ++i) dst[i] = src[i];
}

__attribute__((noinline)) void fixed_forward_overlap(void) {
    for (int i = 0; i < 128; ++i) dst[i + 1] = dst[i];
}

__attribute__((noinline)) void fixed_reverse_overlap(void) {
    for (int i = 0; i < 128; ++i) dst[i] = dst[i + 1];
}

__attribute__((noinline)) void variable_copy(int n) {
    for (int i = 0; i < n; ++i) dst[i] = src[i];
}

static unsigned char pattern(int i) { return (unsigned char)(i * 67 + 53); }

int main(void) {
    for (int i = 0; i < 149; ++i) src[i] = pattern(i);
    if (exact_fill(13) != 141) return 1;
    for (int i = 0; i < 145; ++i)
        if (dst[i] != (i < 128 ? 171 : 0)) return 2;
    exact_copy();
    for (int i = 0; i < 145; ++i)
        if (dst[i] != (i < 128 ? pattern(i) : 0)) return 3;
    tail_copy();
    for (int i = 0; i < 145; ++i)
        if (dst[i] != (i < 129 ? pattern(i) : 0)) return 4;
    fixed_forward_overlap();
    for (int i = 0; i < 145; ++i)
        if (dst[i] != (i < 129 ? pattern(0) : 0)) return 5;
    variable_copy(130);
    fixed_reverse_overlap();
    for (int i = 0; i < 145; ++i)
        if (dst[i] != (i < 128 ? pattern(i + 1) : i < 130 ? pattern(i) : 0)) return 6;
    for (int i = 0; i < 149; ++i)
        if (src[i] != pattern(i)) return 7;
    return 0;
}
