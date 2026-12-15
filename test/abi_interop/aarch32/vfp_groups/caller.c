#include "cases.h"

static int (*volatile indirect_complex)(float, double _Complex, float, float _Complex, double, float) = complex_mix;

int main(void) {
    if (!complex_mix(1.25f, 2.25 + 3.5i, 4.25f, 5.25f + 6.5fi, 7.25, 8.25f)) return 1;
    if (!indirect_complex(1.25f, 2.25 + 3.5i, 4.25f, 5.25f + 6.5fi, 7.25, 8.25f)) return 2;
    if (!vector_mix(1.25f, (Vec64){-9, 2, 300, 4}, 4.25f,
                    (Vec128){5.25f, -6.5f, 7.25f, 8.5f}, 9.25, 10.25f)) return 3;
    if (!hfa_mix(1.25f, (FloatQuad){2.25f, 3.5f, 4.25f, 5.5f},
                 6.25, (DoubleTriple){7.25, -8.5, 9.25}, 10.25f)) return 4;
    if (!integer_mix(1.25f, 2 - 3i, 4.25, 5.25f)) return 5;
    if (!conversion_mix(1.25f + 2.5fi, 3.25 + 4.5i, -5.25, 6.25f + 7.5fi)) return 6;
    if (!overflow_hfa(PRESSURE_VALUES, (FloatQuad){1, 2, 3, 4}, 55.25f, 0x1a22334455667788LL, 78.25, -19)) return 7;
    if (!overflow_vec(PRESSURE_VALUES, (Vec128){1, 2, 3, 4}, 55.25f, 0x1a22334455667788LL, 78.25, -19)) return 8;
    if (!overflow_complex(PRESSURE_VALUES, 1.25 - 2.5i, 55.25f, 0x1a22334455667788LL, 78.25, -19)) return 9;
    return 0;
}
