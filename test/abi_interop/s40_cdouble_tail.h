/* A _Complex double with one XMM register left goes wholly to the stack and
 * the register stays free for the next double. */
typedef _Complex double C;
#define SIG double a, double b, double c, double d, double e, double f, double g, C x, double y
int zc_mix(SIG);
int gc_mix(SIG);
int zc_var(int n, ...);
int gc_var(int n, ...);
void zc_call_gc(void);
void gc_call_zc(void);
