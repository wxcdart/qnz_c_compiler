#include <stddef.h>
#include <stdatomic.h>

typedef struct { unsigned lane[8]; } WideStruct;
typedef unsigned WideVector __attribute__((vector_size(64)));
static _Atomic(WideStruct) wide_struct;
static _Atomic(WideVector) wide_vector;
static volatile size_t width;
static int pointer_evaluations;

static void *query_pointer(void) {
    ++pointer_evaluations;
    return 0;
}

int main(void) {
    if (atomic_is_lock_free(&wide_struct) || atomic_is_lock_free(&wide_vector)) return 1;
    width = 32;
    if (__atomic_is_lock_free(width, query_pointer()) || pointer_evaluations != 1) return 2;
    width = 64;
    if (__atomic_is_lock_free(width++, query_pointer()) || width != 65) return 3;
    width = sizeof(int);
    if (!__atomic_is_lock_free(width, query_pointer()) || pointer_evaluations != 3) return 4;
    return 0;
}
