int arg_float(float); float ret_float(void); int arg_double(double); double ret_double(void); float round_float(float);
typedef struct { double x, y; } RD2;
typedef struct { double d; long i; } RDI;
typedef struct { int i; float f; } RIF;
typedef struct { float f; double d; } RFD;
typedef struct { double d; } RD1;
typedef struct { double a[2]; } RDA;
typedef struct { double d; int b : 3; } RBF;
typedef struct { double d; char *p; } RDP;

double rec_D2(RD2, long);
double rec_full_D2(double, double, double, double, double, double, double, double, RD2, long);
double rec_va_D2(RD2, ...);
RD2 make_D2(void);
double rec_DI(RDI, long);
double rec_full_DI(double, double, double, double, double, double, double, double, RDI, long);
double rec_va_DI(RDI, ...);
RDI make_DI(void);
double rec_IF(RIF, long);
double rec_full_IF(double, double, double, double, double, double, double, double, RIF, long);
double rec_va_IF(RIF, ...);
RIF make_IF(void);
double rec_FD(RFD, long);
double rec_full_FD(double, double, double, double, double, double, double, double, RFD, long);
double rec_va_FD(RFD, ...);
RFD make_FD(void);
double rec_D1(RD1, long);
double rec_full_D1(double, double, double, double, double, double, double, double, RD1, long);
double rec_va_D1(RD1, ...);
RD1 make_D1(void);
double rec_DA(RDA, long);
double rec_full_DA(double, double, double, double, double, double, double, double, RDA, long);
double rec_va_DA(RDA, ...);
RDA make_DA(void);
double rec_BF(RBF, long);
double rec_full_BF(double, double, double, double, double, double, double, double, RBF, long);
double rec_va_BF(RBF, ...);
RBF make_BF(void);
double rec_DP(RDP, long);
double rec_full_DP(double, double, double, double, double, double, double, double, RDP, long);
double rec_va_DP(RDP, ...);
RDP make_DP(void);

int main(void) {
    volatile float f = 1.25f;
    volatile double d = 3.25;
    int errors = 0;
    if (!arg_float(f)) errors |= 1;
    if (ret_float() != f) errors |= 2;
    if (!arg_double(d)) errors |= 4;
    if (ret_double() != d) errors |= 8;
    if (round_float(f) != 2.5f) errors |= 16;
    {
        RD2 v = {1, 2};
        RD2 s = make_D2();
        if (rec_D2(v, 3) != 123 || rec_va_D2(v, 3L) != 123) return 20;
        if (rec_full_D2(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 123) return 21;
        if ((s.x * 10 + s.y) != 12) return 22;
    }
    {
        RDI v = {6, 7};
        RDI s = make_DI();
        if (rec_DI(v, 3) != 673 || rec_va_DI(v, 3L) != 673) return 23;
        if (rec_full_DI(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 673) return 24;
        if ((s.d * 10 + s.i) != 67) return 25;
    }
    {
        RIF v = {1, 2};
        RIF s = make_IF();
        if (rec_IF(v, 3) != 123 || rec_va_IF(v, 3L) != 123) return 26;
        if (rec_full_IF(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 123) return 27;
        if ((s.i * 10 + s.f) != 12) return 28;
    }
    {
        RFD v = {3, 4};
        RFD s = make_FD();
        if (rec_FD(v, 3) != 343 || rec_va_FD(v, 3L) != 343) return 29;
        if (rec_full_FD(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 343) return 30;
        if ((s.f * 10 + s.d) != 34) return 31;
    }
    {
        RD1 v = {7};
        RD1 s = make_D1();
        if (rec_D1(v, 3) != 73 || rec_va_D1(v, 3L) != 73) return 32;
        if (rec_full_D1(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 73) return 33;
        if ((s.d) != 7) return 34;
    }
    {
        RDA v = {{5, 6}};
        RDA s = make_DA();
        if (rec_DA(v, 3) != 563 || rec_va_DA(v, 3L) != 563) return 35;
        if (rec_full_DA(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 563) return 36;
        if ((s.a[0] * 10 + s.a[1]) != 56) return 37;
    }
    {
        RBF v = {4, 2};
        RBF s = make_BF();
        if (rec_BF(v, 3) != 423 || rec_va_BF(v, 3L) != 423) return 38;
        if (rec_full_BF(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 423) return 39;
        if ((s.d * 10 + s.b) != 42) return 40;
    }
    {
        RDP v = {4, 0};
        RDP s = make_DP();
        if (rec_DP(v, 3) != 403 || rec_va_DP(v, 3L) != 403) return 41;
        if (rec_full_DP(1, 2, 3, 4, 5, 6, 7, 8, v, 3) != 9 + 403) return 42;
        if ((s.d * 10 + (long)s.p) != 40) return 43;
    }
    return errors;
}
