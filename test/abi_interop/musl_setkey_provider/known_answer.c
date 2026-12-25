/* Sprint 1217: execute the existing musl provider through stdlib.h. */
#include <stdlib.h>
/* encrypt is the existing musl test control, not a virtual declaration. */
extern void encrypt(char *, int);
_Static_assert(_Generic(&setkey, void (*)(const char *): 1, default: 0), "setkey signature");

static const unsigned char keys[2][8] = {"01234567", "89ABCDEF"};
static const unsigned char expected[2][8] = {
    {0xae,0xf9,0x50,0xd8,0xa8,0x81,0x3e,0xe0},
    {0x81,0xd9,0xf4,0xb3,0xeb,0x9f,0xf1,0xe9}
};
static const unsigned char sample[8] = "ABCDEFGH";

static void as_bits(char dest[64], const unsigned char bytes[8]) {
    for (int i = 0; i < 64; i++) dest[i] = (bytes[i / 8] >> (7 - i % 8)) & 1;
}

static int same(const char bits[64], const unsigned char bytes[8]) {
    char expected_bits[64];
    as_bits(expected_bits, bytes);
    for (int i = 0; i < 64; i++) if (bits[i] != expected_bits[i]) return 0;
    return 1;
}

int main(void) {
    for (int example = 0; example < 2; example++) {
        char key[64], block[64];
        as_bits(key, keys[example]);
        as_bits(block, sample);
        setkey(key);
        encrypt(block, 0);
        if (!same(block, expected[example])) return 1 + example;
        encrypt(block, 1);
        if (!same(block, sample)) return 3 + example;
    }
    return 0;
}
