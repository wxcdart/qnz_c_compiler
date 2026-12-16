#ifndef A32_FP16_CASES_H
#define A32_FP16_CASES_H

#include <stdint.h>
uint32_t narrow_half(double x);
double widen_half(unsigned x);
uint32_t mixed_half(float a, double d, _Float16 h, float f, int i);
#define FULL_S_ARGS \
    float a0, float a1, float a2, float a3, float a4, float a5, float a6, float a7, \
    float a8, float a9, float a10, float a11, float a12, float a13, float a14, float a15
#define FULL_S_VALUES \
    1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, \
    9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 16.0f
uint32_t spilled_half(FULL_S_ARGS, _Float16 h, float f, double d, int i);

#endif
