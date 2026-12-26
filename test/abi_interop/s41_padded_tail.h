/* A second eightbyte that is only padding takes no register; on the stack the
 * record keeps both slots, 16-byte aligned. */
typedef struct { int a, b; } __attribute__((aligned(16))) P;
typedef struct { double d; } __attribute__((aligned(16))) Q;
#define SIG P x, long y, Q q, double z, long r1, long r2, long r3, long r4, long r5, P s, long t
long zc_mix(SIG);
long gc_mix(SIG);
long zc_var(int n, ...);
long gc_var(int n, ...);
void zc_call_gc(void);
void gc_call_zc(void);
