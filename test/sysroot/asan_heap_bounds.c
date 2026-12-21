/* Sprint 913: bundled heap sanitizer compatibility and live redzones. */
#define _GNU_SOURCE
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int unaligned_word __attribute__((aligned(1), may_alias));

static int startup_ok;

static __attribute__((constructor)) void allocate_before_main(void) {
    volatile unsigned char *p = malloc(3);
    if (!p) return;
    p[2] = 99;
    startup_ok = p[2] == 99;
    free((void *)p);
}

static void *allocate_repeatedly(void *error) {
    for (size_t i = 1; i < 33; i++) {
        volatile unsigned char *p = calloc(i, 1);
        if (!p || p[i - 1]) {
            *(int *)error = 1;
            return NULL;
        }
        p[0] = (unsigned char)i;
        unsigned char *next = realloc((void *)p, i + 12);
        if (!next || next[0] != i) {
            *(int *)error = 1;
            return NULL;
        }
        free(next);
    }
    return NULL;
}

static int clean(void) {
    volatile size_t huge = SIZE_MAX;
    unsigned char *buf = calloc(3, 5);
    if (!buf || malloc_usable_size(buf) != 15) return 1;
    for (int i = 0; i < 15; i++) if (buf[i]) return 2;
    buf[0] = 23;
    buf[14] = 42;
    errno = 0;
    if (realloc(buf, huge) || errno != ENOMEM || buf[0] != 23 || buf[14] != 42) return 3;
    unsigned char *grown = realloc(buf, 65);
    if (!grown || grown[0] != 23 || grown[14] != 42) return 4;
    grown[64] = 42;
    unsigned char *shrunk = realloc(grown, 9);
    if (!shrunk || shrunk[0] != 23 || malloc_usable_size(shrunk) != 9) return 5;
    free(shrunk);
    errno = 0;
    if (calloc(huge, 16) || errno != ENOMEM) return 6;

    void *aligned = NULL;
    if (posix_memalign(&aligned, 64, 19) || ((uintptr_t)aligned & 63) ||
        malloc_usable_size(aligned) != 19) return 7;
    ((unsigned char *)aligned)[18] = 42;
    free(aligned);
    aligned = aligned_alloc(128, 256);
    if (!aligned || ((uintptr_t)aligned & 127) || malloc_usable_size(aligned) != 256) return 8;
    free(aligned);
    free(malloc(0));
    free(NULL);

    /* musl reallocates a buffer first obtained by the application's malloc. */
    char message[] = "heap runtime keeps musl in charge\n";
    FILE *stream = fmemopen(message, sizeof message - 1, "r");
    char *line = malloc(4);
    size_t cap = 4;
    if (!stream || !line || getline(&line, &cap, stream) <= 0 || strcmp(line, message)) return 9;
    fclose(stream);
    free(line);
    pthread_t threads[4];
    int failed[4] = {0};
    for (int i = 0; i < 4; i++) {
        if (pthread_create(&threads[i], NULL, allocate_repeatedly, &failed[i])) return 10;
    }
    for (int i = 0; i < 4; i++) {
        if (pthread_join(threads[i], NULL) || failed[i]) return 11;
    }
    puts("bundled heap clean passed");
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2 || !startup_ok) return 100;
    if (!strcmp(argv[1], "clean")) return clean();
    if (!strcmp(argv[1], "shrink")) {
        unsigned char *old = calloc(32, 1);
        if (!old) return 102;
        volatile size_t small = 5;
        volatile unsigned char *p = realloc(old, small);
        if (!p) return 103;
        p[small] = 1;
        return 0;
    }
    const int left = !strcmp(argv[1], "left");
    const int cross = !strcmp(argv[1], "cross");
    const int zero = !strcmp(argv[1], "zero");
    volatile size_t count = zero ? 0 : cross ? 8 : 13;
    volatile unsigned char *buf = calloc(count, 1);
    if (!buf) return 101;
    volatile int offset = left ? -1 : cross ? 6 : (int)count;
    if (cross) {
        volatile unaligned_word *word = (volatile unaligned_word *)(buf + offset);
        return (int)*word;
    }
    if (left) {
        buf[offset] = 1;
        return 0;
    }
    return buf[offset];
}
