#include <stdio.h>
#include <string.h>

static long long twice(long long x) { return x + x; }
static unsigned long long scratch;
long long cell = 41;
static const char bytes[] = "ABCDEFGH";

int main(void) {
    long long acc = 0;
    long long b = 123456789;
    b += 11;
    b -= 800;
    acc += b / 1000000;
    acc += 100 + 23;
    acc += 100 - 23;
    acc += 12 * 9;
    acc += -100 / 7 + 100;
    acc += -100 % 7 + 100;
    acc += -45 + 100;
    acc += 0x5a & 0x3c;
    acc += 0x5a | 0x3c;
    acc += 0x5a ^ 0x3c;
    acc += (signed char)~0x0f + 32;
    acc += 3 << 5;
    acc += 256 >> 4;
    acc += -256 >> 4;
    acc += 32;
    long long cond = 0;
    if (7 < 9) cond += 1;
    if (7 <= 9) cond += 2;
    if (7 > 9) cond += 4;
    if (7 >= 9) cond += 8;
    if (7 == 9) cond += 16;
    if (7 != 9) cond += 32;
    acc += cond;
    acc += (signed char)0x80 + 256;
    acc += (short)0x8001 + 40000;
    acc += ((int)0x80000001) >> 28;
    acc += 16;
    acc += (unsigned char)-1;
    acc += (unsigned short)-1;
    acc += (unsigned int)-1 >> 28;
    acc += (signed char)(120 + 20) + 256;
    acc += (unsigned short)(65530 + 10);

    scratch = 0x1122334455667788ULL;
    unsigned long long word;
    memcpy(&word, &scratch, sizeof(word));
    acc += (long long)(word >> 56);
    acc += ((unsigned char *)&scratch)[0];
    unsigned short half;
    memcpy(&half, &scratch, sizeof(half));
    acc += half;
    unsigned int quad;
    memcpy(&quad, &scratch, sizeof(quad));
    acc += quad >> 24;
    ((unsigned char *)&scratch)[0] = 0x5a;
    acc += ((unsigned char *)&scratch)[0];
    half = 0x1234;
    memcpy(&scratch, &half, sizeof(half));
    memcpy(&half, &scratch, sizeof(half));
    acc += half;
    quad = 0x89abcdefU;
    memcpy(&scratch, &quad, sizeof(quad));
    memcpy(&quad, &scratch, sizeof(quad));
    acc += quad >> 24;
    acc += ((unsigned char *)&scratch)[0];
    acc += cell;
    acc += (unsigned char)bytes[0];
    acc += twice(21);

    if (0) acc += 100000;
    goto next;
    acc += 100000;
next:
    if (!1) acc += 100000;
    if (1) {
    } else {
        acc += 100000;
    }
    if (0) acc += 100000;
    printf("int_ops checksum=%lld\n", acc);
    return acc == 110531 ? 0 : 1;
}
