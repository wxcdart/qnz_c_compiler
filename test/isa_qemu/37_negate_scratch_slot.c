/* Sprint 459: the double negate scratch slot sat at fp-8 on aarch32, on top of the saved r4/r5, so a callee with a negative double constant clobbered the caller. */
#include <stdio.h>
static long long A(double x) { if (!(x > -1e9 && x < 1e9)) return 0; return (long long)x; }
static long long B(double x) { if (x > 1e9) return 0; return (long long)x; }
static long long C(double x) { if (x > 1e9) return 0; return 3; }
static long long D(double x) { return (long long)x; }
static long long E(double x) { if (!(x < 1e9)) return 0; return 3; }
static long long F(double x) { if (x < -1e9) return 0; return 3; }
#define T(N,F_) __attribute__((noinline)) double N(double p){ return (double)(((unsigned)F_(p))*((unsigned)F_(p))); }
T(a,A) T(b,B) T(c,C) T(d,D) T(e,E) T(f,F)
int main(void){ volatile double v=3.0; printf("%g %g %g %g %g %g\n",a(v),b(v),c(v),d(v),e(v),f(v)); return 0;}
