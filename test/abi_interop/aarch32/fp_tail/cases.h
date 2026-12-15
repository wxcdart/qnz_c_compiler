#ifndef TEST_AARCH32_FP_TAIL_CASES_H
#define TEST_AARCH32_FP_TAIL_CASES_H

#define F8(T, P) T P##0, T P##1, T P##2, T P##3, T P##4, T P##5, T P##6, T P##7
#define F64(T, P) F8(T, P##a), F8(T, P##b), F8(T, P##c), F8(T, P##d), \
                  F8(T, P##e), F8(T, P##f), F8(T, P##g), F8(T, P##h)
#define V8 1.25, 2.25, 3.25, 4.25, 5.25, 6.25, 7.25, 8.25
#define V64 V8, V8, V8, V8, V8, V8, V8, V8

int fp_tail_float65(F64(float, a), float tail, int end);
int fp_tail_double72(F64(double, a), F8(double, b), int end);
int fp_tail_float192(F64(float, a), F64(float, b), F64(float, c), int end);

#endif
