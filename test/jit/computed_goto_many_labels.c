#include <stdio.h>

#define STEP(n) if (x == (n)) acc += (n) + 1;
#define STEP10(b) \
    STEP((b)+0) STEP((b)+1) STEP((b)+2) STEP((b)+3) STEP((b)+4) \
    STEP((b)+5) STEP((b)+6) STEP((b)+7) STEP((b)+8) STEP((b)+9)
#define STEP50(b) \
    STEP10((b)+0) STEP10((b)+10) STEP10((b)+20) STEP10((b)+30) STEP10((b)+40)

static int many_if_branches(int x) {
    int acc = 0;
    STEP50(0)
    STEP50(50)
    STEP50(100)
    STEP50(150)
    STEP50(200)
    STEP50(250)
    return acc;
}

static int vm_dispatch(int op, int a, int b) {
    static const void * const tbl[4] = {
        &&op_add,
        &&op_sub,
        &&op_mul,
        &&op_xor
    };
    goto *tbl[op & 3];
op_add:
    return a + b;
op_sub:
    return a - b;
op_mul:
    return a * b;
op_xor:
    return a ^ b;
}

int main(void) {
    if (many_if_branches(10) != 11) return 1;
    if (vm_dispatch(0, 7, 5) != 12) return 2;
    if (vm_dispatch(1, 7, 5) != 2) return 3;
    if (vm_dispatch(2, 7, 5) != 35) return 4;
    if (vm_dispatch(3, 7, 5) != 2) return 5;
    return 0;
}
