int arg_float(float x) { return x == 1.25f; }
float ret_float(void) { return 1.25f; }
int arg_double(double x) { return x == 3.25; }
double ret_double(void) { return 3.25; }
float round_float(float x) { return x * 2.0f; }

/* LP64D records: FP members in FA registers, or the integer convention once
 * a bank is full; returns use fa0/fa1 and a0. */
typedef struct { double x, y; } RD2;
typedef struct { double d; long i; } RDI;
typedef struct { int i; float f; } RIF;
typedef struct { float f; double d; } RFD;
typedef struct { double d; } RD1;
typedef struct { double a[2]; } RDA;
typedef struct { double d; int b : 3; } RBF;
typedef struct { double d; char *p; } RDP;

double rec_D2(RD2 s, long z) { return (s.x * 10 + s.y) * 10 + z; }
double rec_full_D2(double a, double b, double c, double d, double e, double f, double g, double h,
                    RD2 s, long z) { return a + h + (s.x * 10 + s.y) * 10 + z; }
double rec_va_D2(RD2 s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.x * 10 + s.y) * 10 + z;
}
RD2 make_D2(void) { RD2 s = {1, 2}; return s; }
double rec_DI(RDI s, long z) { return (s.d * 10 + s.i) * 10 + z; }
double rec_full_DI(double a, double b, double c, double d, double e, double f, double g, double h,
                    RDI s, long z) { return a + h + (s.d * 10 + s.i) * 10 + z; }
double rec_va_DI(RDI s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.d * 10 + s.i) * 10 + z;
}
RDI make_DI(void) { RDI s = {6, 7}; return s; }
double rec_IF(RIF s, long z) { return (s.i * 10 + s.f) * 10 + z; }
double rec_full_IF(double a, double b, double c, double d, double e, double f, double g, double h,
                    RIF s, long z) { return a + h + (s.i * 10 + s.f) * 10 + z; }
double rec_va_IF(RIF s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.i * 10 + s.f) * 10 + z;
}
RIF make_IF(void) { RIF s = {1, 2}; return s; }
double rec_FD(RFD s, long z) { return (s.f * 10 + s.d) * 10 + z; }
double rec_full_FD(double a, double b, double c, double d, double e, double f, double g, double h,
                    RFD s, long z) { return a + h + (s.f * 10 + s.d) * 10 + z; }
double rec_va_FD(RFD s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.f * 10 + s.d) * 10 + z;
}
RFD make_FD(void) { RFD s = {3, 4}; return s; }
double rec_D1(RD1 s, long z) { return (s.d) * 10 + z; }
double rec_full_D1(double a, double b, double c, double d, double e, double f, double g, double h,
                    RD1 s, long z) { return a + h + (s.d) * 10 + z; }
double rec_va_D1(RD1 s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.d) * 10 + z;
}
RD1 make_D1(void) { RD1 s = {7}; return s; }
double rec_DA(RDA s, long z) { return (s.a[0] * 10 + s.a[1]) * 10 + z; }
double rec_full_DA(double a, double b, double c, double d, double e, double f, double g, double h,
                    RDA s, long z) { return a + h + (s.a[0] * 10 + s.a[1]) * 10 + z; }
double rec_va_DA(RDA s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.a[0] * 10 + s.a[1]) * 10 + z;
}
RDA make_DA(void) { RDA s = {{5, 6}}; return s; }
double rec_BF(RBF s, long z) { return (s.d * 10 + s.b) * 10 + z; }
double rec_full_BF(double a, double b, double c, double d, double e, double f, double g, double h,
                    RBF s, long z) { return a + h + (s.d * 10 + s.b) * 10 + z; }
double rec_va_BF(RBF s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.d * 10 + s.b) * 10 + z;
}
RBF make_BF(void) { RBF s = {4, 2}; return s; }
double rec_DP(RDP s, long z) { return (s.d * 10 + (long)s.p) * 10 + z; }
double rec_full_DP(double a, double b, double c, double d, double e, double f, double g, double h,
                    RDP s, long z) { return a + h + (s.d * 10 + (long)s.p) * 10 + z; }
double rec_va_DP(RDP s, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, s);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (s.d * 10 + (long)s.p) * 10 + z;
}
RDP make_DP(void) { RDP s = {4, 0}; return s; }
