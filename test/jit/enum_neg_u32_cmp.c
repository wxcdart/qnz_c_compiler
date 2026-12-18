#include <stdint.h>

enum {
    TAG_OBJ = -1,
    TAG_BC = -2
};

int main(void) {
    uint32_t t1 = (uint32_t)-1;
    uint32_t t2 = (uint32_t)-2;
    if (sizeof(TAG_OBJ) != 4) return 1;
    if (sizeof(TAG_BC) != 4) return 2;
    if (!(t1 == TAG_OBJ)) return 3;
    if (!(t2 == TAG_BC)) return 4;
    if (t1 != (uint32_t)TAG_OBJ) return 5;
    if (t2 == TAG_OBJ) return 6;
    return 0;
}
