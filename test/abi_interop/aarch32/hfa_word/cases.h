#ifndef HFA_WORD_CASES_H
#define HFA_WORD_CASES_H

typedef struct { float x; } Single;
int check_hfa(int a, Single s, double d, float f, int b);

#define FULL_VFP_ARGS \
    float f0, float f1, float f2, float f3, float f4, float f5, float f6, float f7, \
    float f8, float f9, float f10, float f11, float f12, float f13, float f14, float f15
#define FULL_VFP_VALUES \
    0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, \
    8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f

int check_stacked(FULL_VFP_ARGS, Single s, double d, int tail);

#endif
