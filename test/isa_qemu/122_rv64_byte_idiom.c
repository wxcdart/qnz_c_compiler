/* Naturally aligned byte loops, sentinels, and defined scalar fallbacks. */
static _Alignas(8) unsigned char src[153] = {7};
static _Alignas(8) unsigned char dst[273];
static unsigned char plain[149];

__attribute__((noinline)) int aligned_fill(int add) {
    int i;
    for (i = 0; i < 136; ++i) dst[i] = 171;
    return i + add;
}

__attribute__((noinline)) void aligned_copy(void) {
    for (int i = 0; i < 136; ++i) dst[i] = src[i];
}

__attribute__((noinline)) void partial_copy(void) {
    for (int i = 0; i < 137; ++i) dst[i] = src[i];
}

__attribute__((noinline)) void forward_overlap(void) {
    for (int i = 0; i < 136; ++i) dst[i + 1] = dst[i];
}

__attribute__((noinline)) void reverse_overlap(void) {
    for (int i = 0; i < 136; ++i) dst[i] = dst[i + 1];
}

__attribute__((noinline)) void variable_copy(int n) {
    for (int i = 0; i < n; ++i) dst[i] = src[i];
}

__attribute__((noinline)) void unproven_alignment(void) {
    for (int i = 0; i < 136; ++i) plain[i] = src[i];
}

static unsigned char pattern(int i) { return (unsigned char)(i * 67 + 53); }

int main(void) {
    for (int i = 0; i < 153; ++i) src[i] = pattern(i);
    if (aligned_fill(13) != 149) return 1;
    for (int i = 0; i < 273; ++i)
        if (dst[i] != (i < 136 ? 171 : 0)) return 2;
    aligned_copy();
    for (int i = 0; i < 273; ++i)
        if (dst[i] != (i < 136 ? pattern(i) : 0)) return 3;
    partial_copy();
    for (int i = 0; i < 273; ++i)
        if (dst[i] != (i < 137 ? pattern(i) : 0)) return 4;
    forward_overlap();
    for (int i = 0; i < 273; ++i)
        if (dst[i] != (i < 137 ? pattern(0) : 0)) return 5;
    variable_copy(138);
    reverse_overlap();
    for (int i = 0; i < 273; ++i)
        if (dst[i] != (i < 136 ? pattern(i + 1) : i < 138 ? pattern(i) : 0)) return 6;
    unproven_alignment();
    for (int i = 0; i < 149; ++i)
        if (plain[i] != (i < 136 ? pattern(i) : 0)) return 7;
    for (int i = 0; i < 153; ++i)
        if (src[i] != pattern(i)) return 8;
    return 0;
}
