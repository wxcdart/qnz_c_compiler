#ifndef A32_R9_SAVE_CASES_H
#define A32_R9_SAVE_CASES_H

/* AAPCS32: r9 (v6) is callee-saved. A callee that uses r9 as scratch must
 * save and restore it in its prologue/epilogue. These functions each make
 * the ZeroCC AArch32 backend pick r9 for one of its scratch roles. */
unsigned var5(int a, int b, int c, int d, int e, ...);
unsigned short_disp(unsigned x);

#endif
