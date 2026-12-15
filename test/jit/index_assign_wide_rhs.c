/* Sprint 565: the result of indexed assignment has the element's type. */
#include <stdio.h>

int main(void) {
#if __SIZEOF_POINTER__ == 8
    volatile __int128 wide = ((__int128)1 << 96) + 7;
    int fixed[1];
    volatile int count = 2;
    unsigned short variable[count];
    int result = (fixed[0] = wide + 1);
    unsigned short narrowed = (variable[1] = wide);
    if (fixed[0] != 8 || result != 8 || variable[1] != 7 || narrowed != 7 ||
        wide != ((__int128)1 << 96) + 7) return 1;
#endif
    puts("index_assign_wide_rhs OK");
    return 0;
}
