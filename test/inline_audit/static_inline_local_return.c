#include <stdio.h>

static volatile int hits;

static inline int normalized(int x) {
    int tmp = x * 3 + 5;
    return tmp;
}

int caller_local(int x) {
    int tmp = x - 4;
    return normalized(x) + tmp;
}

int caller_once(int *p) {
    return normalized((*p)++);
}

static int hit(int x) {
    ++hits;
    return x * 2;
}

static inline int effect_initializer(int x) {
    int tmp = hit(x);
    return tmp;
}

static inline int volatile_local(int x) {
    volatile int tmp = x + 1;
    return tmp;
}

static inline int narrower_local(int x) {
    short tmp = x + 2;
    return tmp;
}

static inline int static_local(void) {
    static int tmp = 17;
    return tmp;
}

static inline int additional_stmt(int x) {
    int tmp = x - 2;
    if (tmp < 0) return 0;
    return tmp;
}

static inline int atomic_local(int x) {
    _Atomic int tmp = x + 2;
    return tmp;
}

static void note_cleanup(int *p) {
    hits += *p;
}

static inline int cleanup_local(int x) {
    int tmp __attribute__((cleanup(note_cleanup))) = x;
    return tmp;
}

static int not_marked_inline(int x) {
    int tmp = x ^ 3;
    return tmp;
}

int caller_controls(int x) {
    return effect_initializer(x) + volatile_local(x) + narrower_local(x) +
           static_local() + additional_stmt(x) + not_marked_inline(x) + atomic_local(x);
}

int main(void) {
    int x = 6;
    if (caller_local(7) != 29 || caller_local(-3) != -11) return 1;
    if (caller_once(&x) != 23 || x != 7) return 2;
    if (caller_controls(4) != 51 || hits != 1) return 3;
    if (cleanup_local(3) != 3 || hits != 4) return 4;
    puts("static_inline_local_return: ok");
    return 0;
}
