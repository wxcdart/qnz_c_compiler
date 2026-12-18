#include <math.h>
#include <stdint.h>

typedef union {
    int32_t int32;
    double float64;
    void *ptr;
} U;

typedef struct {
    U u;
    int64_t tag;
} V;

static int check_arr(V a, V b) {
    V arr[2] = { a, b };
    V args[] = { a, b };
    if (sizeof(args) != 2 * sizeof(V)) return 3;
    if (arr[0].u.int32 != a.u.int32 || arr[0].tag != a.tag) return 1;
    if (arr[1].u.int32 != b.u.int32 || arr[1].tag != b.tag) return 2;
    if (args[0].u.int32 != a.u.int32 || args[0].tag != a.tag) return 4;
    if (args[1].u.int32 != b.u.int32 || args[1].tag != b.tag) return 5;
    return 0;
}

typedef struct {
    int x;
    V val;
} Wrap;

static int check_wrap(V *argv) {
    Wrap w = { 1, argv[0] };
    if (w.x != 1 || w.val.u.int32 != argv[0].u.int32 || w.val.tag != argv[0].tag) return 1;
    return 0;
}

int main(void) {
    V v = (V){ (U){ .float64 = NAN }, 8 };
    if (!isnan(v.u.float64) || v.tag != 8) return 10;

    V a = { .u = { .int32 = 111 }, .tag = 1 };
    V b = { .u = { .int32 = 222 }, .tag = 2 };
    if (check_arr(a, b) != 0) return 20;
    if (check_wrap(&a) != 0) return 30;
    return 0;
}
