#include "cases.h"
int c0(void){ int (*volatile p)(long p0, struct FI p1, struct CD p2)=f0; long a0;a0=2;struct FI a1;a1.a=9;a1.b=16;struct CD a2;a2.a=23;a2.b=30; return p(a0, a1, a2);}
int c1(void){ int (*volatile p)(struct C1 p0, double p1, struct F5 p2)=f1; struct C1 a0;a0.a=2;double a1;a1=9;struct F5 a2;a2.a=16;a2.b=23;a2.c=30;a2.d=37;a2.e=44; return p(a0, a1, a2);}
int c2(void){ int (*volatile p)(float p0, struct S3 p1, float p2, struct D2 p3)=f2; float a0;a0=2;struct S3 a1;a1.a=9;a1.b=16;a1.c=23;float a2;a2=30;struct D2 a3;a3.a=37;a3.b=44; return p(a0, a1, a2, a3);}
int c3(void){ int (*volatile p)(struct I2 p0, double p1, struct CD p2, float p3)=f3; struct I2 a0;a0.a=2;a0.b=9;double a1;a1=16;struct CD a2;a2.a=23;a2.b=30;float a3;a3=37; return p(a0, a1, a2, a3);}
int c4(void){ int (*volatile p)(double p0, double p1, double p2, double p3, double p4, double p5, double p6, struct FI p7, struct CD p8, float p9)=f4; double a0;a0=2;double a1;a1=9;double a2;a2=16;double a3;a3=23;double a4;a4=30;double a5;a5=37;double a6;a6=44;struct FI a7;a7.a=51;a7.b=58;struct CD a8;a8.a=65;a8.b=72;float a9;a9=79; return p(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9);}
int c5(void){ int (*volatile p)(int p0, struct L1 p1, struct F2 p2, struct I4 p3, double p4)=f5; int a0;a0=2;struct L1 a1;a1.a=9;struct F2 a2;a2.a=16;a2.b=23;struct I4 a3;a3.a=30;a3.b=37;a3.c=44;a3.d=51;double a4;a4=58; return p(a0, a1, a2, a3, a4);}
int c6(void){ int (*volatile p)(struct SI p0, long long p1, float p2, struct D1 p3, struct CD p4)=f6; struct SI a0;a0.a=2;a0.b=9;long long a1;a1=16;float a2;a2=23;struct D1 a3;a3.a=30;struct CD a4;a4.a=37;a4.b=44; return p(a0, a1, a2, a3, a4);}
int main(void) {
    if (c0()) return 1;
    if (c1()) return 2;
    if (c2()) return 3;
    if (c3()) return 4;
    if (c4()) return 5;
    if (c5()) return 6;
    if (c6()) return 7;
    return 0;
}
