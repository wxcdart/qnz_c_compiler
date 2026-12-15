#ifndef VFP_GROUPS_CASES_H
#define VFP_GROUPS_CASES_H

typedef struct { float a, b, c, d; } FloatQuad;
typedef struct { double a, b, c; } DoubleTriple;
typedef short Vec64 __attribute__((vector_size(8)));
typedef float Vec128 __attribute__((vector_size(16)));

int complex_mix(float a, double _Complex b, float c, float _Complex d, double e, float f);
int vector_mix(float a, Vec64 b, float c, Vec128 d, double e, float f);
int hfa_mix(float a, FloatQuad b, double c, DoubleTriple d, float e);
int integer_mix(float a, _Complex int b, double c, float d);
int conversion_mix(double _Complex a, float _Complex b, double _Complex c, float d);

#define PRESSURE_ARGS \
    int i0, int i1, int i2, int i3, int i4, \
    float a0, float a1, float a2, float a3, float a4, float a5, float a6, \
    float a7, float a8, float a9, float a10, float a11, float a12
#define PRESSURE_VALUES \
    181, 182, 183, 184, 185, \
    10.25f, 11.25f, 12.25f, 13.25f, 14.25f, 15.25f, 16.25f, \
    17.25f, 18.25f, 19.25f, 20.25f, 21.25f, 22.25f
#define PRESSURE_CHECK \
    (i0 == 181 && i1 == 182 && i2 == 183 && i3 == 184 && i4 == 185 && \
    a0 == 10.25f && a1 == 11.25f && a2 == 12.25f && a3 == 13.25f && \
    a4 == 14.25f && a5 == 15.25f && a6 == 16.25f && a7 == 17.25f && \
    a8 == 18.25f && a9 == 19.25f && a10 == 20.25f && a11 == 21.25f && a12 == 22.25f)

int overflow_hfa(PRESSURE_ARGS, FloatQuad x, float f, long long q, double d, int end);
int overflow_vec(PRESSURE_ARGS, Vec128 x, float f, long long q, double d, int end);
int overflow_complex(PRESSURE_ARGS, double _Complex x, float f, long long q, double d, int end);

#endif
