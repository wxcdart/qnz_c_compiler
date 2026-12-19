#include <stdint.h>

typedef struct { int a, b; } Pair;
typedef struct { uint64_t n; Pair args[2]; unsigned count; } Inner;
typedef struct {
    Inner inner;
    unsigned long position;
    int section, size_sym;
    unsigned line, width;
    int kind;
} Outer;
typedef struct { Outer *p; unsigned long count; } Pool;

typedef struct {
    unsigned front;
    Inner values[2];
    unsigned rear;
} Nested;

__attribute__((noinline))
static void add(Pool *pool, Inner expr, unsigned width, int kind) {
    pool->p[pool->count++] = (Outer){expr, 23, 29, 31, 37, width, kind};
}

__attribute__((noinline))
static void place(Nested *out, Inner expr) {
    *out = (Nested){.front = 13, .values[1] = expr, .rear = 17};
}

static int matches(const Inner *p) {
    return p->n == 123456 && p->args[0].a == 3 && p->args[0].b == 5 &&
        p->args[1].a == 7 && p->args[1].b == 11 && p->count == 2;
}

int main(void) {
    Outer slots[2];
    Pool p = {slots, 0};
    Inner expr = {123456, {{3, 5}, {7, 11}}, 2};
    add(&p, expr, 17, 19);
    if (p.count != 1 || !matches(&slots[0].inner)) return 1;
    if (slots[0].position != 23 || slots[0].section != 29 || slots[0].size_sym != 31 ||
        slots[0].line != 37 || slots[0].width != 17 || slots[0].kind != 19) return 2;
    Nested nested;
    place(&nested, expr);
    if (!matches(&nested.values[1]) || nested.front != 13 || nested.rear != 17) return 3;
    if (nested.values[0].n || nested.values[0].args[1].b || nested.values[0].count) return 4;
    return 0;
}
