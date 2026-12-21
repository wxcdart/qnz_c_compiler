/* Sprint 914: installed bundled ASan allocation lifetime. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int clean_reuse(void) {
    uintptr_t seen[256];
    int reused = 0;
    for (int i = 0; i < 256; i++) {
        volatile unsigned char *p = malloc(29);
        if (!p) return 1;
        uintptr_t addr = (uintptr_t)p;
        for (int j = 0; j < i; j++) reused |= seen[j] == addr;
        seen[i] = addr;
        p[0] = (unsigned char)i;
        p[28] = (unsigned char)(255 - i);
        if (p[0] != i || p[28] != 255 - i) return 2;
        free((void *)p);
    }
    if (!reused) return 3;

    /* Exercise byte-budget eviction and an allocation larger than the budget. */
    const size_t sizes[] = {600000, 600000, 1200000, 29};
    for (int i = 0; i < 4; i++) {
        size_t n = sizes[i];
        volatile unsigned char *p = malloc(n);
        if (!p) return 4;
        p[n - 1] = 42;
        if (p[n - 1] != 42) return 5;
        free((void *)p);
    }
    puts("bundled heap lifetime passed");
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 100;
    if (!strcmp(argv[1], "reuse")) return clean_reuse();
    int moved = !strcmp(argv[1], "realloc-old");
    int store = !strcmp(argv[1], "free-write");
    if (!moved && !store && strcmp(argv[1], "free-read")) return 100;
    volatile unsigned char *p = malloc(13);
    if (!p) return 101;
    p[12] = 41;
    volatile uintptr_t old_addr = (uintptr_t)p;
    if (moved) {
        volatile unsigned char *next = realloc((void *)p, 79);
        if (!next || (uintptr_t)next == old_addr || next[12] != 41) return 102;
        next[78] = 19;
    } else {
        free((void *)p);
    }
    for (int i = 0; i < 16; i++) {
        volatile unsigned char *next = malloc(13);
        if (!next) return 103;
        next[12] = 3;
        free((void *)next);
    }
    volatile unsigned char *old = (volatile unsigned char *)old_addr;
    if (store) old[12] = 1;
    else if (old[12] != 41) return 104;
    return 0;
}
