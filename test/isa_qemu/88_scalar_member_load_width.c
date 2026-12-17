/* Sprint 660: both the physical member read width and scalar extension
 * matter, even when a narrowed result would hide the extra read. */
#include <stddef.h>
#include <stdio.h>

typedef struct { long long x, y; int id, flags; } P;
typedef struct { short tag; signed char code; unsigned char byte; } Small;

_Static_assert(sizeof(P) == 24 && offsetof(P, flags) == 20 && sizeof(((P *)0)->flags) == 4,
               "flags occupies the final four bytes");
_Static_assert(sizeof(Small) == 4 && offsetof(Small, byte) == 3,
               "byte occupies the final byte");

__attribute__((noinline)) long long read_flags(const P *p) { return p->flags; }
__attribute__((noinline)) int masked_flags(const P *p) { return (p->flags & 1) != 0; }
__attribute__((noinline)) long long indexed_flags(const P *p, int i) { return p[i].flags; }
__attribute__((noinline)) int read_tag(const Small *p) { return p->tag; }
__attribute__((noinline)) int read_code(const Small *p) { return p->code; }
__attribute__((noinline)) int read_byte(const Small *p) { return p->byte; }

static P global = {1, 2, 3, -17};
static volatile int pick = 1;

int main(void) {
    P single = {1, 2, 3, -123456789};
    P list[2] = {{1, 2, 3, 222}, {4, 5, 6, -7654321}};
    Small small = {-30001, -113, 233};
    long long v = read_flags(&single), i = indexed_flags(list, pick);
    int mask = masked_flags(&single), tag = read_tag(&small);
    int code = read_code(&small), byte = read_byte(&small);
    if (v != -123456789 || mask != 1 || i != -7654321 || tag != -30001 ||
        code != -113 || byte != 233 || single.flags != -123456789 || global.flags != -17) return 1;
    puts("scalar member widths ok");
    return 0;
}
