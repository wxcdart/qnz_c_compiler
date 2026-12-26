/* __int128 around the end of the argument registers (psABI 3.2.3). */
#include <stdio.h>
typedef __int128 I;
static inline I make(long low, long high) { return ((I)high << 64) | (unsigned long)low; }
static inline long lo(I x) { return (long)x; }
static inline long hi(I x) { return (long)(x >> 64); }
long zc_i5(long, long, long, long, long, I, long);
long zc_i7(long, long, long, long, long, long, long, I, long);
long zc_va(int, ...);
long zc_named(long, long, long, long, long, I, ...);
long gc_i5(long, long, long, long, long, I, long);
long gc_i7(long, long, long, long, long, long, long, I, long);
long gc_va(int, ...);
long gc_named(long, long, long, long, long, I, ...);
void zc_call_gc(void);
void gc_call_zc(void);
