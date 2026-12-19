#include <stdatomic.h>

typedef _Atomic int AtomicInt;
struct Progress { AtomicInt values[2], scalar; };
union Plain { _Atomic int values[2]; int control; };

int main(void) {
    struct Progress progress = {{17, 23}, 42};
    union Plain plain = {{2, 3}};
    struct Progress *p = &progress;
    AtomicInt *values = p ? p->values : (void *)0, *scalar = &p->scalar;
    AtomicInt *direct = plain.values;
    atomic_store_explicit(&values[1], 29, memory_order_relaxed);
    return atomic_load_explicit(&progress.values[1], memory_order_relaxed) != 29 ||
           atomic_load_explicit(scalar, memory_order_relaxed) != 42 ||
           atomic_load_explicit(&direct[1], memory_order_relaxed) != 3;
}
