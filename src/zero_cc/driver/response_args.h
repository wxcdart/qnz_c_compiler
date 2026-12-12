#ifndef ZERO_CC_DRIVER_RESPONSE_ARGS_H
#define ZERO_CC_DRIVER_RESPONSE_ARGS_H

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

/* argv borrows both the original arguments and pointers into these buffers. */
typedef struct ZcResponseBuffer {
    struct ZcResponseBuffer *next;
    char text[];
} ZcResponseBuffer;

typedef struct {
    char **argv;
    int argc;
    size_t capacity;
    ZcResponseBuffer *buffers;
} ZcResponseArgs;

static inline void zc_response_args_free(ZcResponseArgs *args) {
    while (args->buffers) {
        ZcResponseBuffer *next = args->buffers->next;
        free(args->buffers);
        args->buffers = next;
    }
    free(args->argv);
}

static inline bool zc_response_args_append(ZcResponseArgs *args, char *arg) {
    if (args->argc == INT_MAX || args->capacity > (size_t)-1 / 2 / sizeof(*args->argv))
        return false;
    if ((size_t)args->argc + 1 >= args->capacity) {
        size_t capacity = args->capacity ? args->capacity * 2 : 16;
        char **argv = realloc(args->argv, capacity * sizeof(*args->argv));
        if (!argv) return false;
        args->argv = argv;
        args->capacity = capacity;
    }
    args->argv[args->argc++] = arg;
    args->argv[args->argc] = NULL;
    return true;
}

static inline bool zc_response_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static inline bool zc_response_args_expand(ZcResponseArgs *args, int argc, char **argv) {
    for (int i = 0; i < argc; i++) {
        FILE *file = i > 0 && argv[i][0] == '@' && argv[i][1] ?
            fopen(argv[i] + 1, "rb") : NULL;
        if (!file) {
            if (!zc_response_args_append(args, argv[i])) return false;
            continue;
        }
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        fseek(file, 0, SEEK_SET);
        if (size <= 0 || size >= (1 << 20)) {
            fclose(file);
            continue;
        }
        ZcResponseBuffer *buffer = malloc(sizeof(*buffer) + (size_t)size + 1);
        if (!buffer) {
            fclose(file);
            return false;
        }
        size_t read = fread(buffer->text, 1, (size_t)size, file);
        fclose(file);
        buffer->text[read] = '\0';
        buffer->next = args->buffers;
        args->buffers = buffer;
        char *p = buffer->text;
        while (*p) {
            while (zc_response_space(*p)) p++;
            if (!*p) break;
            char *token = p;
            while (*p && !zc_response_space(*p)) p++;
            if (*p) *p++ = '\0';
            if (!zc_response_args_append(args, token)) return false;
        }
    }
    return true;
}

#endif
