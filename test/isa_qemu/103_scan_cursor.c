#include <limits.h>
#include <stdint.h>
#include <stdio.h>

#define SCANNER(NAME, WORD, BYTE, SEED) \
__attribute__((noinline)) WORD NAME(const BYTE *s, int n, int sep) { \
    WORD words = 0, hash = SEED; \
    int inside = 0; \
    for (int i = 0; i < n; ++i) { \
        BYTE byte = s[i]; \
        hash = hash * 33 + byte; \
        if (byte == sep) inside = 0; \
        else if (!inside) { inside = 1; ++words; } \
    } \
    return words * 1000003 + hash; \
}

SCANNER(cursor_signed, int64_t, signed char, 5381)
SCANNER(cursor_wrap, uint64_t, signed char, 5381)
SCANNER(cursor_unsigned_byte, uint64_t, unsigned char, 5381)
SCANNER(cursor_near, uint64_t, signed char, 5382)

__attribute__((noinline)) uint64_t cursor_volatile(const volatile signed char *s, int n, int sep) {
    uint64_t words = 0, hash = 5381;
    int inside = 0;
    for (int i = 0; i < n; ++i) {
        signed char byte = s[i];
        hash = hash * 33 + byte;
        if (byte == sep) inside = 0;
        else if (!inside) { inside = 1; ++words; }
    }
    return words * 1000003 + hash;
}

/* Independent modulo oracle: count transitions from the previous value,
 * rather than carrying the production scanner's inside-word state. */
static uint64_t reference(const signed char *data, int n, int sep, int unsigned_byte, uint64_t seed) {
    int previous_sep = 1;
    uint64_t hash = seed, words = 0;
    for (int i = 0; i < n; ++i) {
        int byte = unsigned_byte ? (int)(unsigned char)data[i] : (int)data[i];
        int same = byte == sep;
        words += (uint64_t)(previous_sep && !same);
        previous_sep = same;
        hash = hash * UINT64_C(33) + (uint64_t)(int64_t)byte;
    }
    return words * UINT64_C(1000003) + hash;
}

int main(void) {
    const int separators[] = {INT_MIN, -129, -128, -127, -2, -1, 0, 1, 2, 32, 'a', 126, 127, 128, 255, 256, INT_MAX};
    signed char data[513];
    unsigned char bytes[513];
    uint32_t rng = UINT32_C(0xf3156021);
    int wrapping = 0, bounded = 0;
    if (cursor_signed(NULL, INT_MIN, INT_MIN) != 5381 || cursor_wrap(NULL, 0, INT_MAX) != 5381 ||
        cursor_unsigned_byte(NULL, -1, 255) != 5381) return 1;
    for (unsigned p = 0; p < 5; ++p) {
        for (unsigned i = 0; i < sizeof(data); ++i) {
            rng = rng * UINT32_C(1103515245) + 12345;
            const int byte = p == 0 ? 0 : p == 1 ? (i & 1 ? -1 : 127) :
                p == 2 ? (i % 9 ? 'a' : ' ') : p == 3 ? (int)(i % 256) - 128 : (int)((rng >> 16) % 256) - 128;
            data[i] = (signed char)byte;
            bytes[i] = (unsigned char)byte;
        }
        for (unsigned j = 0; j < sizeof(separators) / sizeof(separators[0]); ++j) {
            int sep = separators[j];
            for (int n = -2; n <= 513; ++n) {
                uint64_t expect = reference(data, n, sep, 0, 5381);
                if (cursor_wrap(data, n, sep) != expect ||
                    cursor_unsigned_byte(bytes, n, sep) != reference(data, n, sep, 1, 5381)) return 2;
                wrapping += 2;
                if (n <= 9) { /* All signed operations stay in int64_t. */
                    if ((uint64_t)cursor_signed(data, n, sep) != expect) return 3;
                    ++bounded;
                }
            }
        }
    }
    if (cursor_near(data, 5, 128) != reference(data, 5, 128, 0, 5382) ||
        cursor_volatile(data, 5, -128) != reference(data, 5, -128, 0, 5381)) return 4;
    printf("scan cursor: %d modulo, %d defined signed\n", wrapping, bounded);
    return 0;
}
