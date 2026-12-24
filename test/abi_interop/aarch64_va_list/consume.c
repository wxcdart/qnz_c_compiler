#include "cursor.h"

int consume(va_list ap, int mode) {
    if (mode == 85) {
        for (int i = 1; i <= 6; ++i) if (va_arg(ap, int) != i) return 77;
        Pair p = va_arg(ap, Pair);
        if (p.x != 401 || p.y != 402) return 78;
        return va_arg(ap, int) == 85 ? 0 : 79;
    }
    va_list copy;
    va_copy(copy, ap);
    if (mode == 81 || mode == 84) {
        if (mode == 84) {
            // Six ints leave just one GP register; the aligned pair cannot fit.
            for (int i = 1; i <= 6; ++i)
                if (va_arg(ap, int) != i) return 37;
        }
        __int128 wide = va_arg(ap, __int128);
        va_end(copy);
        if ((unsigned long)wide != 406 || (long)(wide >> 64) != 407) return 38;
        return va_arg(ap, int) == mode ? 0 : 39;
    }
    for (int i = 1; i <= 10; ++i) {
        if (va_arg(ap, int) != i || va_arg(copy, int) != i) return 10 + i;
        if (va_arg(ap, double) != i + 0.5 || va_arg(copy, double) != i + 0.5) return 20 + i;
    }
    Pair p = va_arg(ap, Pair);
    if (p.x != 401 || p.y != 402) return 31;
    Large l = va_arg(ap, Large);
    if (l.x != 403 || l.y != 404 || l.z != 405) return 32;
    Hfa h = va_arg(ap, Hfa);
    if (h.x != 4.25 || h.y != 12.5) return 33;
    __int128 wide = va_arg(ap, __int128);
    if ((unsigned long)wide != 406 || (long)(wide >> 64) != 407) return 34;
    if (va_arg(ap, int) != mode) return 35;
    // Advancing ap must not advance the independent copy, including on the stack.
    p = va_arg(copy, Pair);
    va_end(copy);
    return p.x == 401 && p.y == 402 ? 0 : 36;
}
