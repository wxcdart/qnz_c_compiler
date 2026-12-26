#include "s37_complex_member.h"
int printf(const char *, ...);
CF zc_cf(CF a, int k, CF b);
CD zc_cd(CD a, int k, CD b);
CFF zc_cff(CFF a, int k, CFF b);
CI zc_ci(CI a, int k, CI b);
CF gc_cf(CF a, int k, CF b) {
    __real__ a.z += __real__ b.z + k;
    __imag__ a.z += __imag__ b.z;
    return a;
}
CD gc_cd(CD a, int k, CD b) {
    __real__ a.z += __real__ b.z + k;
    __imag__ a.z += __imag__ b.z;
    return a;
}
CFF gc_cff(CFF a, int k, CFF b) {
    __real__ a.z += __real__ b.z + k;
    __imag__ a.z += __imag__ b.z;
    return a;
}
CI gc_ci(CI a, int k, CI b) {
    __real__ a.z += __real__ b.z + k;
    __imag__ a.z += __imag__ b.z;
    return a;
}
void gc_call_zc(void) {
    {
        CF a = {0}, b = {0};
        __real__ a.z = 1; __imag__ a.z = 2;
        __real__ b.z = 30; __imag__ b.z = 40;
        CF r = zc_cf(a, 500, b);
        printf("%g %g\n", (double)__real__ r.z, (double)__imag__ r.z);
    }
    {
        CD a = {0}, b = {0};
        __real__ a.z = 1; __imag__ a.z = 2;
        __real__ b.z = 30; __imag__ b.z = 40;
        CD r = zc_cd(a, 500, b);
        printf("%g %g\n", (double)__real__ r.z, (double)__imag__ r.z);
    }
    {
        CFF a = {0}, b = {0};
        __real__ a.z = 1; __imag__ a.z = 2;
        __real__ b.z = 30; __imag__ b.z = 40;
        CFF r = zc_cff(a, 500, b);
        printf("%g %g\n", (double)__real__ r.z, (double)__imag__ r.z);
    }
    {
        CI a = {0}, b = {0};
        __real__ a.z = 1; __imag__ a.z = 2;
        __real__ b.z = 30; __imag__ b.z = 40;
        CI r = zc_ci(a, 500, b);
        printf("%g %g\n", (double)__real__ r.z, (double)__imag__ r.z);
    }
}
