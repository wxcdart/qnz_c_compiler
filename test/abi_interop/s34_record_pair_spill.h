/* Records that do not fit the remaining argument registers (psABI 3.2.3). */
#include <stdio.h>
typedef struct { long x, y; } LL;
typedef struct { double x, y; } DD;
typedef struct { long x; double y; } LD;
long zc_ll5(long, long, long, long, long, LL, long);
long zc_dd7(double, double, double, double, double, double, double, DD, double);
long zc_ld6(long, long, long, long, long, long, LD, double);
long zc_va(int, ...);
long zc_named(long, long, long, long, long, LL, ...);
long gc_ll5(long, long, long, long, long, LL, long);
long gc_dd7(double, double, double, double, double, double, double, DD, double);
long gc_ld6(long, long, long, long, long, long, LD, double);
long gc_va(int, ...);
long gc_named(long, long, long, long, long, LL, ...);
void zc_call_gc(void);
void gc_call_zc(void);
