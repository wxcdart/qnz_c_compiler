#include "cases.h"

int complex_mix(float a, double _Complex b, float c, float _Complex d, double e, float f) {
    return a == 1.25f && __real__ b == 2.25 && __imag__ b == 3.5 && c == 4.25f &&
        __real__ d == 5.25f && __imag__ d == 6.5f && e == 7.25 && f == 8.25f;
}

int vector_mix(float a, Vec64 b, float c, Vec128 d, double e, float f) {
    return a == 1.25f && b[0] == -9 && b[1] == 2 && b[2] == 300 && b[3] == 4 && c == 4.25f &&
        d[0] == 5.25f && d[1] == -6.5f && d[2] == 7.25f && d[3] == 8.5f && e == 9.25 && f == 10.25f;
}

int hfa_mix(float a, FloatQuad b, double c, DoubleTriple d, float e) {
    return a == 1.25f && b.a == 2.25f && b.b == 3.5f && b.c == 4.25f && b.d == 5.5f &&
        c == 6.25 && d.a == 7.25 && d.b == -8.5 && d.c == 9.25 && e == 10.25f;
}

int integer_mix(float a, _Complex int b, double c, float d) {
    return a == 1.25f && __real__ b == 2 && __imag__ b == -3 && c == 4.25 && d == 5.25f;
}

int conversion_mix(double _Complex a, float _Complex b, double _Complex c, float d) {
    return __real__ a == 1.25 && __imag__ a == 2.5 && __real__ b == 3.25f && __imag__ b == 4.5f &&
        __real__ c == -5.25 && __imag__ c == 0 && d == 6.25f;
}

int overflow_hfa(PRESSURE_ARGS, FloatQuad x, float f, long long q, double d, int end) {
    return PRESSURE_CHECK && x.a == 1 && x.b == 2 && x.c == 3 && x.d == 4 &&
        f == 55.25f && q == 0x1a22334455667788LL && d == 78.25 && end == -19;
}

int overflow_vec(PRESSURE_ARGS, Vec128 x, float f, long long q, double d, int end) {
    return PRESSURE_CHECK && x[0] == 1 && x[1] == 2 && x[2] == 3 && x[3] == 4 &&
        f == 55.25f && q == 0x1a22334455667788LL && d == 78.25 && end == -19;
}

int overflow_complex(PRESSURE_ARGS, double _Complex x, float f, long long q, double d, int end) {
    return PRESSURE_CHECK && __real__ x == 1.25 && __imag__ x == -2.5 &&
        f == 55.25f && q == 0x1a22334455667788LL && d == 78.25 && end == -19;
}
