#include <stddef.h>

struct Inner {
    char pad;
    unsigned int value;
};
struct Outer {
    long pad;
    struct Inner inner;
    short tail[3];
};

static const unsigned long offsets[5] = {
    sizeof(struct Outer),
    (unsigned long)((unsigned char *)&((struct Outer *)0)->inner.value - (unsigned char *)0),
    [3] = (unsigned long)((unsigned char *)&((struct Outer *)0)->tail[2] - (unsigned char *)0),
    (unsigned long)((unsigned char *)&((struct { long pad; char v; } *)0)->v - (unsigned char *)0),
};
static struct Outer live;
static unsigned int *const reloc[] = { (&live.inner.value) };

int main(void) {
    return offsets[0] != sizeof(struct Outer) ||
           offsets[1] != offsetof(struct Outer, inner.value) || offsets[2] != 0 ||
           offsets[3] != offsetof(struct Outer, tail[2]) ||
           offsets[4] != offsetof(struct { long pad; char v; }, v) ||
           reloc[0] != &live.inner.value;
}
