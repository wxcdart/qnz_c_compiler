#ifndef ZC_A32_NAMED_VAR_FP_CASES_H
#define ZC_A32_NAMED_VAR_FP_CASES_H
int reg_float(float f, int tag, ...);
int reg_double(int tag, double d, ...);
int named_pair(float f, int tag, double d, ...);
int stacked(int a, int b, int c, float f, int tag, double d, float g, int end, ...);
int hole(int a, int b, int c, double d, int tag, ...);
#endif
