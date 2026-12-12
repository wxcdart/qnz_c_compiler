#include <stdint.h>
#include <stdio.h>

extern int8_t ext_i8;
extern int16_t ext_i16;
int read_i8(void);
int read_i16(void);
static volatile int8_t seed8 = -40;
static volatile int16_t seed16 = -1000;
static volatile int div8 = 2, mod8 = 3, div16 = 7;

int main(void) {
    ext_i8 = seed8;
    ext_i8 /= div8;
    int i8_div = read_i8();
    ext_i8 = seed8;
    ext_i8 %= mod8;
    int i8_mod = read_i8();
    ext_i16 = seed16;
    ext_i16 /= div16;
    int i16_div = read_i16();
    ext_i16 = seed16;
    ext_i16 %= div16;
    int i16_mod = read_i16();
    printf("%d %d %d %d\n", i8_div, i8_mod, i16_div, i16_mod);
    return !(i8_div == -20 && i8_mod == -1 && i16_div == -142 && i16_mod == -6);
}
