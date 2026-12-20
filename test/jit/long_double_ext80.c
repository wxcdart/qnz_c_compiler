/* Sprint 868: direct runtime and static narrowing after ext80 storage. */
#include <float.h>
#include <stdint.h>
#include <string.h>

#if defined(__x86_64__) && !defined(_WIN32)
_Static_assert(LDBL_MANT_DIG == 64 && LDBL_MAX_EXP == 16384, "SysV long double limits");
_Static_assert(sizeof(long double) == 16 && _Alignof(long double) == 16, "SysV long double layout");
static volatile long double v = 1.0L + 0x1p-24L + 0x1p-54L;
static volatile long double tiny = 0x1p-16445L;
static volatile long double huge = 0x1p3000L;
static volatile float folded = 0x1p-16445L > 0.0L ? 1.0L + 0x1p-24L + 0x1p-54L : 0.0L;
static volatile long double table[] = {1, 0x1p-16445L, 0x1p3000L};

static uint32_t word(float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
}

int main(void) {
    volatile int choose = 1;
    volatile long double automatic = v;
    if (word((float)automatic) != 0x3f800001u) return 1;
    if (word(choose ? (float)automatic : -1.0f) != 0x3f800001u) return 2;
    if (word(folded) != 0x3f800001u || word((float)(double)automatic) != 0x3f800000u) return 3;
    if (tiny <= 0 || huge - huge != 0 || huge * tiny != 0x1p-13445L) return 4;
    if (table[0] != 1 || table[1] != tiny || table[2] != huge) return 5;
    if (LDBL_TRUE_MIN != tiny || LDBL_MAX < huge || LDBL_EPSILON != 0x1p-63L) return 6;
    (void)automatic;
    volatile long double *ptr = &automatic;
    (void)*ptr;
    return 0;
}
#else
int main(void) { return 0; }
#endif
