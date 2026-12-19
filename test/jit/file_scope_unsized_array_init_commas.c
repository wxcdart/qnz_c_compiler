#include <stddef.h>
#include <stdint.h>

struct record { char first[7], second[5]; };
static const uint16_t offsets[] = {offsetof(struct record, first), offsetof(struct record, second),};
static const uint16_t designated[] = {[4] = offsetof(struct record, second),};
static const uint16_t rank_two[][2] = {
    {offsetof(struct record, first), offsetof(struct record, second)},
    {sizeof(int[2]), 9},
};
static const uint16_t simple[] = {0, 7,};

int main(void) {
    return sizeof offsets / sizeof offsets[0] != 2 || offsets[0] != 0 || offsets[1] != 7 ||
           sizeof designated / sizeof designated[0] != 5 || designated[4] != 7 ||
           sizeof rank_two / sizeof rank_two[0] != 2 || rank_two[0][1] != 7 ||
           rank_two[1][0] != 2 * sizeof(int) || rank_two[1][1] != 9 ||
           sizeof simple / sizeof simple[0] != 2 || simple[1] != 7;
}
