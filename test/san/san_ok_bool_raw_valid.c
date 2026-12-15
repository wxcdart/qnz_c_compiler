/* Sprint 550: raw 0/1 loads and ordinary scalar-to-bool conversion stay valid. */
#include <stdbool.h>

static bool global;

int main(void) {
    bool local = false;
    volatile unsigned char bytes[2] = {0, 1};
    volatile int nonzero = 42;
    *(volatile unsigned char *)&local = bytes[1];
    *(volatile unsigned char *)&global = bytes[0];
    bool converted = nonzero;
    volatile unsigned long long high = 1ULL << 48;
    bool from_high = high;
#if defined(__SIZEOF_INT128__) && __SIZEOF_POINTER__ == 8
    volatile unsigned __int128 huge = (unsigned __int128)high << 48;
    bool from_huge = huge;
    if (!from_huge) return 1;
#endif
    return !local || global || *(volatile bool *)&bytes[0] ||
           !*(volatile bool *)&bytes[1] || !converted || !from_high;
}
