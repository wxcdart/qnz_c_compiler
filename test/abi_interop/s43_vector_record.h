/* Records that only wrap a 16-byte vector travel in one XMM register
 * (psABI classes SSE, SSEUP), like the vector itself (Sprint 1312). */
#include <stdarg.h>
typedef float __attribute__((vector_size(16))) V4f;
typedef struct { V4f v; } Vr;
struct Nest { Vr in; };
typedef union { V4f v; V4f w; } Un;

Vr  zc_make(float a);              Vr  gc_make(float a);
float zc_sum(Vr a, double d, struct Nest n, Un u); float gc_sum(Vr a, double d, struct Nest n, Un u);
float zc_late(long a, long b, long c, long d, long e, long f, Vr s, long g);
float gc_late(long a, long b, long c, long d, long e, long f, Vr s, long g);
float zc_full(double a, double b, double c, double d, double e, double f, double g, double h, int i, Vr s, int j);
float gc_full(double a, double b, double c, double d, double e, double f, double g, double h, int i, Vr s, int j);
float zc_var(int n, ...);          float gc_var(int n, ...);
Vr  zc_forward(Vr *p, int how);    Vr  gc_forward(Vr *p, int how);
float zc_callback(float (*f)(Vr, int), Vr (*g)(float));
float gc_callback(float (*f)(Vr, int), Vr (*g)(float));
