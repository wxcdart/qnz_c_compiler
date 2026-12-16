#include "layout.h"

int target(int value) { return value + 11; }

int main(void) {
    if (direct_size() != sizeof(struct Direct) ||
        direct_tag_offset() != __builtin_offsetof(struct Direct, tag)) return 1;
    if (direct.tag != 0x12345678u || alias.tag != 0x23456789u) return 2;
    if (direct.call != target || alias.call != target) return 3;
    if (direct.call(3) != 14 || alias.call(4) != 15) return 4;
    return 0;
}
