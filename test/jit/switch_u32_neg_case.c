#include <stdint.h>

static int switch_u32(uint32_t tag) {
    switch (tag) {
    case -2:
        return 10;
    case -1:
        return 20;
    case 0:
        return 30;
    default:
        return -1;
    }
}

static int switch_i32(int tag) {
    switch (tag) {
    case 0xFFFFFFFFu:
        return 40;
    case 0xFFFFFFFEu:
        return 50;
    default:
        return -1;
    }
}

int main(void) {
    if (switch_u32((uint32_t)-2) != 10) return 1;
    if (switch_u32((uint32_t)-1) != 20) return 2;
    if (switch_u32(0) != 30) return 3;
    if (switch_i32(-1) != 40) return 4;
    if (switch_i32(-2) != 50) return 5;
    return 0;
}
