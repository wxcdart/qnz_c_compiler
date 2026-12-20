#include <stdint.h>
#include <stdlib.h>

static volatile size_t size_max = (size_t)-1;
static volatile size_t top_bit = (size_t)1 << (sizeof(size_t) * 8 - 1);

int main(void) {
    if (malloc(size_max) || malloc(top_bit) || malloc(top_bit - 1)) return 1;
    if (calloc(2, top_bit) || calloc(1, size_max)) return 2;
    if (realloc(0, size_max)) return 3;

    unsigned char *old = malloc(37);
    if (!old || ((uintptr_t)old & 15)) return 4;
    for (size_t i = 0; i < 37; ++i) old[i] = (unsigned char)(i + 1);
    if (realloc(old, size_max)) return 5;
    for (size_t i = 0; i < 37; ++i) {
        if (old[i] != i + 1) return 6;
    }
    unsigned char *grown = realloc(old, 128);
    if (!grown || ((uintptr_t)grown & 15)) return 7;
    for (size_t i = 0; i < 37; ++i) {
        if (grown[i] != i + 1) return 8;
    }
    unsigned char *zeroed = calloc(23, 3);
    if (!zeroed || ((uintptr_t)zeroed & 15)) return 9;
    for (size_t i = 0; i < 69; ++i) {
        if (zeroed[i] != 0) return 10;
    }
    unsigned char *large = malloc(300000);
    if (!large || ((uintptr_t)large & 15)) return 11;
    large[0] = 23;
    large[299999] = 42;
    if (large[0] + large[299999] != 65) return 12;
    free(large);
    free(zeroed);
    free(grown);
    return 0;
}
