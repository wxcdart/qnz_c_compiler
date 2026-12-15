#ifndef TEST_ABI_INTEROP_RISCV64_OVERFLOW_CASES_H
#define TEST_ABI_INTEROP_RISCV64_OVERFLOW_CASES_H

#define F8 float a, float b, float c, float d, float e, float f, float g, float h
#define D8 double a, double b, double c, double d, double e, double f, double g, double h
#define FP8_OK (a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 && h == 8)
#define FP8_VALS 1, 2, 3, 4, 5, 6, 7, 8
#define I7 int p1, int p2, int p3, int p4, int p5, int p6, int p7
#define I7_OK (p1 == 9 && p2 == -10 && p3 == 11 && p4 == -12 && p5 == 13 && p6 == -14 && p7 == 15)
#define I7_VALS 9, -10, 11, -12, 13, -14, 15

int overflow_float_gp(F8, float i, int k, double j, float l);
int overflow_double_last_gp(I7, D8, double i, int k, float j);
int overflow_float_var_gp(F8, float i, double j, ...);
int overflow_double_var_last_gp(I7, D8, double i, ...);
int overflow_float_var_stack(I7, int p8, F8, float i, double j, ...);

#endif
