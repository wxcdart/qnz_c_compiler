/* A typedef of long double keeps its ABI in every parameter list. */
typedef long double T;
typedef T U;
T zc_mix(T a, long z, double y, U b, int w);
T gc_mix(T a, long z, double y, U b, int w);
void zc_call_gc(void);
void gc_call_zc(void);
