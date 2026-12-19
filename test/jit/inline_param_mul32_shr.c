#include <stdint.h>

typedef uint32_t U32;
typedef uint16_t U16;
typedef enum { byU16 = 3 } tableType_t;

static U32 hash4(U32 seq, tableType_t tt) {
    if (tt == byU16) return ((seq * 2654435761U) >> (32 - 13));
    return ((seq * 2654435761U) >> (32 - 12));
}

__attribute__((noinline))
static void put(U32 idx, U32 h, void *tb, tableType_t tt) {
    if (tt == byU16) ((U16 *)tb)[h] = (U16)idx;
}

int main(void) {
    U16 tbl[8192] = {0};
    U32 seq = 0x6f72655aU;
    U32 h = ((seq * 2654435761U) >> (32 - 13));
    put(1, h, tbl, byU16);
    if (tbl[h] != 1) return 1;
    if (hash4(seq, byU16) != h) return 2;
    return 0;
}
