#include <stdint.h>
#include <stdio.h>

static volatile int8_t seed8 = -40;
static volatile int16_t seed16 = -1000;
static volatile int div8 = 2, mod8 = 3, div16 = 7;
static volatile double fraction = 1.5;
static volatile float single_fraction = 1.5f;
static volatile float single_tiny = 0x1p-21f;
static volatile uint8_t seed_u8 = 216;
static int8_t global8;
static int16_t global16;
static uint8_t global_u8;

struct Fields {
    int8_t i8;
    int16_t i16;
    uint8_t sentinel;
};

static struct Fields global_fields;
static struct { struct Fields leaf; } nested;

static struct Fields *fields_address(void) { return &global_fields; }

#define EXPECT(expr, want) do { \
    int got = (int)(expr); \
    if (got != (want)) { \
        printf("line %d: got %d, want %d\n", __LINE__, got, (want)); \
        ++bad; \
    } \
} while (0)

int main(void) {
    int bad = 0;
    int8_t a8[2] = {0, 55};
    int16_t a16[2] = {0, 555};
    uint8_t au8[1] = {0};
    struct Fields local;
    struct Fields indexed[2] = {{0, 15, 25}, {0, 155, 255}};
    int i = 0;

    a8[0] = seed8;
    a8[i++] /= div8;
    EXPECT(i, 1);
    EXPECT(a8[0], -20);
    a8[0] = seed8;
    a8[0] %= mod8;
    EXPECT(a8[0], -1);
    a16[0] = seed16;
    a16[0] /= div16;
    EXPECT(a16[0], -142);
    a16[0] = seed16;
    a16[0] %= div16;
    EXPECT(a16[0], -6);

    global8 = seed8;
    global8 /= div8;
    EXPECT(global8, -20);
    global8 = seed8;
    global8 %= mod8;
    EXPECT(global8, -1);
    global16 = seed16;
    global16 /= div16;
    EXPECT(global16, -142);
    global16 = seed16;
    global16 %= div16;
    EXPECT(global16, -6);

    a8[0] = seed8;
    a8[0] += fraction;
    EXPECT(a8[0], -38);
    a8[0] = seed8;
    a8[0] += single_tiny;
    EXPECT(a8[0], -40); /* The float result rounds before truncation. */
    a16[0] = seed16;
    a16[0] *= single_fraction;
    EXPECT(a16[0], -1500);
    EXPECT(a8[1], 55);
    EXPECT(a16[1], 555);

    global8 = seed8;
    global8 *= single_fraction;
    EXPECT(global8, -60);
    global16 = seed16;
    global16 /= fraction;
    EXPECT(global16, -666);

    global_fields.i8 = seed8;
    global_fields.i16 = seed16;
    global_fields.sentinel = 55;
    global_fields.i8 *= fraction;
    global_fields.i16 -= fraction;
    EXPECT(global_fields.i8, -60);
    EXPECT(global_fields.i16, -1001);
    EXPECT(global_fields.sentinel, 55);
    fields_address()->i8 = seed8;
    fields_address()->i8 += fraction;
    EXPECT(global_fields.i8, -38);
    indexed[1].i8 = seed8;
    indexed[1].i8 += fraction;
    EXPECT(indexed[1].i8, -38);
    EXPECT(indexed[1].sentinel, 255);

    local.i8 = seed8;
    local.i8 += fraction;
    EXPECT(local.i8, -38);
    nested.leaf.i8 = seed8;
    nested.leaf.i16 = seed16;
    nested.leaf.i8 *= single_fraction;
    EXPECT(nested.leaf.i8, -60);
    EXPECT(nested.leaf.i16, -1000);

    au8[0] = seed_u8;
    au8[0] /= div8;
    EXPECT(au8[0], 108);
    global_u8 = seed_u8;
    global_u8 /= fraction;
    EXPECT(global_u8, 144);
    a8[0] = seed8;
    a8[0] >>= div8;
    EXPECT(a8[0], -10);
    global16 = seed16;
    global16 >>= div8;
    EXPECT(global16, -250);

    printf("bad=%d\n", bad);
    return bad != 0;
}
